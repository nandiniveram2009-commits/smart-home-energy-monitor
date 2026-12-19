/*
 * True Power Metering via PZEM-004T v3 (UART2) or SDM120 DIN Meter (RS-485 Modbus)
 * Publishes V, I, Active W, PF, Frequency, and cumulative Wh to home/energy/main.
 *
 * Fixes typical Modbus reference bug:
 *  - Fixes unbalanced `2]<<16` bracket and operator-precedence missing parens
 *    so 32-bit register combination ((uint32_t)hi << 16 | lo) scales accurately.
 */

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ModbusMaster.h>
#include <ArduinoOTA.h>
#include <time.h>

#if __has_include("config.h")
  #include "config.h"
#else
  #include "config.example.h"
#endif

// Uncomment to use Eastron SDM120 RS-485 DIN meter instead of PZEM-004T v3
// #define USE_SDM120_METER

#define MODBUS_RX_PIN   16
#define MODBUS_TX_PIN   17
#define RS485_DE_RE_PIN 4   // Only used if USE_SDM120_METER is enabled with MAX485
#define MODBUS_SLAVE_ID 0x01

WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);
ModbusMaster node;

uint32_t lastPollMs      = 0;
uint32_t lastReconnectMs = 0;

void preTransmission()  { digitalWrite(RS485_DE_RE_PIN, HIGH); }
void postTransmission() { digitalWrite(RS485_DE_RE_PIN, LOW);  }

float decodeSDMFloat(uint16_t regHi, uint16_t regLo) {
  uint32_t raw = ((uint32_t)regHi << 16) | regLo;
  float val;
  memcpy(&val, &raw, sizeof(val));
  return val;
}

void connectMQTTNonBlocking() {
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) return;
  uint32_t now = millis();
  if (now - lastReconnectMs < 5000) return;
  lastReconnectMs = now;

  String lwt = String(TOPIC_PREFIX) + "/main/status";
  bool ok = (strlen(MQTT_USER) > 0)
              ? mqtt.connect("energy-main-modbus", MQTT_USER, MQTT_PASS, lwt.c_str(), 0, true, "offline")
              : mqtt.connect("energy-main-modbus", lwt.c_str(), 0, true, "offline");
  if (ok) mqtt.publish(lwt.c_str(), "online", true);
}

void setup() {
  Serial.begin(115200);
#ifdef USE_SDM120_METER
  pinMode(RS485_DE_RE_PIN, OUTPUT);
  digitalWrite(RS485_DE_RE_PIN, LOW);
  Serial2.begin(2400, SERIAL_8N1, MODBUS_RX_PIN, MODBUS_TX_PIN); // SDM120 default 2400 baud
  node.begin(MODBUS_SLAVE_ID, Serial2);
  node.preTransmission(preTransmission);
  node.postTransmission(postTransmission);
#else
  Serial2.begin(9600, SERIAL_8N1, MODBUS_RX_PIN, MODBUS_TX_PIN); // PZEM-004T v3 9600 baud
  node.begin(MODBUS_SLAVE_ID, Serial2);
#endif

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(0, 0, "pool.ntp.org", "time.google.com");

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  ArduinoOTA.setHostname("energy-main");
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
}

void loop() {
  ArduinoOTA.handle();
  connectMQTTNonBlocking();
  mqtt.loop();

  if (millis() - lastPollMs < 1000) return;
  lastPollMs = millis();

  float volts = 0, amps = 0, activeW = 0, pf = 0, freq = 0, whTotal = 0;
  bool valid = false;

#ifdef USE_SDM120_METER
  if (node.readInputRegisters(0x0000, 2) == node.ku8MBSuccess) {
    volts = decodeSDMFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  if (node.readInputRegisters(0x0006, 2) == node.ku8MBSuccess) {
    amps = decodeSDMFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  if (node.readInputRegisters(0x000C, 2) == node.ku8MBSuccess) {
    activeW = decodeSDMFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  if (node.readInputRegisters(0x001E, 2) == node.ku8MBSuccess) {
    pf = decodeSDMFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  if (node.readInputRegisters(0x0046, 2) == node.ku8MBSuccess) {
    freq = decodeSDMFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  if (node.readInputRegisters(0x0156, 2) == node.ku8MBSuccess) {
    whTotal = decodeSDMFloat(node.getResponseBuffer(0), node.getResponseBuffer(1)) * 1000.0f;
    valid = true;
  }
#else
  // PZEM-004T v3: 10 contiguous Input Registers (0x0000..0x0009)
  if (node.readInputRegisters(0x0000, 10) == node.ku8MBSuccess) {
    volts   = node.getResponseBuffer(0) / 10.0f;
    amps    = (((uint32_t)node.getResponseBuffer(2) << 16) | node.getResponseBuffer(1)) / 1000.0f;
    activeW = (((uint32_t)node.getResponseBuffer(4) << 16) | node.getResponseBuffer(3)) / 10.0f;
    whTotal = (float)(((uint32_t)node.getResponseBuffer(6) << 16) | node.getResponseBuffer(5));
    freq    = node.getResponseBuffer(7) / 10.0f;
    pf      = node.getResponseBuffer(8) / 100.0f;
    valid   = true;
  }
#endif

  if (valid) {
    time_t tsNow = time(nullptr);
    char topic[80], payload[256];
    snprintf(topic, sizeof(topic), "%s/main", TOPIC_PREFIX);
    snprintf(payload, sizeof(payload),
             "{\"volts\":%.1f,\"Irms\":%.3f,\"active_w\":%.1f,\"apparent_w\":%.1f,\"pf\":%.2f,\"freq\":%.1f,\"wh_total\":%.1f,\"ts\":%ld,\"ver\":\"%s\"}",
             volts, amps, activeW, volts * amps, pf, freq, whTotal, (long)tsNow, TOPIC_VERSION);

    if (mqtt.connected()) mqtt.publish(topic, payload, true);
    Serial.println(payload);
  } else {
    Serial.println("Modbus poll failed (verify AC power, baud rate, and RX16/TX17 wiring)");
  }
}
