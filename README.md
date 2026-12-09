# Electronic Bookmark (TinyS3 + 2.13" E-Paper)

A desk/book bookmark that watches how long you've been away from your book.
It wakes on a timer, checks ambient light with an **LDR** (book open = light),
and paints one of **10 hand-built shapes** on a **2.13" e-paper** panel.
If you haven't "read" for long enough, it shows a **crying face**. Between
updates it deep-sleeps, so a small LiPo keeps it alive for well over a week.

- **MCU:** Unexpected Maker **TinyS3** (ESP32-S3, 8 MB flash, 8 MB PSRAM)
- **Display:** 2.13" B/W e-paper, **250x122**, **UC8151D** controller, SPI
- **Sensor:** LDR (photoresistor) on an ADC pin
- **Framework:** ESP-IDF (via PlatformIO)

> Ported/validated against the working reference
> [`epaper-tinys3`](https://github.com/Abdelrahman-Elnahrawy/epaper-tinys3).
> The panel's SPI lines are labelled **SDA** (data) and **SCL** (clock).
> On the TinyS3 the board pins labelled SDA/SCL are **GPIO 8 / GPIO 9**
> (there is **no GPIO 11 or 12** on this board).

---

## Pin diagram

The e-paper's `SDA`/`SCL` labels are its SPI data/clock lines (DIN/MOSI and
CLK/SCLK) and connect to the TinyS3's **SDA (GPIO8)** and **SCL (GPIO9)**.
The remaining panel lines use free header GPIOs (4–7). Wiring:

```
                         Unexpected Maker TinyS3 (ESP32-S3)
                    ┌───────────────────────────────────────────┐
   3V3  ────────────┤ 3V3                                 GPIO7 ├──── CS     (e-paper)
   GND  ────────────┤ GND                                 GPIO6 ├──── DC     (e-paper)
                    │                                     GPIO5 ├──── RST    (e-paper)
        ┌───────────┤ GPIO1 (A0 / ADC1_CH0)               GPIO4 ├──── BUSY   (e-paper)
        │           │                                     GPIO8 ├──── SDA    (e-paper DIN/MOSI)
        │           │                                     GPIO9 ├──── SCL    (e-paper CLK/SCLK)
        │           │                                           │
        │           └───────────────────────────────────────────┘
        │
        │ LDR (light sensor)
        │
   3V3 ─┴─[ LDR ]─┬────────────────────► GPIO1 (A0)
                  │
                 [10k]
                  │
                 GND
```

> Note: the TinyS3 exposes GPIO **0–9, 10 (VBAT), 17/18 (RGB), 21, 33 (VBUS),
> 34, 35/36/37 (SPI), 43/44 (UART)**. It does not break out GPIO 11/12.

### Connection table

| e-paper pin      | TinyS3 pin | GPIO | Direction | Function |
|------------------|------------|------|-----------|----------|
| **SDA** (DIN)    | SDA        | GPIO 8  | MCU → panel | SPI MOSI / data |
| **SCL** (CLK)    | SCL        | GPIO 9  | MCU → panel | SPI clock |
| **CS**           | IO7        | GPIO 7  | MCU → panel | Chip select |
| **DC**           | IO6        | GPIO 6  | MCU → panel | Data/Command select |
| **RST**          | IO5        | GPIO 5  | MCU → panel | Reset (active low) |
| **BUSY**         | IO4        | GPIO 4  | panel → MCU | Busy flag (high = busy, pull-up) |
| **VCC**          | 3V3        | —       | — | Power |
| **GND**          | GND        | —       | — | Ground |

| LDR leg | Connects to | Notes |
|---------|-------------|-------|
| Leg 1   | 3V3         | Supply side |
| Leg 2   | GPIO 1 (A0) **and** 10k → GND | Voltage divider; GPIO 1 = ADC1_CH0 |

**Why this divider?** With the LDR on top and 10 kΩ to ground, the ADC voltage
is high when light shines on the sensor (book open) and low in the dark
(book closed). We compare the raw 12-bit reading against `LIGHT_THRESHOLD`.

> Pins are defined in `src/epaper.c` (`PIN_SDA`, `PIN_SCL`, `PIN_CS`, `PIN_DC`,
> `PIN_RST`, `PIN_BUSY`) and `src/main.c` (`LDR_ADC_CHANNEL = ADC_CHANNEL_0`
> = GPIO 1). Change them there if you re-wire.

---

## How it works

1. **Boot / wake.** The ESP32-S3 wakes from deep sleep on a timer
   (`WAKE_INTERVAL_SEC`), or on first power-up.
2. **Read the LDR.** A one-shot ADC read on GPIO 1 (ADC1_CH0) gives the ambient light.
   - Bright (`> LIGHT_THRESHOLD`) → the book is open → record "read now".
3. **Decide the shape.**
   - If `wakes_since_last_read > CRY_THRESHOLD_WAKES` → **cry face (#1)**.
   - Otherwise → **happy face (#0)**.
4. **Draw & refresh.** The frame buffer is rasterized with lines/circles, pushed
   over SPI to the UC8151D (full refresh), then the panel is put to sleep.
5. **Deep sleep.** The CPU sleeps until the next timer tick. The e-paper keeps
   the image with **zero power** in between.

State that must survive sleep (`wake_count`, `last_read_wake`) is kept in
`RTC_DATA_ATTR` memory, so it persists across deep-sleep cycles.

Because we can't use a wall clock reliably across resets, "time" is counted in
**wake ticks**: `CRY_THRESHOLD_WAKES = CRY_THRESHOLD_SEC / WAKE_INTERVAL_SEC`.

### The 10 shapes

| # | Shape    | # | Shape    |
|---|----------|---|----------|
| 0 | happy    | 5 | battery  |
| 1 | cry      | 6 | blank    |
| 2 | sleeping | 7 | check    |
| 3 | book     | 8 | exclaim  |
| 4 | clock    | 9 | heart    |

---

## Timing (test vs. production)

| Setting | This build (fast test) | Production suggestion |
|---------|------------------------|-----------------------|
| `WAKE_INTERVAL_SEC`  | `5` (s)   | `300` (5 min) |
| `CRY_THRESHOLD_SEC`  | `20` (s)  | `172800` (2 days) |
| Effective cry after  | ~4 wakes  | ~576 wakes |

Edit the top of `src/main.c` to switch to production values.

---

## Project structure

```
.
├── platformio.ini        # env: tinys3 (ESP-IDF), custom board dir
├── boards/tinys3.json    # TinyS3 board definition (ESP32-S3, 8MB)
├── CMakeLists.txt        # ESP-IDF project
├── partitions.csv        # nvs / otadata / app layout
├── sdkconfig.defaults    # 8MB flash + custom partition table
├── src/
│   ├── CMakeLists.txt    # component (REQUIRES driver esp_adc ...)
│   ├── main.c            # app logic: LDR, shapes, deep sleep, cry-face
│   ├── epaper.c          # UC8151D SPI driver (250x122)
│   └── epaper.h
├── wokwi.toml            # Wokwi VS Code sim -> built firmware.bin
├── diagram.json          # Wokwi circuit (LDR on GPIO1, BUSY tied low)
├── wokwi/                # zero-install Arduino web demo
│   ├── sketch.ino
│   └── diagram.json
├── HARDWARE.md           # wiring + battery notes
└── README.md
```

---

## Build & flash

Requires [PlatformIO](https://platformio.org/) (VS Code extension or CLI).

```bash
pio run -e tinys3              # compile
pio run -e tinys3 -t upload    # flash over USB-C
pio device monitor             # serial log @ 115200
```

Expected boot log:

```
bookmark: wake=1 ldr=812
bookmark: drawing shape #0 (happy)
bookmark: deep sleep 5 s
```

Verified build footprint (PlatformIO, ESP-IDF 5.x): RAM 6.2% (20,268 B of
327,680 B), Flash 22.4% (234,989 B of 1,048,576 B). Earlier Windows build
reported 6.0% / 21.6% on a slightly older IDF.

---

## Simulation (Wokwi)

Two options, both using the short 5 s interval so you can see behavior quickly.

**A. Run the real firmware (Wokwi VS Code extension).**
Build first, then open the project with the Wokwi Simulator extension.
`wokwi.toml` points at `.pio/build/tinys3/firmware.bin`; `diagram.json` places
the photoresistor divider on GPIO 1 and ties BUSY (GPIO 4) to GND as a "panel
ready" stub, on an ESP32-S3 DevKitC board standing in for the TinyS3. Watch the
serial monitor for `wake=.. ldr=.. drawing shape #..`.

**B. Zero-install web demo (Arduino).**
Paste `wokwi/sketch.ino` + `wokwi/diagram.json` into a new ESP32 project at
<https://wokwi.com>. LEDs show state (green = happy, red = cry, yellow =
reading) because Wokwi has no UC8151D e-paper part.

---

## Power & battery

| Block | Current | Duty |
|-------|---------|------|
| ESP32-S3 active (boot + update ~3 s) | ~80 mA | every 5 min |
| ESP32-S3 deep sleep | ~15 µA | otherwise |
| E-paper refresh | ~15 mA | ~2–3 s / update |

≈ **24 mAh/day** → ~168 mAh for a week → **use a 300–500 mAh LiPo** (1.5–2 weeks
with margin). Connect to the TinyS3 VBAT/JST pads. See `HARDWARE.md` for details.

---

## Tuning tips

- **LDR threshold:** log the raw value in dark vs. light and set
  `LIGHT_THRESHOLD` between them (default `1800` of 4095).
- **Longer battery life:** increase `WAKE_INTERVAL_SEC`, or only refresh when
  the chosen shape actually changes (skip identical full refreshes).
- **Ghosting:** e-paper slowly ghosts after many updates; a periodic full
  refresh (already full-update each time here) keeps it crisp.
- **Different panel/wiring:** change the pin `#define`s in `src/epaper.c` and
  the ADC channel in `src/main.c`. If the image is garbled, confirm the panel
  is 250×122 and the controller is UC8151D (the driver here targets that).

---

## Troubleshooting

- **Display stays white** — check BUSY wiring (needs a pull-up; it is high while
  the panel is busy) and confirm RST is not held low.
- **Garbled image** — the panel must be 250×122. Two controllers share that
  panel size: this driver targets **UC8151D**; the older monolithic demo in git
  history targeted **SSD1680** and used GPIO 11/12, which the TinyS3 does not
  break out. If your module is SSD1680, the init sequence differs.
- **Slow refresh** — full refresh takes ~2–3 s by design. Partial update
  (`CMD_PARTIAL_WINDOW` 0x90 / `CMD_PARTIAL_IN` 0x91) would cut that, at the
  cost of ghosting.
- **Build fails after changing the board file** — `pio run --target clean`.

## Reference

- [TinyS3 pinout](https://esp32s3.com/tinys3.html) — GPIO 8/9 are the SDA/SCL
  header pins used for SPI here; there is no GPIO 11/12 on this board.
- [UC8151D / SSD1680 panel notes](https://www.waveshare.com/w/upload/9/90/SSD1680.pdf)
- [ESP-IDF SPI master API](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/spi_master.html)
- [ESP-IDF ADC oneshot API](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/adc_oneshot.html)

## History

This repository started as a monolithic SSD1680 demo (`src/main.c`, 345 lines,
single file). It now holds the bookmark application with the panel driver split
out into `src/epaper.c`, wired for the TinyS3 header pins that actually exist.
The old demo is still readable at commit `a72dd62`.
