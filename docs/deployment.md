```markdown
# Enclosure, OTA & Production Deployment Checklist

## 1. Hardware Packaging
- House the ESP32, bias PCB, and ADS1115 inside a **non-conductive DIN-rail or wall-mount ABS enclosure** outside the metal DB cover (avoids Wi-Fi attenuation).
- Route CT leads through rubber grommets/cable glands and add internal zip-tie strain reliefs.
- Label every clamp at both the MCB end and the 3.5 mm jack (`c1`..`c4`).

## 2. Remote OTA Updates
- Both `main.cpp`, `ads1115_multichannel.cpp`, and `pzem_modbus.cpp` enable password-protected `ArduinoOTA`.
- To push firmware wirelessly after mounting, add to `platformio.ini`:
  ```ini
  upload_protocol = espota
  upload_port = <ESP32_IP_ADDRESS>
  upload_flags = --auth=ChangeOtaPassword123!
