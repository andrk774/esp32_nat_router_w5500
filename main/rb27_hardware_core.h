// Pure helpers for the Waveshare universal target. Pin assignments follow
// the ESP32-S3-ETH schematic with no camera or external JTAG probe attached.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

enum {
    UPS_BAT = 1, UPS_LOW = 2, TF_CS = 4, TF_MISO = 5, TF_MOSI = 6, TF_CLK = 7,
    TFT_CLK = 15, MODEM_EN = 16, HW_SDA = 17, HW_SCL = 18,
    TFT_MOSI = 38, BTN_WAN = 39, BTN_VPN = 41, BTN_MODEM = 42, TFT_DC = 47, TFT_CS = 48
};

#define HW_PIN(n) (UINT64_C(1) << (n))
#define HW_I2C (HW_PIN(HW_SDA) | HW_PIN(HW_SCL))
#define HW_TF (HW_PIN(TF_CS) | HW_PIN(TF_MISO) | HW_PIN(TF_MOSI) | HW_PIN(TF_CLK))
#define HW_TFT (HW_PIN(TFT_CLK) | HW_PIN(TFT_MOSI) | HW_PIN(TFT_DC) | HW_PIN(TFT_CS))
#define HW_BUTTONS (HW_PIN(BTN_WAN) | HW_PIN(BTN_VPN) | HW_PIN(BTN_MODEM))
#define HW_UPS (HW_PIN(UPS_BAT) | HW_PIN(UPS_LOW))
#define HW_POWER HW_PIN(MODEM_EN)

static inline bool hw_has_pin(uint64_t pins, int pin)
{
    return pin >= 0 && pin < 64 && (pins & HW_PIN(pin));
}

typedef struct {
    uint8_t version, rtc, ina, ups, tf, tft, buttons, power, shunt_mohm;
} hw_config_t;

static inline bool hw_valid(const hw_config_t *c)
{
    return c->version == 1 && c->rtc <= 1 && c->ina <= 1 && c->ups <= 1 &&
           c->tf <= 1 && c->tft <= 1 && c->buttons <= 1 && c->power <= 1 &&
           c->shunt_mohm >= 1 && c->shunt_mohm <= 100;
}

static inline uint64_t hw_pins(const hw_config_t *c)
{
    return ((c->rtc || c->ina) ? HW_I2C : 0) | (c->tf ? HW_TF : 0) |
           (c->tft ? HW_TFT : 0) | (c->ups ? HW_UPS : 0) |
           (c->buttons ? HW_BUTTONS : 0) | (c->power ? HW_POWER : 0);
}

static inline bool hw_oled_conflict(uint64_t pins, int sda, int scl)
{
    if (sda == HW_SDA && scl == HW_SCL) return false;
    return hw_has_pin(pins, sda) || hw_has_pin(pins, scl);
}

static inline int rtc_decimal(uint8_t v)
{
    return (v & 15) > 9 ? -1 : 10 * (v >> 4) + (v & 15);
}

static inline uint8_t rtc_bcd(int v) { return (v / 10) * 16 + v % 10; }

// Reject oscillator stop, invalid BCD/calendar dates and century rollover.
// DS3231 always holds UTC, independent of the router's configured time zone.
static inline int64_t rtc_epoch(const uint8_t p[7], uint8_t status)
{
    if (status & 0x80 || p[2] & 0x80 || p[5] & 0x80 || p[3] < 1 || p[3] > 7) return 0;
    int s = rtc_decimal(p[0]), m = rtc_decimal(p[1]), h = rtc_decimal(p[2]);
    if (p[2] & 0x40) {
        h = rtc_decimal(p[2] & 0x1f);
        if (h < 1 || h > 12) return 0;
        h = h % 12 + ((p[2] & 0x20) ? 12 : 0);
    }
    int day = rtc_decimal(p[4]), month = rtc_decimal(p[5]), y = rtc_decimal(p[6]);
    if (s < 0 || s > 59 || m < 0 || m > 59 || h < 0 || h > 23 || y < 24 || y > 99 ||
        month < 1 || month > 12 || day < 1) return 0;
    static const int lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int days = 10957 + 365 * y + (y + 3) / 4; // Jan 1, 2000 + preceding years
    for (int i = 1; i <= month; ++i) {
        int count = lengths[i-1] + (i == 2 && y % 4 == 0);
        if (i < month) days += count;
        else if (day > count) return 0;
    }
    return (days + day - 1) * INT64_C(86400) + h * 3600 + m * 60 + s;
}

// INA226 shunt LSB 2.5 uV, bus LSB 1.25 mV. Reject a saturated shunt reading.
static inline bool ina_sample(uint16_t bus, int16_t shunt, int mohm, int *mv, int *ma)
{
    if (bus > 28800 || shunt == INT16_MIN || shunt == INT16_MAX ||
        mohm < 1 || mohm > 100) return false;
    *mv = (bus * 5 + 2) / 4;
    *ma = (shunt * 5 + (shunt < 0 ? -mohm : mohm)) / (mohm * 2);
    return true;
}

// Never accept a button held at boot. A stable release rearms one action.
// Long I/O stalls interrupt the hold and cannot count as a sampled press.
typedef struct {
    int64_t changed_ms, sampled_ms;
    bool last, armed;
} hw_button_t;

static inline bool hw_press(hw_button_t *b, bool pressed, int64_t now_ms)
{
    if (!b->sampled_ms || b->last != pressed || now_ms - b->sampled_ms > 250) {
        b->changed_ms = now_ms;
        b->last = pressed;
    }
    b->sampled_ms = now_ms;
    if (!pressed && now_ms - b->changed_ms >= 100) b->armed = true;
    if (pressed && b->armed && now_ms - b->changed_ms >= 1500) {
        b->armed = false;
        return true;
    }
    return false;
}

// Require two seconds of consistent active-low UPS levels. A brief I/O
// delay can slow detection, but must not turn a glitch into a notice.
typedef struct {
    int bits;
    int64_t sampled_ms, changed_ms;
} hw_ups_t;

static inline bool hw_stable_ups(hw_ups_t *u, int bits, int64_t now_ms)
{
    if (!u->sampled_ms || u->bits != bits || now_ms - u->sampled_ms > 500) {
        u->changed_ms = now_ms;
        u->bits = bits;
    }
    u->sampled_ms = now_ms;
    return now_ms - u->changed_ms >= 2000;
}
