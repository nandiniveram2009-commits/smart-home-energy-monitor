# Hardware Wiring & Signal Conditioning Guide

## Safety First
- Use **non-invasive split-core CT clamps (`SCT-013-050`)** around a **single insulated Live (Phase) conductor** only.
- Never clamp around a bundled 2-core or 3-core cord (magnetic fields cancel out to `0 A`).
- Never expose mains terminals. Keep all 230 V AC terminations inside a sealed electrical box; have any distribution-board or PZEM/SDM installation performed by a qualified electrician.

## Single-Channel Schematic (ESP32 GPIO34)

```text
  ESP32 3.3V ────┐
                 │
               [10 kΩ]
                 │
                 ├──────────┬──────────────────────┐
                 │          │                      │
               [10 kΩ]    [10 µF]             3.5 mm Jack
                 │         (GND)            ┌──────┴──────┐
  ESP32 GND ─────┴──────────┴────┐          │   SLEEVE    │  (Mid-Bias Ref)
                                 │          │             │
                                 │          │     TIP     │──┬──[ 100 Ω ]──┬──▶ GPIO34 (ADC1_CH6)
                                 │          └──────┬──────┘  │             │
                                 │                 │         │          [0.1 µF]
                                 │                 └─[100 kΩ]┘             │
                                 │                  (Bleed)                │
  ESP32 GND ─────────────────────┴─────────────────────────────────────────┴── (Common GND)
