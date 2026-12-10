# Technical brief

The hardware the firmware runs on.

## The board

The Open Weapon Mount Computer's board, unchanged. Its parts, pins and wiring are in that project's [technical brief](../../OpenWeaponMountComputerFirmware/docs/technical_brief.md). The parts that matter for the face:

| Part | What it means here |
|---|---|
| ESP32-S3, 16 MB flash, 8 MB octal PSRAM | The face's pictures live in flash; a full screen frame (RGB565) is 255,360 bytes |
| DO0164FMST05 AMOLED, 280 × 456, QSPI | Portrait is the panel's own orientation. Landscape needs the picture rotated in software: the panel's controller (SH8601) cannot rotate it |
| FT3168 touch | Taps and pats on the face |
| BNO085 | Knows how the unit is held, so the face can pick its orientation |
| Buzzer | No speaker: Xiaoman's voice, if any, plays elsewhere |

Measured on that board (its [display RCA](../../OpenWeaponMountComputerFirmware/references/display-refresh-rate-rca.md)): a full-screen redraw takes about 50 ms (LVGL render about 43 to 51 ms, the flush about 22 to 30 ms, overlapping), so about 17 full frames a second. Redrawing less of the screen is what makes it faster.

## The neck

The OpenAutoTurret's pan and tilt carries the unit: continuous yaw (GM6020) and pitch (CyberGear), driven from a Raspberry Pi (`rpi-turret`). See that project's [hardware](../../OpenAutoTurret/Hardware/README.md).
