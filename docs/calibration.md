```markdown
# Calibration & Linearity Test Plan

## 1. Pre-Power Check
1. Power the ESP32 via USB without clamping mains.
2. Measure DC voltage from `GND` to `Bias Node` and `GND` to `GPIO34` with a multimeter: both should read **`1.65 V ± 0.05 V`**.

## 2. Single-Point Load Calibration
1. Snap the `SCT-013-050` securely around a **single insulated Live wire** feeding a purely resistive load (e.g., `1000 W` electric iron or kettle).
2. Flash `single_clamp` and open the PlatformIO Serial Monitor (`115200 baud`).
3. Turn ON the `1000 W` load, wait 5 seconds for RMS stabilization, and type:
   ```text
   cal 1000
