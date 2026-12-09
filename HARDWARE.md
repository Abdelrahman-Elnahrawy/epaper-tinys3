# Electronic Bookmark - Hardware & Battery

TinyS3 (ESP32-S3, 8MB flash) + 2.13" B/W e-paper (250x122, UC8151D) + LDR.
This board has **8MB QSPI flash**, matching `sdkconfig.defaults`.

## Wiring (TinyS3 -> e-paper -> LDR)

The e-paper module labels its SPI data/clock lines **SDA** and **SCL**
(SDA = DIN/MOSI, SCL = CLK/SCLK). On the TinyS3 the board pins SDA/SCL are
**GPIO 8 / GPIO 9** (there is no GPIO 11/12). CS/DC/RST/BUSY use free header
GPIOs 4–7:

| e-paper pin     | TinyS3 pin | GPIO | Notes |
|-----------------|------------|------|-------|
| SDA (DIN/MOSI)  | SDA        | GPIO 8  | SPI data (MCU -> panel) |
| SCL (CLK/SCLK)  | SCL        | GPIO 9  | SPI clock |
| CS              | IO7        | GPIO 7  | Chip select |
| DC              | IO6        | GPIO 6  | Data/Command |
| RST             | IO5        | GPIO 5  | Reset (active low) |
| BUSY            | IO4        | GPIO 4  | Busy (high = busy, pull-up) |
| VCC             | 3V3        | —       | |
| GND             | GND        | —       | |

LDR: one leg to 3V3, other leg to **GPIO 1 (A0 / ADC1_CH0)** with a 10k
resistor to GND (voltage divider). Reads high when light hits it (book open).
Pins live in `src/epaper.c` (SDA/SCL/CS/DC/RST/BUSY) and `src/main.c`
(`LDR_ADC_CHANNEL = ADC_CHANNEL_0` = GPIO 1).

## Battery sizing

Current budget (typical, conservative):

| Block | Current | Duty |
|-------|---------|------|
| ESP32-S3 active (boot + SPI + e-paper update ~3 s) | ~80 mA | every 5 min |
| ESP32-S3 deep sleep | ~15 µA | rest of the time |
| E-paper during update | ~15 mA | ~2-3 s, every 5 min |
| LDR read | negligible | every 5 min |

Per 5-min cycle: ~3 s active at ~95 mA -> ~0.08 mAh.
Per day (288 cycles): ~23 mAh active + ~0.4 mAh sleep = **~24 mAh/day**.

For 7 days: 24 x 7 = **~168 mAh**.
Add 50% margin (self-discharge, cold, e-paper full-refresh ghosts): **~250-300 mAh**.

**Recommended battery: 300-500 mAh LiPo (single cell, 3.7 V)** on the TinyS3
VBAT/JST pads (~1.5-2 weeks of margin).

## Build & flash

```bash
pio run -e tinys3               # build  (already verified: SUCCESS)
pio run -e tinys3 -t upload     # flash
pio device monitor              # watch logs @115200
```

## Wokwi simulation

Two ways to verify, both with the wait shortened to a few seconds
(`WAKE_INTERVAL_SEC = 5`, `CRY_THRESHOLD_SEC = 20` in `src/main.c`):

### A) Run the REAL ESP-IDF firmware (Wokwi VS Code extension)
1. Build: `pio run -e tinys3`
2. Open the project with the **Wokwi Simulator** VS Code extension.
3. `wokwi.toml` (project root) points at `.pio/build/tinys3/firmware.bin`.
4. `diagram.json` (project root) wires a photoresistor to GPIO 4 and ties
   BUSY (GPIO 7) to GND so the panel "answers ready" (there is no real
   UC8151D part in Wokwi). Start the sim and open the serial monitor:
   you'll see `wake=.. ldr=.. drawing shape #..` every ~5 s. Drag the LDR
   slider up (light) and the next wake reports "reading detected".

### B) Zero-install web demo (Arduino)
- `wokwi/sketch.ino` + `wokwi/diagram.json`: paste both into a new ESP32
  project at https://wokwi.com and press Start. LEDs show state
  (green=happy, red=cry, yellow=reading) since Wokwi has no e-paper part.

**Simulation vs real timing:**
| Item | Sim (now) | Production |
|------|-----------|------------|
| Wake interval | 5 s | 300 s (5 min) |
| Cry threshold | 20 s | 172800 s (2 days) |

## Behavior

- Wakes on timer, reads LDR, draws one of 10 shapes (happy, cry, sleeping,
  book, clock, battery, blank, check, exclaim, heart).
- LDR sees light (book open) -> records "read now", shows happy face.
- No reading for the threshold -> shows the **cry face**.
- E-paper holds the image with zero power between updates; then deep sleep.
