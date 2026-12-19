/*
 * 4-Channel Energy Monitor using ADS1115 16-bit I2C ADC (c1..c4)
 * Gain note: Single-ended signals biased at 1.65 V swing up to 3.064 V at 50 A,
 * which exceeds +/-2.048 V (GAIN_TWO). Therefore GAIN_ONE (+/-4.096 V, 0.125 mV/LSB)
 * is required here (GAIN_TWO applies only in differential mode).
 */

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <ArduinoOTA.h>
#include <time.h>

#if __has_include("config.h")
  #include "config.h"
#else
  #include "config.example.h"
#endif

const int      NUM_CH           = 4;
const int      BURST_SAMPLES    = 170;    // ~200 ms @ ~833 Hz = 10 cycles of 50 Hz mains
const uint32_t SAMPLE_PERIOD_US = 1200;
const float    NOISE_FLOOR_A    = 0.03f;

const uint16_t MUX_CHANNELS[NUM_CH] = {
  ADS1X15_REG_CONFIG_MUX_SINGLE_0,
  ADS1X15_REG_CONFIG_MUX_SINGLE_1,
  ADS1X15_REG_CONFIG_MUX_SINGLE_2,
  ADS1X15_REG_CONFIG_MUX_SINGLE_3
};

struct ChannelData {
  float    calAperV;      // SCT-013-050 default = 50.0 A/V
  float    lastRmsVolts;
  double   whTotal;
  double   lastSavedWh;
  uint32_t lastEnergyMs;
};

ChannelData ch[NUM_CH];
float       voltBuf[BURST_SAMPLES];

Adafruit_ADS1115 ads;
WiFiClient       wifiClient;
PubSubClient     mqtt(wifiClient);
Preferences      prefs;

uint32_t lastReconnectMs = 0;
uint32_t lastNvsSaveMs   = 0;

void connectMQTTNonBlocking() {
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) return;
  uint32_t now = millis();
  if (now - lastReconnectMs < 5000) return;
  lastReconnectMs = now;

  String lwt = String(TOPIC_PREFIX) + "/" + NODE_ID + "/status";
  String cid = String("energy-ads-") + NODE_ID;
  bool ok = (strlen(MQTT_USER) > 0)
              ? mqtt.connect(cid.c_str(), MQTT_USER, MQTT_PASS, lwt.c_str(), 0, true, "offline")
              : mqtt.connect(cid.c_str(), lwt.c_str(), 0, true, "offline");
  if (ok) mqtt.publish(lwt.c_str(), "online", true);
}

float measureChannelRmsVolts(uint8_t idx) {
  ads.startADCReading(MUX_CHANNELS[idx], true);
  delayMicroseconds(1500); // Discard 1st stale mux conversion

  double sumV = 0.0;
  uint32_t nextTick = micros();
  for (int i = 0; i < BURST_SAMPLES; i++) {
    while ((int32_t)(micros() - nextTick) < 0) {}
    nextTick += SAMPLE_PERIOD_US;

    int16_t raw = ads.getLastConversionResults();
    float volts = ads.computeVolts(raw); // GAIN_ONE: 0.125 mV per count
    voltBuf[i] = volts;
    sumV += volts;
  }

  double meanV = sumV / BURST_SAMPLES;
  double sumSq = 0.0;
  for (int i = 0; i < BURST_SAMPLES; i++) {
    double ac = (double)voltBuf[i] - meanV;
    sumSq += ac * ac;
  }
  return (float)sqrt(sumSq / BURST_SAMPLES);
}

void handleSerialCommands() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  // Format: "cal <channel 1..4> <watts>" e.g. "cal 1 1000"
  if (cmd.startsWith("cal ")) {
    int cIdx = 0;
    float watts = 0.0f;
    if (sscanf(cmd.c_str(), "cal %d %f", &cIdx, &watts) == 2 && cIdx >= 1 && cIdx <= NUM_CH && watts > 0.0f) {
      int i = cIdx - 1;
      if (ch[i].lastRmsVolts > 0.002f) {
        ch[i].calAperV = (watts / V_NOMINAL) / ch[i].lastRmsVolts;
        prefs.begin("energy_ads", false);
        prefs.putFloat(("cal" + String(cIdx)).c_str(), ch[i].calAperV);
        prefs.end();
        Serial.printf("Channel c%d calibrated: %.4f A/V\n", cIdx, ch[i].calAperV);
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  Wire.setClock(400000);

  if (!ads.begin(0x48)) {
    Serial.println("ADS1115 not detected at 0x48!");
    while (1) delay(1000);
  }
  // Single-ended with 1.65 V bias peaks at ~3.06 V -> GAIN_ONE (+/-4.096 V) prevents clipping
  ads.setGain(GAIN_ONE);
  ads.setDataRate(RATE_ADS1115_860SPS);

  prefs.begin("energy_ads", true);
  for (int i = 0; i < NUM_CH; i++) {
    ch[i].calAperV     = prefs.getFloat(("cal" + String(i + 1)).c_str(), 50.0f);
    ch[i].whTotal      = prefs.getDouble(("wh" + String(i + 1)).c_str(), 0.0);
    ch[i].lastSavedWh  = ch[i].whTotal;
    ch[i].lastEnergyMs = millis();
  }
  prefs.end();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(0, 0, "pool.ntp.org", "time.google.com");

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
  lastNvsSaveMs = millis();
}

void loop() {
  ArduinoOTA.handle();
  handleSerialCommands();
  connectMQTTNonBlocking();
  mqtt.loop();

  time_t tsNow = time(nullptr);
  for (int i = 0; i < NUM_CH; i++) {
    ch[i].lastRmsVolts = measureChannelRmsVolts(i);
    float irms = ch[i].lastRmsVolts * ch[i].calAperV;
    if (irms < NOISE_FLOOR_A) irms = 0.0f;

    float apparentW = irms * V_NOMINAL;
    uint32_t nowMs = millis();
    double dtHours = (nowMs - ch[i].lastEnergyMs) / 3600000.0;
    ch[i].lastEnergyMs = nowMs;
    ch[i].whTotal += apparentW * dtHours;

    char topic[80], payload[200];
    snprintf(topic, sizeof(topic), "%s/%s/c%d", TOPIC_PREFIX, NODE_ID, i + 1);
    snprintf(payload, sizeof(payload),
             "{\"Irms\":%.3f,\"apparent_w\":%.1f,\"wh_total\":%.3f,\"ts\":%ld,\"ver\":\"%s\"}",
             irms, apparentW, ch[i].whTotal, (long)tsNow, TOPIC_VERSION);

    if (mqtt.connected()) mqtt.publish(topic, payload, true);
    Serial.printf("c%d: %s\n", i + 1, payload);
  }

  if (millis() - lastNvsSaveMs >= 600000UL) {
    lastNvsSaveMs = millis();
    prefs.begin("energy_ads", false);
    for (int i = 0; i < NUM_CH; i++) {
      if ((ch[i].whTotal - ch[i].lastSavedWh) >= 1.0) {
        prefs.putDouble(("wh" + String(i + 1)).c_str(), ch[i].whTotal);
        ch[i].lastSavedWh = ch[i].whTotal;
      }
    }
    prefs.end();
  }
}
