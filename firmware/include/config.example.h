#pragma once

// Copy this file to firmware/include/config.h and fill in your credentials.
// config.h is gitignored so secrets are never committed.

#define WIFI_SSID       "YOUR_WIFI_SSID"
#define WIFI_PASS       "YOUR_WIFI_PASSWORD"

#define MQTT_HOST       "192.168.1.10"
#define MQTT_PORT       1883
#define MQTT_USER       ""        // Leave empty if allow_anonymous = true
#define MQTT_PASS       ""

#define NODE_ID         "node1"
#define TOPIC_PREFIX    "home/energy" // Set to "home/energy/v1" if using explicit v1 prefix
#define TOPIC_VERSION   "v1"

#define OTA_HOSTNAME    "energy-node1"
#define OTA_PASSWORD    "ChangeOtaPassword123!"

// Regional Grid Parameters (India: 230 V, 50 Hz)
#define V_NOMINAL       230.0f
#define MAINS_FREQ_HZ   50
