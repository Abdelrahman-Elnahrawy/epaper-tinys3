/*
 * ESP-IDF native driver for 2.13" B/W e-paper (250x122, UC8151D), SPI.
 * Ported from https://github.com/Abdelrahman-Elnahrawy/epaper-tinys3
 * Target: Unexpected Maker TinyS3 (ESP32-S3).
 */

#include <string.h>
#include "epaper.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "epaper";

/* ---- TinyS3 pin definitions (Unexpected Maker TinyS3, ESP32-S3) ----
 * The TinyS3 does NOT expose GPIO 11/12. Its STEMMA/board labels are:
 *   SDA = GPIO 8, SCL = GPIO 9. The e-paper module's SDA (DIN) and SCL (CLK)
 *   lines connect to those two pins (confirmed working).
 * CS/DC/RST/BUSY use free header GPIOs. Adjust to match your wiring.
 */
#define PIN_SDA   GPIO_NUM_8    /* TinyS3 SDA / panel DIN / MOSI */
#define PIN_SCL   GPIO_NUM_9    /* TinyS3 SCL / panel CLK / SCLK */
#define PIN_MISO  -1            /* panel has no MISO */
#define PIN_CS    GPIO_NUM_7
#define PIN_DC    GPIO_NUM_6
#define PIN_RST   GPIO_NUM_5
#define PIN_BUSY  GPIO_NUM_4

/* ---- UC8151D commands ---- */
#define CMD_PANEL_SETTING       0x00
#define CMD_POWER_SETTING       0x01
#define CMD_POWER_OFF           0x02
#define CMD_POWER_ON            0x04
#define CMD_BOOSTER_SOFT_START  0x06
#define CMD_DEEP_SLEEP          0x07
#define CMD_DATA_START_TRANS_1  0x10
#define CMD_DISPLAY_REFRESH     0x12
#define CMD_PLL_CONTROL         0x30
#define CMD_VCOM_INTERVAL       0x50
#define CMD_TCON_SETTING        0x60
#define CMD_TCON_RESOLUTION     0x61
#define CMD_VCM_DC_SETTING      0x82

static spi_device_handle_t spi;

uint8_t epaper_buf[EPAPER_BUF_SIZE];

/* ---- low-level SPI ---- */
static void epd_cmd(uint8_t cmd) {
    gpio_set_level(PIN_DC, 0);
    spi_transaction_t t = { .length = 8, .tx_buffer = &cmd };
    ESP_ERROR_CHECK(spi_device_transmit(spi, &t));
}

static void epd_data(uint8_t data) {
    gpio_set_level(PIN_DC, 1);
    spi_transaction_t t = { .length = 8, .tx_buffer = &data };
    ESP_ERROR_CHECK(spi_device_transmit(spi, &t));
}

static void epd_data_buf(const uint8_t *data, size_t len) {
    gpio_set_level(PIN_DC, 1);
    spi_transaction_t t = { .length = len * 8, .tx_buffer = data };
    ESP_ERROR_CHECK(spi_device_transmit(spi, &t));
}

static void epd_wait_busy(void) {
    /* BUSY high = busy on this panel */
    int guard = 0;
    while (gpio_get_level(PIN_BUSY) == 1) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (++guard > 2000) {           /* ~20 s safety timeout */
            ESP_LOGW(TAG, "BUSY timeout");
            break;
        }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
}

static void epd_reset(void) {
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
}

static void epd_hw_init(void) {
    spi_bus_config_t bus = {
        .mosi_io_num = PIN_SDA,   /* SDA / DIN */
        .miso_io_num = PIN_MISO,
        .sclk_io_num = PIN_SCL,   /* SCL / CLK */
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = EPAPER_BUF_SIZE + 16,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 4 * 1000 * 1000,
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 7,
        .flags = SPI_DEVICE_HALFDUPLEX,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &spi));

    gpio_config_t out = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&out));

    gpio_config_t in = {
        .pin_bit_mask = (1ULL << PIN_BUSY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&in));
}

static void epd_panel_init(void) {
    epd_reset();
    epd_wait_busy();

    epd_cmd(CMD_BOOSTER_SOFT_START);
    epd_data(0x17);
    epd_data(0x17);
    epd_data(0x17);

    epd_cmd(CMD_POWER_SETTING);
    epd_data(0x03);
    epd_data(0x00);
    epd_data(0x2B);
    epd_data(0x2B);
    epd_data(0x09);

    epd_cmd(CMD_POWER_ON);
    epd_wait_busy();

    epd_cmd(CMD_PANEL_SETTING);
    epd_data(0x1F);

    epd_cmd(CMD_PLL_CONTROL);
    epd_data(0x3C);

    epd_cmd(CMD_TCON_RESOLUTION);
    epd_data(EPAPER_WIDTH >> 8);
    epd_data(EPAPER_WIDTH & 0xFF);
    epd_data(EPAPER_HEIGHT >> 8);
    epd_data(EPAPER_HEIGHT & 0xFF);

    epd_cmd(CMD_VCOM_INTERVAL);
    epd_data(0x17);

    epd_cmd(CMD_TCON_SETTING);
    epd_data(0x22);

    epd_cmd(CMD_VCM_DC_SETTING);
    epd_data(0x1E);
}

/* ---- public API ---- */
void epaper_init(void) {
    epd_hw_init();
    epd_panel_init();
    ESP_LOGI(TAG, "e-paper initialized (UC8151D 250x122)");
}

void epaper_clear(void) {
    memset(epaper_buf, 0xFF, EPAPER_BUF_SIZE);  /* 1 = white */
}

void epaper_set_pixel(uint16_t x, uint16_t y, uint8_t on) {
    if (x >= EPAPER_WIDTH || y >= EPAPER_HEIGHT) return;
    size_t idx = ((size_t)y * EPAPER_WIDTH + x) / 8;
    uint8_t mask = 0x80u >> (x % 8);
    if (on) epaper_buf[idx] &= ~mask;   /* 0 = black */
    else    epaper_buf[idx] |= mask;    /* 1 = white */
}

void epaper_update(void) {
    epd_cmd(CMD_DATA_START_TRANS_1);
    epd_data_buf(epaper_buf, EPAPER_SEND_SIZE);

    epd_cmd(CMD_DISPLAY_REFRESH);
    epd_wait_busy();
}

void epaper_sleep(void) {
    epd_cmd(CMD_POWER_OFF);
    epd_wait_busy();
    epd_cmd(CMD_DEEP_SLEEP);
    epd_data(0xA5);
}
