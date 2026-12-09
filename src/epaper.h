#ifndef EPAPER_H
#define EPAPER_H

#include <stdint.h>
#include <stddef.h>

/* 2.13" B/W e-paper, 250x122, UC8151D controller
 * (Future Electronics / WEACT-compatible module used by the reference repo) */
#define EPAPER_WIDTH   250
#define EPAPER_HEIGHT  122

/* Frame buffer is a continuous 1-bit-per-pixel stream (250 bits per row).
 * 250*122 = 30500 bits -> 3813 bytes (round up). We send 3812 bytes (the
 * controller consumes 250*122 bits; trailing unused bits are ignored). */
#define EPAPER_BUF_SIZE  (((EPAPER_WIDTH * EPAPER_HEIGHT) + 7) / 8)  /* 3813 */
#define EPAPER_SEND_SIZE ((EPAPER_WIDTH * EPAPER_HEIGHT) / 8)        /* 3812 */

extern uint8_t epaper_buf[EPAPER_BUF_SIZE];

void epaper_init(void);
void epaper_clear(void);
void epaper_set_pixel(uint16_t x, uint16_t y, uint8_t on);
void epaper_update(void);
void epaper_sleep(void);

#endif /* EPAPER_H */
