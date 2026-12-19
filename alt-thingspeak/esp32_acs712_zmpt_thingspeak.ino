/*
 * Beginner Alternate Path: ESP32 + ACS712 (30A) + ZMPT101B -> ThingSpeak
 * Includes overload alert and low-voltage-side relay cutoff protection.
 * NOTE: Keep mains wiring isolated inside a sealed enclosure; relay control
 * operates strictly on the 3.3V/5V GPIO side (GPIO26).
 */

#include <WiFi.h>
#include <HTTPClient.h>

const char* WIFI_SSID         = "YOUR_WIFI_SSID";
const char* WIFI_PASS         = "YOUR_WIFI_PASSWORD";
const char* THINGSPEAK_APIKEY = "YOUR_THINGSPEAK_WRITE_API_KEY";

const int   ACS_PIN           = 34;      // ACS712 analog out (via divider if 5V powered)
const int   ZMPT_PIN          = 35;      // ZMPT101B analog out
const int   RELAY_PIN         = 26;      // Low-voltage relay IN pin (active HIGH)
const float OVERLOAD_LIMIT_W  = 2200.0f; // Trip threshold in Watts

const float ACS_SENSITIVITY   = 0.066f;  // 66 mV/A for ACS712-30A
const float ZMPT_CAL_V_PER_V  = 420.0f;  // Adjust against a multimeter

double   whTotal       = 0.0;
uint32_t lastUploadMs  = 0;
uint32_t lastEnergyMs  = 0;
bool     tripped       = false;

void sampleVA(float &vrms, float &irms) {
  const int N = 1000;
  double sumV = 0, sumI = 0;
  static float vBuf[N], iBuf[N];

  for (int i = 0; i < N; i++) {
    vBuf[i] = analogReadMilliVolts(ZMPT_PIN) / 1000.0f;
    iBuf[i] = analogReadMilliVolts(ACS_PIN) / 1000.0f;
    sumV += vBuf[i];
    sumI += iBuf[i];
    delayMicroseconds(200);
  }

  double meanV = sumV / N, meanI = sumI / N;
  double sqV = 0, sqI = 0;
  for (int i = 0; i < N; i++) {
    sqV += pow(vBuf[i] - meanV, 2);
    sqI += pow(iBuf[i] - meanI, 2);
  }

  vrms = (float)(sqrt(sqV / N) * ZMPT_CAL_V_PER_V);
  irms = (float)(sqrt(sqI / N) / ACS_SENSITIVITY);
  if (irms < 0.08f) irms = 0.0f;
}

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, HIGH); // Relay ON initially

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  lastEnergyMs = millis();
  lastUploadMs = millis();
}

void loop() {
  float vrms = 0, irms = 0;
  sampleVA(vrms, irms);
  float powerW = vrms * irms;

  uint32_t now = millis();
  whTotal += powerW * ((now - lastEnergyMs) / 3600000.0);
  lastEnergyMs = now;

  // Low-voltage overload cutoff protection
  if (!tripped && powerW > OVERLOAD_LIMIT_W) {
    tripped = true;
    digitalWrite(RELAY_PIN, LOW);
    Serial.printf("OVERLOAD ALERT: %.1f W > %.1f W! Relay opened.\n", powerW, OVERLOAD_LIMIT_W);
  }

  // ThingSpeak free tier requires >= 15 seconds between updates
  if (now - lastUploadMs >= 16000 && WiFi.status() == WL_CONNECTED) {
    lastUploadMs = now;
    HTTPClient http;
    String url = String("http://api.thingspeak.com/update?api_key=") + THINGSPEAK_APIKEY +
                 "&field1=" + String(vrms, 1) +
                 "&field2=" + String(irms, 2) +
                 "&field3=" + String(powerW, 1) +
                 "&field4=" + String(whTotal, 2) +
                 "&field5=" + String(tripped ? 1 : 0);
    http.begin(url);
    int code = http.GET();
    http.end();
    Serial.printf("ThingSpeak HTTP %d -> V=%.1fV I=%.2fA P=%.1fW Wh=%.2f\n", code, vrms, irms, powerW, whTotal);
  }
}
