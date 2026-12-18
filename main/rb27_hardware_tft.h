// ST7789 240x240 with CS, RGB and zero RAM offset. Software SPI keeps both
// hardware controllers dedicated to Ethernet and the onboard TF socket.
#pragma once
#include "../components/oled_display/font5x7.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rb27_hardware_core.h"

#define TFT_WHITE 0xffff
#define TFT_GREEN 0x5f75
#define TFT_AMBER 0xfd85
#define TFT_BLUE  0x66df
#define TFT_BG    0x08c4

static void tft_byte(uint8_t x)
{
    for (int i = 0; i < 8; ++i, x <<= 1) {
        gpio_set_level(TFT_MOSI, x >> 7);
        gpio_set_level(TFT_CLK, 1);
        gpio_set_level(TFT_CLK, 0);
    }
}

static void tft_command(uint8_t command)
{
    gpio_set_level(TFT_DC, 0);
    tft_byte(command);
    gpio_set_level(TFT_DC, 1);
}

static bool tft_init(void)
{
    const gpio_config_t outputs = {.pin_bit_mask = HW_TFT, .mode = GPIO_MODE_OUTPUT};
    if (gpio_config(&outputs) != ESP_OK) return false;
    gpio_set_level(TFT_CLK, 0);
    gpio_set_level(TFT_CS, 0);
    tft_command(0x01); // software reset
    vTaskDelay(pdMS_TO_TICKS(160));
    tft_command(0x11); // sleep out
    vTaskDelay(pdMS_TO_TICKS(150));
    tft_command(0x3a);
    tft_byte(0x55); // RGB565
    tft_command(0x36);
    tft_byte(0);
    tft_command(0x21); // IPS inversion
    tft_command(0x13);
    tft_command(0x29);
    gpio_set_level(TFT_CS, 1);
    return true;
}

// Redraw only changed rows, never allocate a full frame.
static void tft_row(int row, const char *text, uint16_t color)
{
    static char lines[10][21];
    static uint16_t colors[10];
    char *line = lines[row];
    if (colors[row] == color && !strncmp(line, text, 20)) return;
    colors[row] = color;
    memset(line, 0, 21);
    strlcpy(line, text, 21);
    gpio_set_level(TFT_CS, 0);
    tft_command(0x2a);
    tft_byte(0); tft_byte(0); tft_byte(0); tft_byte(239);
    tft_command(0x2b);
    tft_byte(0); tft_byte(row * 24); tft_byte(0); tft_byte(row * 24 + 23);
    tft_command(0x2c);
    for (int y = 0; y < 24; ++y) {
        for (int i = 0; i < 20; ++i) {
            unsigned char c = line[i];
            const uint8_t *glyph = &font5x7[(c >= 32 && c <= 126 ? c - 32 : 0) * 5];
            for (int x = 0; x < 12; ++x) {
                bool set = x < 10 && y >= 5 && y < 19 && (glyph[x/2] & (1 << ((y-5)/2)));
                uint16_t pixel = set ? color : TFT_BG;
                tft_byte(pixel >> 8);
                tft_byte(pixel);
            }
        }
    }
    gpio_set_level(TFT_CS, 1);
    vTaskDelay(1);
}
