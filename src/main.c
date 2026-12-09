/*
 * Electronic Bookmark - TinyS3 (ESP32-S3) + 2.13" e-paper + LDR
 *
 * Wakes on a timer, reads ambient light (LDR), shows one of 10 shapes.
 * If the book is left unread for too long it shows a crying face.
 *
 * Display driver: src/epaper.c (UC8151D, ported from epaper-tinys3 repo).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include "esp_adc/adc_oneshot.h"

#include "epaper.h"

static const char *TAG = "bookmark";

/* ---------------- Pins ---------------- */
/* e-paper pins are defined in epaper.c. LDR (ADC) here. */
#define LDR_ADC_UNIT     ADC_UNIT_1
#define LDR_ADC_CHANNEL  ADC_CHANNEL_0     /* GPIO 1 = A0 on TinyS3 (ADC1_CH0) */

/* ---------------- Timing ----------------
 * TEST build uses a few-second interval so you can see behaviour quickly.
 * For production set:
 *   WAKE_INTERVAL_SEC  = 300      (5 minutes)
 *   CRY_THRESHOLD_SEC  = 172800   (2 days)
 */
#define WAKE_INTERVAL_SEC   5
#define CRY_THRESHOLD_SEC   20
#define CRY_THRESHOLD_WAKES (CRY_THRESHOLD_SEC / WAKE_INTERVAL_SEC)

#define LIGHT_THRESHOLD     1800           /* raw 12-bit; tune to your LDR */

/* ---------------- RTC retained across deep sleep ---------------- */
RTC_DATA_ATTR static uint32_t g_wake_count = 0;
RTC_DATA_ATTR static uint32_t g_last_read_wake = 0;

/* ---------------- LDR (ADC oneshot) ---------------- */
static adc_oneshot_unit_handle_t g_adc;

static void ldr_init(void) {
    adc_oneshot_unit_init_cfg_t unit = { .unit_id = LDR_ADC_UNIT };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &g_adc));
    adc_oneshot_chan_cfg_t chan = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(g_adc, LDR_ADC_CHANNEL, &chan));
}

static int ldr_read(void) {
    int raw = 0;
    adc_oneshot_read(g_adc, LDR_ADC_CHANNEL, &raw);
    return raw;
}

/* ---------------- Graphics primitives (1 = draw black) ---------------- */
static inline void gfx_pixel(int16_t x, int16_t y, uint8_t on) {
    epaper_set_pixel((uint16_t)x, (uint16_t)y, on ? 1 : 0);
}

static void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t on) {
    int16_t dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int16_t dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy, e2;
    for (;;) {
        gfx_pixel(x0, y0, on);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void gfx_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t on) {
    gfx_line(x, y, x + w - 1, y, on);
    gfx_line(x, y + h - 1, x + w - 1, y + h - 1, on);
    gfx_line(x, y, x, y + h - 1, on);
    gfx_line(x + w - 1, y, x + w - 1, y + h - 1, on);
}

static void gfx_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t on) {
    for (int16_t i = x; i < x + w; i++)
        for (int16_t j = y; j < y + h; j++)
            gfx_pixel(i, j, on);
}

static void gfx_fill_circle(int16_t x0, int16_t y0, int16_t r, uint8_t on) {
    for (int16_t y = -r; y <= r; y++)
        for (int16_t x = -r; x <= r; x++)
            if (x * x + y * y <= r * r) gfx_pixel(x0 + x, y0 + y, on);
}

/* ---------------- 10 premade shapes (canvas center ~125,61) ---------------- */
static void draw_happy(void) {
    int cx = 125, cy = 61, r = 40;
    gfx_fill_circle(cx, cy, r, 1);
    gfx_fill_circle(cx, cy, r - 4, 0);
    gfx_fill_circle(cx - 14, cy - 10, 5, 1);
    gfx_fill_circle(cx + 14, cy - 10, 5, 1);
    gfx_line(cx - 16, cy + 14, cx - 8, cy + 22, 1);
    gfx_line(cx + 16, cy + 14, cx + 8, cy + 22, 1);
    gfx_line(cx - 8, cy + 22, cx + 8, cy + 22, 1);
}

static void draw_cry(void) {
    int cx = 125, cy = 61, r = 40;
    gfx_fill_circle(cx, cy, r, 1);
    gfx_fill_circle(cx, cy, r - 4, 0);
    gfx_fill_circle(cx - 14, cy - 10, 5, 1);
    gfx_fill_circle(cx + 14, cy - 10, 5, 1);
    gfx_line(cx - 16, cy + 14, cx - 8, cy + 6, 1);
    gfx_line(cx + 16, cy + 14, cx + 8, cy + 6, 1);
    gfx_line(cx - 8, cy + 6, cx + 8, cy + 6, 1);
    gfx_line(cx - 14, cy - 5, cx - 14, cy + 8, 1);
    gfx_line(cx - 12, cy - 5, cx - 12, cy + 8, 1);
    gfx_line(cx + 14, cy - 5, cx + 14, cy + 8, 1);
    gfx_line(cx + 12, cy - 5, cx + 12, cy + 8, 1);
}

static void draw_sleeping(void) {
    int cx = 125, cy = 61, r = 40;
    gfx_fill_circle(cx, cy, r, 1);
    gfx_fill_circle(cx, cy, r - 4, 0);
    gfx_line(cx - 16, cy - 10, cx - 6, cy - 10, 1);
    gfx_line(cx + 16, cy - 10, cx + 6, cy - 10, 1);
    gfx_line(cx - 14, cy + 10, cx - 8, cy + 18, 1);
    gfx_line(cx + 14, cy + 10, cx + 8, cy + 18, 1);
    gfx_line(cx + 30, cy - 30, cx + 40, cy - 30, 1);
    gfx_line(cx + 40, cy - 30, cx + 34, cy - 24, 1);
    gfx_line(cx + 34, cy - 24, cx + 44, cy - 24, 1);
}

static void draw_book(void) {
    gfx_fill_rect(80, 20, 90, 70, 1);
    gfx_fill_rect(84, 24, 82, 62, 0);
    gfx_line(125, 20, 125, 90, 1);
}

static void draw_clock(void) {
    int cx = 125, cy = 61, r = 40;
    gfx_fill_circle(cx, cy, r, 1);
    gfx_fill_circle(cx, cy, r - 4, 0);
    gfx_fill_circle(cx, cy, 3, 1);
    gfx_line(cx, cy, cx, cy - 28, 1);
    gfx_line(cx, cy, cx + 24, cy + 8, 1);
}

static void draw_battery(void) {
    gfx_rect(100, 46, 50, 26, 1);
    gfx_rect(150, 52, 8, 12, 1);
    gfx_fill_rect(104, 50, 40, 18, 1);
}

static void draw_blank(void) { }

static void draw_check(void) {
    gfx_line(105, 61, 122, 78, 1);
    gfx_line(122, 78, 145, 55, 1);
}

static void draw_exclaim(void) {
    gfx_fill_rect(120, 30, 10, 50, 1);
    gfx_fill_circle(125, 92, 5, 1);
}

static void draw_heart(void) {
    int cx = 125, cy = 70;
    gfx_fill_circle(cx - 12, cy - 6, 10, 1);
    gfx_fill_circle(cx + 12, cy - 6, 10, 1);
    gfx_line(cx - 21, cy + 2, cx, cy + 26, 1);
    gfx_line(cx + 21, cy + 2, cx, cy + 26, 1);
}

typedef void (*shape_fn)(void);
static const shape_fn shape_table[10] = {
    draw_happy, draw_cry, draw_sleeping, draw_book, draw_clock,
    draw_battery, draw_blank, draw_check, draw_exclaim, draw_heart,
};

static void draw_selected_shape(uint8_t idx) {
    if (idx < 10) shape_table[idx]();
}

/* ---------------- App ---------------- */
void app_main(void) {
    epaper_init();

    ldr_init();
    int light = ldr_read();
    g_wake_count++;

    ESP_LOGI(TAG, "wake=%lu ldr=%d", (unsigned long)g_wake_count, light);

    if (light > LIGHT_THRESHOLD) {
        g_last_read_wake = g_wake_count;
        ESP_LOGI(TAG, "reading detected -> timestamp updated");
    }

    uint8_t shape = 0; /* happy */
    if ((g_wake_count - g_last_read_wake) > CRY_THRESHOLD_WAKES) {
        shape = 1; /* cry */
    }

    ESP_LOGI(TAG, "drawing shape #%u (%s)", shape,
             shape == 1 ? "cry face" : "happy");

    epaper_clear();
    draw_selected_shape(shape);
    epaper_update();
    epaper_sleep();

    ESP_LOGI(TAG, "deep sleep %u s", WAKE_INTERVAL_SEC);
    esp_sleep_enable_timer_wakeup((uint64_t)WAKE_INTERVAL_SEC * 1000000ULL);
    esp_deep_sleep_start();
}
