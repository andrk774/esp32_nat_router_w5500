#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rb27_hardware_core.h"

enum { ESP_OK, GPIO_MODE_OUTPUT, GPIO_MODE_INPUT, GPIO_PULLUP_ENABLE };
typedef struct { uint64_t pin_bit_mask; int mode, pull_up_en; } gpio_config_t;
typedef int i2c_master_dev_handle_t;
static int64_t ms;
#define pdMS_TO_TICKS(n) (n)
#define vTaskDelay(n) (ms += (n))
#define esp_rom_delay_us(us) (ms += (us) / 1000)
#define esp_timer_get_time() (ms * 1000)

static int sent, command;
static bool corrupt, busy, offline;
static int i2c_master_transmit(int dev, const uint8_t *data, size_t n, int timeout)
{
    assert(dev == 1 && n == 2 && timeout <= 100);
    command = data[0]*256 + data[1];
    sent++;
    return offline ? -1 : ESP_OK;
}

static int i2c_master_receive(int dev, uint8_t *data, size_t n, int timeout)
{
    assert(dev == 1 && timeout <= 100);
    if (command == 0xe4b8) {
        assert(n == 3);
        if (busy) memcpy(data,(uint8_t[]){0,0,0x81},3);
        else memcpy(data,(uint8_t[]){0,1,0xb0},3);
    } else {
        assert(command == 0xec05 && n == 9);
        memcpy(data,(uint8_t[]){0xbe,0xef,0x92, 0,0,0x81, 0,1,0xb0},9);
        // 0x04b0 = 1200 ppm
        data[0] = 0x04;
        data[1] = 0xb0;
        data[2] = 0xbd;
        if (corrupt) data[8] ^= 1;
    }
    return ESP_OK;
}

static int pin, state, painted, black;
static bool disconnected, stuck;
static int64_t busy_until;
static int gpio_config(const gpio_config_t *io)
{
    if (io->mode == GPIO_MODE_OUTPUT)
        assert(io->pin_bit_mask == (HW_TFT|HW_PIN(EINK_RST)));
    else assert(io->pin_bit_mask == HW_PIN(EINK_BUSY) && io->pull_up_en);
    return ESP_OK;
}
static int gpio_set_level(int gpio, int level)
{
    assert(hw_has_pin(HW_EINK,gpio) && gpio != EINK_BUSY);
    if (gpio == TFT_CS) pin = level;
    return ESP_OK;
}
static int gpio_get_level(int gpio)
{
    assert(gpio == EINK_BUSY);
    return stuck || (!disconnected && ms < busy_until);
}
static void tft_byte(uint8_t value)
{
    assert(!pin);
    if (state == 0x24) {
        painted++;
        if (value != 0xff) black++;
    }
}
static void tft_command(uint8_t cmd)
{
    assert(!pin);
    state = cmd;
    if (cmd == 0x20) busy_until = ms + 1200;
}

#include "rb27_hardware_scd.h"
#include "rb27_hardware_eink.h"

int main(void)
{
    scd_t s = {0};
    assert(!scd_poll(&s,1,100,1200) && command == 0x3f86);
    assert(!scd_poll(&s,1,500,1200) && sent == 1);
    assert(!scd_poll(&s,1,800,1200) && command == 0x21b1);
    assert(!scd_poll(&s,1,5500,1200) && sent == 2);
    busy = true;
    assert(!scd_poll(&s,1,6000,1200) && command == 0xe4b8 && !s.sample_ms);
    busy = false;
    assert(scd_poll(&s,1,7100,1200) == 1 && s.ppm == 1200 && s.sample_ms == 7100);
    assert(!scd_poll(&s,1,13000,1250) && s.high); // alarm hysteresis
    assert(scd_poll(&s,1,19000,1300) == -1 && !s.high);
    corrupt = true;
    assert(!scd_poll(&s,1,25000,1200) && !s.sample_ms);
    corrupt = false;
    offline = true;
    assert(!scd_poll(&s,1,36000,1200) && !s.sample_ms);

    eink_page_t page = {{"RouterBox S3","Internet OK"}};
    assert(eink_configure());
    assert(eink_draw(&page) && pin && state == 0x10 && painted == 5000 && black > 0);
    stuck = true;
    int64_t start = ms;
    assert(!eink_draw(&page) && pin && ms - start < 10000);
    stuck = false;
    disconnected = true;
    start = ms;
    assert(!eink_draw(&page) && pin && ms - start < 10000);
    puts("SCD4x CRC, readiness, recovery and E-Ink frame and BUSY simulation passed");
}
