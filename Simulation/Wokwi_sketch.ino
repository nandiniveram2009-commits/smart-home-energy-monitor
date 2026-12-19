// Smart Home Energy Monitor - Wokwi simulation (no external sensor)
const float V_NOM = 230.0;
double wh_total = 0;
unsigned long lastMs = 0;

void setup() {
  Serial.begin(115200);
  lastMs = millis();
  Serial.println("Smart Home Energy Monitor started");
}

void loop() {
  // Simulated clamp reading: base load + slow swing + noise (amps)
  float t = millis() / 1000.0;
  float irms = 2.5 + 1.5 * sin(t / 5.0) + random(-10, 10) / 100.0;
  float apparentW = irms * V_NOM;

  unsigned long now = millis();
  wh_total += apparentW * ((now - lastMs) / 3600000.0);
  lastMs = now;

  Serial.printf("{\"Irms\":%.3f,\"apparent_w\":%.1f,\"wh_total\":%.3f}\n",
                irms, apparentW, wh_total);
  delay(1000);
}
