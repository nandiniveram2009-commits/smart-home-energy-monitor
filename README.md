# Smart Home Energy Monitoring System

An open-source, privacy-first IoT platform that measures real-time electricity consumption per circuit/appliance using non-invasive current clamps, streams telemetry via MQTT, persists history in InfluxDB v2, visualizes costs and baselines in Grafana, and triggers smart automations in Home Assistant.

---

## ⚠️ Safety Warning

- **Use only non-invasive split-core clamps (`SCT-013-050`) around a single insulated Live (Phase) conductor**—never clamp around a combined 2-core/3-core cable.
- **Never expose energized mains wiring.** Keep all 230 V AC junctions inside a sealed electrical enclosure with proper strain relief.
- **Mains installations (`PZEM-004T v3`, `SDM120/SDM630`, distribution board clamps) must be performed by a qualified electrician.** Students should practice on a sealed test extension box or pre-built smart plugs.

---

## Architecture

```mermaid
flowchart LR
    A[SCT-013-050 Clamps] --> B[Analog Bias 1.65V & RC Filter]
    B --> C[ESP32 Edge Node / ADS1115 / Modbus]
    C -->|MQTT JSON 1Hz| D[Eclipse Mosquitto]
    D --> E[Telegraf mqtt_consumer]
    E --> F[InfluxDB v2]
    F --> G[Grafana Dashboards]
    D --> H[Home Assistant]
    H -->|Alerts & Actions| I[Mobile Push / Smart Relays]

 ##  smart-home-energy-monitor/
├── .env.example
├── .gitignore 
├── README.md
├── docker-compose.yml
├── alt-thingspeak/
│   └── esp32_acs712_zmpt_thingspeak.ino
├── docker/
│   ├── grafana/
│   │   └── provisioning/
│   │       ├── dashboards/
│   │       │   ├── dashboard.yml
│   │       │   └── smart_energy_dashboard.json
│   │       └── datasources/
│   │           └── influxdb.yml
│   ├── influxdb/
│   │   └── .gitkeep
│   ├── mosquitto/
│   │   └── config/
│   │       ├── mosquitto.conf
│   │       └── pwfile.example
│   └── telegraf/
│       └── telegraf.conf
├── docs/
│   ├── calibration.md
│   ├── deployment.md
│   └── wiring.md
├── firmware/
│   ├── include/
│   │   └── config.example.h
│   ├── platformio.ini
│   └── src/
│       ├── ads1115_multichannel.cpp
│       ├── main.cpp
│       └── pzem_modbus.cpp
├── homeassistant/
│   ├── automations.yaml
│   └── configuration.yaml
├── scripts/
│   └── backup.sh
└── simulator/
    ├── requirements.txt
    └── simulator.py

## Authors

* **GitHub:** [nandiniverma2009](https://github.com)
* **LinkedIn:** [NandiniVerma](https://linkedin.com)

