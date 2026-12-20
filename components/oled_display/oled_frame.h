#pragma once

#include <string.h>
#include "font5x7.h"

// One display task renders and transmits synchronously. Reserve the I2C
// data prefix in the same buffer, outside the region cleared by fb_clear.
static uint8_t packet_bytes[1 + FB_SIZE];
static uint8_t *const framebuffer = packet_bytes + 1;

static void fb_clear(void)
{
    memset(framebuffer, 0, FB_SIZE);
}

static inline void fb_set_pixel(int x, int y)
{
    if (x < 0 || x >= OLED_WIDTH || y < 0 || y >= OLED_HEIGHT)
        return;

    int page = y / 8;
    int bit  = y % 8;
    framebuffer[page * OLED_WIDTH + x] |= (1 << bit);
}

static void fb_draw_char(int col, int page, char c)
{
    if (col < 0 || col >= OLED_WIDTH - 4 || page < 0 || page >= OLED_PAGES)
        return;
    if (c < 0x20 || c > 0x7E)
        c = '?';
    const uint8_t *glyph = &font5x7[(c - 0x20) * 5];
    for (int i = 0; i < 5; i++) {
        framebuffer[page * OLED_WIDTH + col + i] = glyph[i];
    }
}

static inline uint8_t *fb_packet(void)
{
    packet_bytes[0] = 0x40;
    return packet_bytes;
}
