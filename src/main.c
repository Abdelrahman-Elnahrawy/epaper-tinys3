/*
 * ESP-IDF Native E-Paper Driver for 2.13" B/W Display (SSD1680 / UC8151D)
 * Resolution: 250x122
 * Interface: SPI
 * Target: ESP32-S3 (TinyS3)
 */

#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_sleep.h"

static const char *TAG = "EPD_2IN13";

// TinyS3 Pin Definitions
#define PIN_SPI_SCLK    12
#define PIN_SPI_MOSI    11
#define PIN_SPI_MISO    13
#define PIN_EPD_CS      10
#define PIN_EPD_DC      8
#define PIN_EPD_RST     9
#define PIN_EPD_BUSY    7

// Display Dimensions
#define EPD_WIDTH       250
#define EPD_HEIGHT      122
#define EPD_BUFFER_SIZE ((EPD_WIDTH * EPD_HEIGHT) / 8)

// SSD1680 Commands
#define CMD_PANEL_SETTING           0x00
#define CMD_POWER_SETTING           0x01
#define CMD_POWER_OFF               0x02
#define CMD_POWER_OFF_SEQ           0x03
#define CMD_POWER_ON                0x04
#define CMD_POWER_ON_MEASURE        0x05
#define CMD_BOOSTER_SOFT_START      0x06
#define CMD_DEEP_SLEEP              0x07
#define CMD_DATA_START_TRANS_1      0x10  // Black/White data
#define CMD_DATA_STOP               0x11
#define CMD_DISPLAY_REFRESH         0x12
#define CMD_DATA_START_TRANS_2      0x13  // Red data (not used for B/W)
#define CMD_PLL_CONTROL             0x30
#define CMD_TEMP_CALIBRATION        0x40
#define CMD_TEMP_SENSOR_SELECT      0x41
#define CMD_TEMP_SENSOR_WRITE       0x42
#define CMD_TEMP_SENSOR_READ        0x43
#define CMD_VCOM_INTERVAL           0x50
#define CMD_LOW_POWER_DETECT        0x51
#define CMD_TCON_SETTING            0x60
#define CMD_TCON_RESOLUTION         0x61
#define CMD_SOURCE_GATE_START       0x62
#define CMD_GET_STATUS              0x71
#define CMD_AUTO_MEASURE_VCOM       0x80
#define CMD_READ_VCOM_VALUE         0x81
#define CMD_VCM_DC_SETTING          0x82
#define CMD_PARTIAL_WINDOW          0x90
#define CMD_PARTIAL_IN              0x91
#define CMD_PARTIAL_OUT             0x92
#define CMD_PROGRAM_MODE            0xA0
#define CMD_ACTIVE_PROGRAM          0xA1
#define CMD_READ_OTP                0xA2
#define CMD_CASCADE_SETTING         0xE0
#define CMD_POWER_SAVING            0xE3
#define CMD_FORCE_TEMP              0xE5

// SPI handle
static spi_device_handle_t spi_handle;

// Frame buffer
static uint8_t *frame_buffer = NULL;

// Forward declarations
static void epd_spi_init(void);
static void epd_gpio_init(void);
static void epd_reset(void);
static void epd_wait_busy(void);
static void epd_send_cmd(uint8_t cmd);
static void epd_send_data(uint8_t data);
static void epd_send_data_buf(const uint8_t *data, size_t len);
static void epd_init_display(void);
static void epd_clear(uint8_t color);
static void epd_display_frame(void);
static void epd_sleep(void);

void app_main(void)
{
    ESP_LOGI(TAG, "Starting TinyS3 E-Paper 2.13\" Demo");

    // Initialize GPIO and SPI
    epd_gpio_init();
    epd_spi_init();

    // Allocate frame buffer
    frame_buffer = heap_caps_malloc(EPD_BUFFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!frame_buffer) {
        ESP_LOGE(TAG, "Failed to allocate frame buffer");
        return;
    }
    ESP_LOGI(TAG, "Frame buffer allocated: %d bytes", EPD_BUFFER_SIZE);

    // Initialize display
    epd_init_display();

    // Clear to white
    ESP_LOGI(TAG, "Clearing display to white...");
    epd_clear(0xFF);  // 0xFF = white (all bits 1)
    epd_display_frame();
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Draw test pattern
    ESP_LOGI(TAG, "Drawing test pattern...");
    epd_clear(0xFF);

    // Draw border (black = 0x00)
    for (int x = 0; x < EPD_WIDTH; x++) {
        frame_buffer[x / 8] &= ~(0x80 >> (x % 8));  // Top border
        frame_buffer[((EPD_HEIGHT - 1) * EPD_WIDTH + x) / 8] &= ~(0x80 >> (x % 8));  // Bottom
    }
    for (int y = 0; y < EPD_HEIGHT; y++) {
        frame_buffer[(y * EPD_WIDTH) / 8] &= ~0x80;  // Left border
        frame_buffer[(y * EPD_WIDTH + EPD_WIDTH - 1) / 8] &= ~(0x80 >> ((EPD_WIDTH - 1) % 8));  // Right
    }

    // Draw diagonal lines
    for (int i = 0; i < EPD_WIDTH; i += 8) {
        int y = (i * EPD_HEIGHT) / EPD_WIDTH;
        if (y < EPD_HEIGHT) {
            frame_buffer[(y * EPD_WIDTH + i) / 8] &= ~(0x80 >> (i % 8));
        }
    }

    // Draw a rectangle (filled)
    for (int y = 30; y < 70; y++) {
        for (int x = 20; x < 100; x++) {
            frame_buffer[(y * EPD_WIDTH + x) / 8] &= ~(0x80 >> (x % 8));
        }
    }

    // Draw text-like pattern (simulated "TinyS3")
    // Just some pixels to show it works
    for (int y = 80; y < 95; y++) {
        for (int x = 30; x < 120; x++) {
            if ((x + y) % 4 == 0) {
                frame_buffer[(y * EPD_WIDTH + x) / 8] &= ~(0x80 >> (x % 8));
            }
        }
    }

    epd_display_frame();

    ESP_LOGI(TAG, "Display updated. Entering deep sleep...");

    // Put display to sleep
    epd_sleep();

    // Deep sleep until reset
    esp_deep_sleep_start();
}

static void epd_spi_init(void)
{
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_SPI_MOSI,
        .miso_io_num = PIN_SPI_MISO,
        .sclk_io_num = PIN_SPI_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = EPD_BUFFER_SIZE + 16,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = 4 * 1000 * 1000,  // 4 MHz
        .mode = 0,
        .spics_io_num = PIN_EPD_CS,
        .queue_size = 7,
        .flags = SPI_DEVICE_HALFDUPLEX,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev_cfg, &spi_handle));

    ESP_LOGI(TAG, "SPI initialized");
}

static void epd_gpio_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_EPD_DC) | (1ULL << PIN_EPD_RST) | (1ULL << PIN_EPD_BUSY),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    // DC and RST as output
    io_conf.pin_bit_mask = (1ULL << PIN_EPD_DC) | (1ULL << PIN_EPD_RST);
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    // BUSY as input
    io_conf.pin_bit_mask = (1ULL << PIN_EPD_BUSY);
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    ESP_LOGI(TAG, "GPIO initialized");
}

static void epd_reset(void)
{
    gpio_set_level(PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_EPD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
}

static void epd_wait_busy(void)
{
    ESP_LOGD(TAG, "Waiting for BUSY...");
    while (gpio_get_level(PIN_EPD_BUSY) == 1) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    ESP_LOGD(TAG, "BUSY released");
    vTaskDelay(pdMS_TO_TICKS(10));
}

static void epd_send_cmd(uint8_t cmd)
{
    gpio_set_level(PIN_EPD_DC, 0);  // Command mode
    spi_transaction_t t = {
        .length = 8,
        .tx_buffer = &cmd,
    };
    ESP_ERROR_CHECK(spi_device_transmit(spi_handle, &t));
}

static void epd_send_data(uint8_t data)
{
    gpio_set_level(PIN_EPD_DC, 1);  // Data mode
    spi_transaction_t t = {
        .length = 8,
        .tx_buffer = &data,
    };
    ESP_ERROR_CHECK(spi_device_transmit(spi_handle, &t));
}

static void epd_send_data_buf(const uint8_t *data, size_t len)
{
    gpio_set_level(PIN_EPD_DC, 1);  // Data mode
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
    };
    ESP_ERROR_CHECK(spi_device_transmit(spi_handle, &t));
}

static void epd_init_display(void)
{
    ESP_LOGI(TAG, "Initializing display...");

    epd_reset();
    epd_wait_busy();

    // Booster Soft Start
    epd_send_cmd(CMD_BOOSTER_SOFT_START);
    epd_send_data(0x17);
    epd_send_data(0x17);
    epd_send_data(0x17);

    // Power Setting
    epd_send_cmd(CMD_POWER_SETTING);
    epd_send_data(0x03);  // VDS_EN, VDG_EN
    epd_send_data(0x00);  // VCOM_HV, VGHL_LV[1], VGHL_LV[0]
    epd_send_data(0x2B);  // VDH
    epd_send_data(0x2B);  // VDL
    epd_send_data(0x09);  // VDHR

    // Power On
    epd_send_cmd(CMD_POWER_ON);
    epd_wait_busy();

    // Panel Setting
    epd_send_cmd(CMD_PANEL_SETTING);
    epd_send_data(0x1F);  // KW=1, KWR=1, BW=1, UD=1, SHL=1, RST_N=1

    // PLL Control
    epd_send_cmd(CMD_PLL_CONTROL);
    epd_send_data(0x3C);  // 100Hz

    // Resolution
    epd_send_cmd(CMD_TCON_RESOLUTION);
    epd_send_data(EPD_WIDTH >> 8);
    epd_send_data(EPD_WIDTH & 0xFF);
    epd_send_data(EPD_HEIGHT >> 8);
    epd_send_data(EPD_HEIGHT & 0xFF);

    // VCOM Interval
    epd_send_cmd(CMD_VCOM_INTERVAL);
    epd_send_data(0x17);

    // TCON Setting
    epd_send_cmd(CMD_TCON_SETTING);
    epd_send_data(0x22);

    // VCM DC Setting
    epd_send_cmd(CMD_VCM_DC_SETTING);
    epd_send_data(0x1E);

    ESP_LOGI(TAG, "Display initialized");
}

static void epd_clear(uint8_t color)
{
    memset(frame_buffer, color, EPD_BUFFER_SIZE);
}

static void epd_display_frame(void)
{
    ESP_LOGI(TAG, "Refreshing display...");

    // Send black/white data
    epd_send_cmd(CMD_DATA_START_TRANS_1);
    epd_send_data_buf(frame_buffer, EPD_BUFFER_SIZE);

    // Display Refresh
    epd_send_cmd(CMD_DISPLAY_REFRESH);
    epd_wait_busy();

    ESP_LOGI(TAG, "Display refreshed");
}

static void epd_sleep(void)
{
    ESP_LOGI(TAG, "Putting display to sleep...");

    epd_send_cmd(CMD_POWER_OFF);
    epd_wait_busy();

    epd_send_cmd(CMD_DEEP_SLEEP);
    epd_send_data(0xA5);  // Check code
}