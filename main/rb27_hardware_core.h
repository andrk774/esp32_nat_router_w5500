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
    TFT_MOSI = 38, BTN_WAN = 39, FAN_EN = 40, BTN_VPN = 41, BTN_MODEM = 42, TFT_DC = 47, TFT_CS = 48
};

#define HW_PIN(n) (UINT64_C(1) << (n))
#define HW_I2C (HW_PIN(HW_SDA) | HW_PIN(HW_SCL))
#define HW_TF (HW_PIN(TF_CS) | HW_PIN(TF_MISO) | HW_PIN(TF_MOSI) | HW_PIN(TF_CLK))
#define HW_TFT (HW_PIN(TFT_CLK) | HW_PIN(TFT_MOSI) | HW_PIN(TFT_DC) | HW_PIN(TFT_CS))
#define HW_BUTTONS (HW_PIN(BTN_WAN) | HW_PIN(BTN_VPN) | HW_PIN(BTN_MODEM))
#define HW_UPS (HW_PIN(UPS_BAT) | HW_PIN(UPS_LOW))
#define HW_POWER HW_PIN(MODEM_EN)
#define HW_FAN HW_PIN(FAN_EN)
#define HW_TACH HW_PIN(BTN_MODEM)
#define HW_RELAYS (HW_PIN(BTN_WAN) | HW_PIN(BTN_VPN))
enum { EINK_RST = MODEM_EN, EINK_BUSY = BTN_MODEM, LOAD_EN = BTN_VPN };
#define HW_EINK (HW_TFT | HW_PIN(EINK_RST) | HW_PIN(EINK_BUSY))
#define HW_SHED HW_PIN(LOAD_EN)

static inline bool hw_has_pin(uint64_t pins, int pin)
{
    return pin >= 0 && pin < 64 && (pins & HW_PIN(pin));
}

// S3 boot straps, USB, unavailable pads, flash / PSRAM and UART0.
static inline bool hw_fixed_pin(int pin)
{
    return pin <= 0 || pin == 3 || pin == 19 || pin == 20 || (pin >= 22 && pin <= 37) ||
           (pin >= 43 && pin <= 46) || pin > 48;
}

enum { RGB_ONLINE, RGB_OFFLINE, RGB_TRAFFIC, RGB_UPS, RGB_LOW, RGB_HOT, RGB_COUNT };
enum { HW_LOG_DAYS = 31, HW_MAX_RELAY_SECONDS = 300 };

typedef struct {
    // First nine bytes exactly match the 2.7 x27_hw record.
    uint8_t version, rtc, ina, ups, tf, tft, buttons, power, shunt_mohm;
    uint8_t bme, gauge, fan, relays, saver, fan_c, low_pct, retention, rgb;
    uint8_t colors[RGB_COUNT][3];
    uint16_t sag_mv, capacity_wh;
    uint8_t ina219, reserved;
    uint8_t eink, co2, pwm, shed, ota_guard, reserved4;
    uint16_t co2_limit;
    uint8_t tach, ppr, tf_check, aging, battery_id, reserved5;
} hw_config_t;
#define HW_V1_SIZE offsetof(hw_config_t, bme)
#define HW_V2_SIZE offsetof(hw_config_t, sag_mv)
#define HW_V3_SIZE offsetof(hw_config_t, eink)
#define HW_V4_SIZE offsetof(hw_config_t, tach)
_Static_assert(HW_V4_SIZE == 50, "v4 hardware record layout changed");
_Static_assert(HW_V1_SIZE == 9, "v1 hardware record layout changed");
_Static_assert(HW_V2_SIZE == 36, "v2 hardware record layout changed");
_Static_assert(HW_V3_SIZE == 42, "v3 hardware record layout changed");

static inline hw_config_t hw_defaults(void)
{
    return (hw_config_t){
        .version = 5, .ppr = 2, .battery_id = 1, .shunt_mohm = 10, .fan_c = 40, .low_pct = 20, .co2_limit = 1200,
        .colors = {{0,160,48}, {220,0,0}, {80,180,255}, {255,120,0}, {255,0,120}, {150,0,255}}
    };
}

static inline bool hw_valid(const hw_config_t *c)
{
    if (c->reserved5 || c->tach > 1 || c->aging > 1 || c->tf_check > 1 ||
        (c->version < 5 && (c->tach || c->aging || c->tf_check)) ||
        (c->version == 5 && (!c->ppr || c->ppr > 4 || !c->battery_id)) ||
        (c->tach && (!c->fan || c->buttons || c->eink)) || (c->tf_check && !c->tf) ||
        (c->aging && (!c->ina || !c->capacity_wh || !c->gauge || !c->ups))) return false;
    if (c->reserved4 || c->eink > 1 || c->co2 > 1 || c->pwm > 1 || c->shed > 1 ||
        c->ota_guard > 1 || (c->version < 4 && (c->eink || c->co2 || c->pwm || c->shed || c->ota_guard)) ||
        (c->version >= 4 && (c->co2_limit < 600 || c->co2_limit > 5000)) ||
        (c->pwm && !c->fan) || (c->eink && (c->tft || c->power || c->buttons)) ||
        (c->shed && ((!c->gauge && !c->ups) || c->buttons || c->relays)) ||
        (c->ota_guard && ((!c->ina && !c->ups && !c->gauge) || (c->ina && !c->sag_mv)))) return false;
    if (c->ina219 > 1 || c->reserved || c->capacity_wh > 10000 ||
        (c->sag_mv && (c->sag_mv < 1000 || c->sag_mv > 25000)) ||
        (c->version < 3 && (c->sag_mv || c->capacity_wh || c->ina219))) return false;
    if (c->version == 1) {
        if (c->bme || c->gauge || c->fan || c->relays || c->saver || c->retention || c->rgb)
            return false;
    } else if ((c->version < 2 || c->version > 5) || c->bme > 1 || c->gauge > 1 || c->fan > 1 ||
               c->relays > 1 || c->saver > 1 || c->rgb > 1 || c->fan_c < 15 || c->fan_c > 80 ||
               c->low_pct < 5 || c->low_pct > 50 || c->retention > HW_LOG_DAYS ||
               (c->fan && !c->bme) || (c->relays && c->buttons) ||
               (c->saver && !c->ups) || (c->retention && !c->tf)) return false;
    return c->rtc <= 1 && c->ina <= 1 && c->ups <= 1 &&
           c->tf <= 1 && c->tft <= 1 && c->buttons <= 1 && c->power <= 1 &&
           c->shunt_mohm >= 1 && c->shunt_mohm <= 100;
}

static inline uint64_t hw_pins(const hw_config_t *c)
{
    return ((c->rtc || c->ina || c->bme || c->gauge || c->co2) ? HW_I2C : 0) |
           (c->eink ? HW_EINK : 0) | (c->shed ? HW_SHED : 0) |
           (c->tach ? HW_TACH : 0) | (c->fan ? HW_FAN : 0) | (c->relays ? HW_RELAYS : 0) | (c->tf ? HW_TF : 0) |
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

// INA219 uses 4 mV/bit and 10 uV/bit. Continuous conversion only.
static inline bool ina219_sample(uint16_t mode, uint16_t bus, int16_t shunt,
                                 int mohm, int *mv, int *ma)
{
    int limit = 4000 << ((mode >> 11) & 3);
    int voltage = (bus >> 3) * 4;
    if ((mode & 0xc007) != 7 || (bus & 7) != 2 || mohm < 1 || mohm > 100 ||
        voltage > (mode & 0x2000 ? 26000 : 16000) || shunt <= -limit || shunt >= limit)
        return false;
    *mv = voltage;
    *ma = (shunt * 10 + (shunt < 0 ? -mohm/2 : mohm/2)) / mohm;
    return true;
}

typedef struct {
    uint64_t mw_ms;
    int64_t last_ms;
    int mw, minimum_mv;
    unsigned sags;
    bool sag, sampled;
} hw_energy_t;

// Positive load only. Do not integrate backwards current, invalid samples
// or long sampling gaps, e.g. while the SD card was busy.
static inline void hw_energy_update(hw_energy_t *e, int64_t ms, bool valid,
                                    int mv, int ma, unsigned threshold)
{
    if (!valid) {
        e->last_ms = 0;
        return;
    }
    if (!e->sampled || mv < e->minimum_mv) e->minimum_mv = mv;
    e->sampled = true;
    bool sag = threshold && (unsigned)mv < threshold + (e->sag ? 100 : 0);
    if (sag && !e->sag) ++e->sags;
    e->sag = sag;
    int mw = ma > 0 ? (int)(((int64_t)mv * ma + 500) / 1000) : 0;
    int64_t dt = ms - e->last_ms;
    if (e->last_ms && dt > 0 && dt <= 1000) e->mw_ms += (mw + e->mw) * dt / 2;
    e->last_ms = ms;
    e->mw = mw;
}

static inline int hw_runtime_minutes(const hw_energy_t *e, int wh, int pct)
{
    if (!e->last_ms || wh <= 0 || pct < 0 || pct > 100 || e->mw < 100) return -1;
    return wh * pct * 600 / e->mw;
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

enum { HW_UPS_MAX_GAP_MS = 500 };

static inline bool hw_ups_delay(hw_ups_t *u, int bits, int64_t now_ms, int delay_ms)
{
    if (!u->sampled_ms || u->bits != bits || now_ms - u->sampled_ms > HW_UPS_MAX_GAP_MS) {
        u->changed_ms = now_ms;
        u->bits = bits;
    }
    u->sampled_ms = now_ms;
    return now_ms - u->changed_ms >= delay_ms;
}

static inline bool hw_stable_ups(hw_ups_t *u, int bits, int64_t now_ms)
{
    return hw_ups_delay(u, bits, now_ms, 2000);
}

static inline bool hw_fan(bool running, bool valid, int centi_c, int threshold)
{
    // Loss of the temperature sensor requests cooling.
    return !valid || centi_c >= threshold * 100 || (running && centi_c > (threshold - 3) * 100);
}

static inline int hw_pwm_pct(bool running, bool valid, int centi_c, int threshold)
{
    if (!valid) return 100;
    if (!hw_fan(running, true, centi_c, threshold)) return 0;
    int delta = centi_c - threshold * 100;
    return delta <= 0 ? 40 : delta >= 1000 ? 100 : 40 + delta * 60 / 1000;
}

// The dedicated non-critical output is normally off. Never restart a timed relay.
static inline bool hw_load_allowed(int64_t *since, int64_t now, bool healthy, bool trial)
{
    if (!healthy || trial) {
        *since = 0;
        return false;
    }
    if (!*since || now < *since) *since = now;
    return now - *since >= 10000;
}

enum { HW_INA_GAP = 1000, HW_CELL_GAP = 4000 };
typedef struct {
    int64_t start, last;
    int min_mv, max_mv;
} hw_stable_t;

typedef struct { hw_stable_t ina, cell, mains; } hw_supply_t;

// Count actual repeated observations. An error, polling gap or >100 mV
// change starts a new qualification period for this source alone.
static inline void hw_track_power(hw_stable_t *s, int64_t now, bool good, int mv, int timeout)
{
    if (!good) {
        *s = (hw_stable_t){0};
        return;
    }
    if (!s->start || now < s->last || now - s->last > timeout ||
        mv < s->max_mv - 100 || mv > s->min_mv + 100) {
        s->start = now;
        s->min_mv = s->max_mv = mv;
    }
    s->last = now;
    if (mv < s->min_mv) s->min_mv = mv;
    if (mv > s->max_mv) s->max_mv = mv;
}

static inline bool hw_steady(const hw_stable_t *s, int64_t now, int timeout)
{
    return s->start > 0 && s->last - s->start >= 5000 &&
           now >= s->last && now - s->last <= timeout;
}

static inline bool hw_ota_ok(const hw_config_t *c, const hw_supply_t *s, int64_t now)
{
    return !c->ota_guard || ((!c->ina || hw_steady(&s->ina, now, HW_INA_GAP)) &&
           (!c->gauge || hw_steady(&s->cell, now, HW_CELL_GAP)) &&
           (!c->ups || hw_steady(&s->mains, now, HW_UPS_MAX_GAP_MS)));
}

static inline bool hw_gauge_low(bool low, int pct, int threshold)
{
    return pct <= threshold || (low && pct < threshold + 5);
}

static inline int hw_rgb_event(bool online, bool traffic, bool hot, int ups, bool low)
{
    if (low || (ups >= 0 && (ups & 2))) return RGB_LOW;
    if (hot) return RGB_HOT;
    if (ups >= 0 && (ups & 1)) return RGB_UPS;
    if (!online) return RGB_OFFLINE;
    return traffic ? RGB_TRAFFIC : RGB_ONLINE;
}

// MAX17048 single-cell gauge, 78.125 uV/LSB and 1/256 percent/LSB.
static inline bool hw_charge(uint16_t version, uint16_t cell, uint16_t soc, int *mv, int *pct)
{
    if ((version & 0xfff0) != 0x0010) return false;
    int v = (cell * 5 + 32) / 64;
    if (v < 2000 || v > 4600 || soc > 110 * 256) return false;
    *mv = v;
    *pct = soc >= 25600 ? 100 : (soc + 128) >> 8;
    return true;
}

static inline bool hw_ups_fresh(int64_t valid_ms, int64_t now)
{
    return valid_ms > 0 && now >= valid_ms && now - valid_ms <= HW_UPS_MAX_GAP_MS;
}

static inline bool hw_relay_allowed(int ups, bool ups_enabled, bool gauge_enabled,
                                    bool gauge_ok, bool gauge_low, int64_t low_valid_ms, int64_t now)
{
    return (!ups_enabled || (hw_ups_fresh(low_valid_ms, now) && ups >= 0 && !(ups & 2))) &&
           (!gauge_enabled || (gauge_ok && !gauge_low));
}

enum {
    HW_MAINS_LOST = 1, HW_MAINS_BACK = 2, HW_UPS_LOW = 4, HW_OUTAGE_REMINDER = 8,
    HW_REMINDER_MS = 30 * 60 * 1000
};
typedef struct {
    hw_ups_t mains, low;
    int64_t reminder, low_valid_ms;
    int current, levels;
} hw_supervisor_t;

static inline unsigned hw_power_events(hw_supervisor_t *s, int bits, int64_t ms,
                                       bool car, bool dacha, int *stable)
{
    unsigned events = 0;
    // After an I/O stall both inputs must qualify again. Retain prior edges
    // only to avoid duplicate notifications once sampling resumes.
    if (!hw_ups_fresh(s->low.sampled_ms, ms)) s->current = 0;
    if (hw_stable_ups(&s->low, bits & 2, ms)) {
        if ((bits & 2) && !(s->levels & 2)) events |= HW_UPS_LOW;
        s->levels = (s->levels & 1) | (bits & 2);
        s->current |= 2;
        s->low_valid_ms = ms;
    } else {
        // Inhibit relays while the low-battery contact is unsettled.
        s->low_valid_ms = 0;
    }
    // A confirmed low charge overrides the longer car startup delay.
    int delay = car && (bits & 1) && !(s->levels & 2) ? 10000 : 2000;
    if (hw_ups_delay(&s->mains, bits & 1, ms, delay)) {
        if ((bits & 1) && !(s->levels & 1)) {
            events |= HW_MAINS_LOST;
            s->reminder = ms + HW_REMINDER_MS;
        }
        if (!(bits & 1) && (s->levels & 1)) events |= HW_MAINS_BACK;
        s->levels = (s->levels & 2) | (bits & 1);
        s->current |= 1;
        if (dacha && (bits & 1) && ms >= s->reminder) {
            events |= HW_OUTAGE_REMINDER;
            s->reminder = ms + HW_REMINDER_MS;
        }
    }
    *stable = s->current == 3 ? s->levels : -1;
    return events;
}

static inline bool hw_relay_expired(int64_t until, int64_t now, bool trial, bool allowed)
{
    return until > 0 && (now >= until || trial || !allowed);
}

static inline int hw_relay_left(int64_t until, int64_t now)
{
    // Keep Stop available until GPIO off succeeds, even after the deadline.
    if (!until) return 0;
    return until <= now ? 1 : (int)((until - now + 999) / 1000);
}

static inline bool hw_saving(bool enabled, bool car, int ups)
{
    return (enabled || car) && ups >= 0 && (ups & 1);
}
