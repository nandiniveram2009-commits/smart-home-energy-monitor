#!/usr/bin/env python3
"""
No-hardware MQTT Energy Telemetry Simulator.
Publishes realistic 1 Hz JSON payloads for 4 circuits (c1..c4) matching ESP32 firmware:
  c1: Refrigerator (compressor duty cycling)
  c2: Air Conditioner (variable inverter load)
  c3: Standby / Router / TV Box (includes occasional high overnight spike test)
  c4: Washing Machine (full wash -> rinse -> spin -> idle <5W cycle)
"""

import json
import math
import os
import random
import signal
import sys
import time
import paho.mqtt.client as mqtt

MQTT_HOST = os.getenv("MQTT_HOST", "127.0.0.1")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
NODE_ID = os.getenv("NODE_ID", "node1")
V_NOM = 230.0

running = True


def handle_sig(signum, frame):
    global running
    running = False


signal.signal(signal.SIGINT, handle_sig)
signal.signal(signal.SIGTERM, handle_sig)


def create_client():
    try:
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"sim-{NODE_ID}")
    except AttributeError:
        client = mqtt.Client(client_id=f"sim-{NODE_ID}")
    client.will_set(f"home/energy/{NODE_ID}/status", payload="offline", qos=0, retain=True)
    return client


def main():
    client = create_client()
    client.connect(MQTT_HOST, MQTT_PORT, keepalive=60)
    client.loop_start()
    client.publish(f"home/energy/{NODE_ID}/status", "online", qos=0, retain=True)
    print(f"Simulator publishing to mqtt://{MQTT_HOST}:{MQTT_PORT}/home/energy/{NODE_ID}/c1..c4")

    wh_totals = {"c1": 1420.0, "c2": 6850.0, "c3": 980.0, "c4": 410.0}
    start_t = time.time()

    try:
        while running:
            now = time.time()
            elapsed = now - start_t

            # c1: Fridge cycles 160 W ON for 120s, 4 W idle for 180s
            fridge_w = 165.0 + random.uniform(-6, 6) if (elapsed % 300) < 120 else 4.0 + random.uniform(-0.5, 0.5)

            # c2: Inverter AC modulates between 650 W and 1650 W
            ac_w = 1150.0 + 480.0 * math.sin(elapsed / 90.0) + random.uniform(-25, 25)

            # c3: Standby load (~55 W baseline, occasional 145 W window for alert testing)
            standby_w = 145.0 if 180 < (elapsed % 600) < 240 else 55.0 + random.uniform(-3, 3)

            # c4: Washing machine 5-minute demo cycle: heat/wash -> rinse -> spin -> <3W idle
            wc = elapsed % 300
            if wc < 90:
                washer_w = 420.0 + random.uniform(-20, 20)
            elif wc < 150:
                washer_w = 240.0 + random.uniform(-15, 15)
            elif wc < 210:
                washer_w = 680.0 + random.uniform(-30, 30)
            else:
                washer_w = 2.1  # < 5 W triggers cycle complete after 3 min

            powers = {"c1": fridge_w, "c2": ac_w, "c3": standby_w, "c4": washer_w}

            for ch, p_va in powers.items():
                p_va = max(0.0, p_va)
                irms = p_va / V_NOM
                wh_totals[ch] += p_va / 3600.0  # 1-second slice -> Wh

                payload = {
                    "Irms": round(irms, 3),
                    "apparent_w": round(p_va, 1),
                    "wh_total": round(wh_totals[ch], 3),
                    "ts": int(now),
                    "ver": "v1",
                }
                client.publish(f"home/energy/{NODE_ID}/{ch}", json.dumps(payload), qos=0, retain=True)

            print(f"[{int(elapsed):04d}s] c1={fridge_w:.0f}VA c2={ac_w:.0f}VA c3={standby_w:.0f}VA c4={washer_w:.1f}VA")
            time.sleep(1.0)
    finally:
        client.publish(f"home/energy/{NODE_ID}/status", "offline", qos=0, retain=True)
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
