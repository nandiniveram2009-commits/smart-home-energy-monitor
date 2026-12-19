/*
 * Single-Clamp Energy Monitor (ESP32 Internal 12-bit ADC on GPIO34)
 * Fixes common reference bugs:
 *  - Replaces erroneous lumped scaling (0.00085) with true ADC count-to-amp calibration
 *  - Removes DC bias dynamically per window instead of hardcoded 0.5 mid-rail
 *  - Paces 4 kHz sampling via micros() and integrates Wh using true elapsed millis()
 *  - Supports non-blocking Serial command `cal <watts>` (e.g. `cal 1000`) saved in NVS
 */

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <ArduinoOTA.h>
#include <time.h>

#if __has_include("config.h")
  #include "config.h"
#else
  #include "config.example.h"
#endif

const int      ADC_PIN          = 34;       // ADC1_CH6 (safe while Wi-Fi is active)
const float    ADC_VREF         = 3.3f;
const float    ADC_MAX_COUNTS   = 4095.0f;
const float    NOISE_FLOOR_A    = 0.05f;    // Deadband below 50 mA

// SCT-013-050 (50 A / 1 Vrms): theoretical A/count = 50 * (3.3 / 4095) ~= 0.040293
float CAL_A_PER_COUNT = 50.0f * (ADC_VREF / ADC_MAX_COUNTS);

// 4000 Hz over 0.6 s = 2400 samples = exact 30 cycles of 50 Hz Indian mains
const int      NUM_SAMPLES      = 2400;
const uint32_t SAMPLE_PERIOD_US = 250;

uint16_t rawBuf[NUM_SAMPLES];
double   whTotal          = 0.0;
double   lastSavedWh      = 0.0;
float    lastRawRmsCounts = 0.0f;
float    lastIrms         = 0.0f;

uint32_t lastEnergyMs     = 0;
uint32_t lastPublishMs    = 0;
uint32_t lastNvsSaveMs    = 0;
uint32_t lastReconnectMs  = 0;

WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);
Preferences  prefs;

void connectServicesNonBlocking() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (mqtt.connected()) return;

  uint32_t now = millis();
  if (now - lastReconnectMs < 5000) return;
  lastReconnectMs = now;

  String lwtTopic = String(TOPIC_PREFIX) + "/" + NODE_ID + "/status";
  String clientId = String("energy-") + NODE_ID;
  bool ok = (strlen(MQTT_USER) > 0)
              ? mqtt.connect(clientId.c_str(), MQTT_USER, MQTT_PASS, lwtTopic.c_str(), 0, true, "offline")
              : mqtt.connect(clientId.c_str(), lwtTopic.c_str(), 0, true, "offline");
  if (ok) {
    mqtt.publish(lwtTopic.c_str(), "online", true);
    Serial.println("MQTT connected (LWT online published)");
  }
}

float sampleIrmsCounts() {
  uint64_t sumCounts = 0;
  uint32_t nextTick = micros();

  for (int i = 0; i < NUM_SAMPLES; i++) {
    while ((int32_t)(micros() - nextTick) < 0) {}
    nextTick += SAMPLE_PERIOD_US;

    uint16_t raw = analogRead(ADC_PIN);
    rawBuf[i] = raw;
    sumCounts += raw;
  }

  // Dynamic DC midpoint removal handles resistor divider tolerance & rail drift
  double meanCounts = (double)sumCounts / NUM_SAMPLES;
  double sumSq = 0.0;
  for (int i = 0; i < NUM_SAMPLES; i++) {
    double ac = (double)rawBuf[i] - meanCounts;
    sumSq += ac * ac;
  }
  return (float)sqrt(sumSq / NUM_SAMPLES);
}

void handleSerialCommands() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();

  if (cmd.startsWith("cal ")) {
    float watts = cmd.substring(4).toFloat();
    if (watts > 0.0f && lastRawRmsCounts > 0.5f) {
      float iExpected = watts / V_NOMINAL;
      CAL_A_PER_COUNT = iExpected / lastRawRmsCounts;

      prefs.begin("energy_cal", false);
      prefs.putFloat("cal_c1", CAL_A_PER_COUNT);
      prefs.end();

      Serial.printf("Calibrated! Load=%.1f W (I_exp=%.3f A), CAL_A_PER_COUNT=%.6f saved to NVS\n",
                    watts, iExpected, CAL_A_PER_COUNT);
    } else {
      Serial.println("Calibration skipped: ensure resistive load is ON and watts > 0.");
    }
  } else if (cmd == "reset_wh") {
    whTotal = 0.0;
    lastSavedWh = 0.0;
    prefs.begin("energy_cal", false);
    prefs.putDouble("wh_c1", 0.0);
    prefs.end();
    Serial.println("Energy counter reset to 0 Wh.");
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(ADC_PIN, ADC_11db);
  pinMode(ADC_PIN, INPUT);

  prefs.begin("energy_cal", true);
  CAL_A_PER_COUNT = prefs.getFloat("cal_c1", CAL_A_PER_COUNT);
  whTotal         = prefs.getDouble("wh_c1", 0.0);
  lastSavedWh     = whTotal;
  prefs.end();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(0, 0, "pool.ntp.org", "time.google.com");

  mqtt.setServer(MQTT_HOST, MQTT_PORT);

  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();

  lastEnergyMs  = millis();
  lastPublishMs = millis();
  lastNvsSaveMs = millis();
}

void loop() {
  ArduinoOTA.handle();
  handleSerialCommands();
  connectServicesNonBlocking();
  mqtt.loop();

  lastRawRmsCounts = sampleIrmsCounts();
  float irms = lastRawRmsCounts * CAL_A_PER_COUNT;
  if (irms < NOISE_FLOOR_A) irms = 0.0f;
  lastIrms = irms;

  float apparentW = irms * V_NOMINAL;

  // Integrate Wh using real elapsed wall time (not a hardcoded constant)
  uint32_t nowMs = millis();
  double dtHours = (nowMs - lastEnergyMs) / 3600000.0;
  lastEnergyMs = nowMs;
  whTotal += apparentW * dtHours;

  if (nowMs - lastPublishMs >= 1000) {
    lastPublishMs = nowMs;
    time_t tsNow = time(nullptr);
    char topic[80], payload[200];

    snprintf(topic, sizeof(topic), "%s/%s/c1", TOPIC_PREFIX, NODE_ID);
    snprintf(payload, sizeof(payload),
             "{\"Irms\":%.3f,\"apparent_w\":%.1f,\"wh_total\":%.3f,\"ts\":%ld,\"ver\":\"%s\"}",
             irms, apparentW, whTotal, (long)tsNow, TOPIC_VERSION);

    if (mqtt.connected()) mqtt.publish(topic, payload, true);
    Serial.println(payload);
  }

  // Wear-leveled NVS persistence every 10 minutes
  if (nowMs - lastNvsSaveMs >= 600000UL) {
    lastNvsSaveMs = nowMs;
    if ((whTotal - lastSavedWh) >= 1.0) {
      prefs.begin("energy_cal", false);
      prefs.putDouble("wh_c1", whTotal);
      prefs.end();
      lastSavedWh = whTotal;
    }
  }
}
