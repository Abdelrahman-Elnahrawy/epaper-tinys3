# TinyS3 E-Paper 2.13" Project (ESP-IDF via PlatformIO)

Pure ESP-IDF firmware for **Future Electronics 2.13" Black/White E-Paper** (250×122, SSD1680 controller, SPI) on **Unexpected Maker TinyS3** (ESP32-S3).

## Hardware Connections

| E-Paper Pin | TinyS3 GPIO | Notes |
|-------------|-------------|-------|
| VCC         | 3.3V        | 3.3V-5V tolerant |
| GND         | GND         | |
| SCLK (SCK)  | GPIO 12     | SPI Clock |
| MOSI (SDA)  | GPIO 11     | SPI Data In |
| CS          | GPIO 10     | Chip Select |
| DC          | GPIO 8      | Data/Command |
| RST         | GPIO 9      | Reset (active low) |
| BUSY        | GPIO 7      | Busy indicator (input w/ pull-up) |

## Project Structure

```
epaper-tinys3/
├── platformio.ini          # PlatformIO config (ESP-IDF framework)
├── CMakeLists.txt          # ESP-IDF project cmake
├── main/
│   ├── CMakeLists.txt      # Component registration
│   └── main.c              # Native ESP-IDF driver + demo
└── README.md               # This file
```

## Quick Start (VS Code + PlatformIO)

1. **Open in VS Code** → PlatformIO extension → `File > Open Folder` → select `epaper-tinys3`
2. **Connect TinyS3** via USB-C
3. **Build & Upload**: PlatformIO toolbar → `Build` → `Upload`
4. **Monitor**: PlatformIO toolbar → `Serial Monitor` (115200 baud)

## What the Demo Does

1. Initializes SPI @ 4 MHz with custom pins
2. Resets and configures SSD1680 controller
3. Clears display to white
4. Draws test pattern (borders, diagonals, rectangle, pixel pattern)
5. Refreshes e-paper (full update ~2-3 seconds)
6. Puts display to deep sleep
7. Puts ESP32-S3 to deep sleep (wake on reset button)

## Customizing

### Add Graphics
Edit `main/main.c` — the `frame_buffer` is a 1-bit-per-pixel buffer (3840 bytes). Helper macros:
```c
// Set pixel (x,y) to black
frame_buffer[(y * EPD_WIDTH + x) / 8] &= ~(0x80 >> (x % 8));

// Set pixel (x,y) to white
frame_buffer[(y * EPD_WIDTH + x) / 8] |= (0x80 >> (x % 8));
```

### Partial Update
For faster updates, use `CMD_PARTIAL_WINDOW` (0x90) + `CMD_PARTIAL_IN` (0x91) / `CMD_PARTIAL_OUT` (0x92) instead of full refresh.

### Deep Sleep Current
With display asleep and ESP32-S3 in deep sleep: ~20-50 µA typical.

## Troubleshooting

| Issue | Fix |
|-------|-----|
| Display stays white | Check BUSY pin wiring (must be pulled up), verify SPI pins |
| Garbled image | Confirm resolution 250×122 matches controller init |
| Slow refresh | 4 MHz SPI is safe; can try 8-10 MHz if wiring is short |
| Build fails | Run `pio run --target clean` then rebuild |

## References

- [TinyS3 Pinout](https://esp32s3.com/tinys3.html)
- [Future Electronics 2.13" Product](https://store.fut-electronics.com/products/lcd-2-13black-white-epaper)
- [SSD1680 Datasheet](https://www.waveshare.com/w/upload/9/90/SSD1680.pdf)
- [ESP-IDF SPI Master API](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/spi_master.html)