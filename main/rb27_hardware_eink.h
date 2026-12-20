// Waveshare 1.54" black/white V2, SSD1681. The ST7789 and E-Ink
// configurations are mutually exclusive and use the same software SPI.
#pragma once
#include "../components/oled_display/font5x7.h"
#include "rb27_hardware_core.h"

typedef struct { char line[10][17]; } eink_page_t;

static bool eink_configure(void)
{
    gpio_config_t out = {.pin_bit_mask = HW_TFT | HW_PIN(EINK_RST), .mode = GPIO_MODE_OUTPUT};
    gpio_config_t in = {.pin_bit_mask = HW_PIN(EINK_BUSY), .mode = GPIO_MODE_INPUT,
                        .pull_up_en = GPIO_PULLUP_ENABLE};
    return gpio_set_level(TFT_CS, 1) == ESP_OK && gpio_set_level(TFT_CLK, 0) == ESP_OK &&
           gpio_set_level(EINK_RST, 1) == ESP_OK && gpio_config(&in) == ESP_OK &&
           gpio_config(&out) == ESP_OK;
}

static bool eink_wait(bool busy, int timeout_ms)
{
    int64_t deadline = esp_timer_get_time() + timeout_ms * 1000;
    while (gpio_get_level(EINK_BUSY) != (int)busy) {
        if (esp_timer_get_time() >= deadline) return false;
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
    }
    return true;
}

static void eink_send(uint8_t command, const uint8_t *p, size_t n)
{
    gpio_set_level(TFT_CS, 0);
    tft_command(command);
    for (size_t i = 0; i < n; ++i) tft_byte(p[i]);
    gpio_set_level(TFT_CS, 1);
}

// Stream 25 bytes per scan line, 16 double-size ASCII cells per row.
static void eink_frame(const eink_page_t *page)
{
    gpio_set_level(TFT_CS, 0);
    tft_command(0x24);
    for (int y = 0; y < 200; ++y) {
        int dy = y % 20 - 3;
        uint8_t byte = 0;
        for (int x = 0; x < 200; ++x) {
            int dx = x - 4;
            bool ink = false;
            if (dx >= 0 && dx < 192 && dy >= 0 && dy < 14 && dx % 12 < 10) {
                unsigned char c = page->line[y/20][dx/12];
                if (c >= 32 && c <= 126)
                    ink = font5x7[(c-32)*5 + (dx%12)/2] & (1u << (dy/2));
            }
            byte = (byte << 1) | !ink;
            if ((x & 7) == 7) tft_byte(byte);
        }
    }
    gpio_set_level(TFT_CS, 1);
}

static bool eink_draw(const eink_page_t *page)
{
    gpio_set_level(EINK_RST, 0);
    // This panel's reset pulse is shorter than the router's 10 ms RTOS tick.
    esp_rom_delay_us(2000);
    gpio_set_level(EINK_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20) + 1);
    if (!eink_wait(false, 2000)) return false;
    eink_send(0x12, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(10) + 1);
    if (!eink_wait(false, 2000)) return false;
    static const struct { uint8_t cmd, count, data[4]; } init[] = {
        {0x01, 3, {199,0,0}}, {0x11, 1, {3}}, {0x44, 2, {0,24}},
        {0x45, 4, {0,0,199,0}}, {0x3c, 1, {5}}, {0x18, 1, {0x80}},
        {0x4e, 1, {0}}, {0x4f, 2, {0,0}}
    };
    for (unsigned i = 0; i < sizeof(init)/sizeof(*init); ++i)
        eink_send(init[i].cmd, init[i].data, init[i].count);
    eink_frame(page);
    eink_send(0x22, (uint8_t[]){0xf7}, 1);
    eink_send(0x20, NULL, 0);
    // Require a complete active-high BUSY pulse, including on a missing panel.
    if (!eink_wait(true, 500) || !eink_wait(false, 8000)) return false;
    eink_send(0x10, (uint8_t[]){1}, 1);
    return true;
}
