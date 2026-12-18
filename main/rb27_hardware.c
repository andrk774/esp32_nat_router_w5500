// Opt-in accessories for Waveshare ESP32-S3-ETH and POE-ETH(-M).
// No GPIO, bus, SD or task is allocated when all accessories are off.
#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <inttypes.h>
#include "esp_timer.h"
#include "esp_wifi.h"
#include "led_strip_status.h"
#include "rb27_hardware_bme.h"
#include "esp_sntp.h"
#include "esp_vfs_fat.h"
#include "driver/sdspi_host.h"
#include "driver/i2c_master.h"
#include "oled_display.h"
#include "router_config.h"
#include "router_runtime.h"
#include "vpn_config.h"
#include "rb27.h"
#include "rb27_routes.h"
#include "rb27_hardware.h"
#include "rb27_hardware_core.h"
#include "rb27_hardware_json.h"
#include "rb27_hardware_log.h"
#include "rb27_hardware_tft.h"
#include "rb27_sensors.h"

#define HARDWARE_KEY "x27_hw"
#define VALID_CLOCK 1704067200LL
#define CSV_FILE "/rbcard/RB27.CSV"

static hw_config_t cfg;
static uint64_t used;
static bool invalid, conflict, started;
static atomic_bool power_ready, rgb_ready;
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t rtc, ina, gauge, bme;
typedef struct {
    bool clock_ok, seeded, meter_ok, tft_started, buttons_ok;
    int mv, ma, ups, card;
    unsigned records, removed;
    bool bme_ok, gauge_ok, gauge_low, saving, tx_limited;
    int ambient_centi, humidity_centi;
    int battery_mv, charge_pct;
    int64_t sample_ms, low_valid_ms;
    hw_energy_t energy;
} readings_t;
static readings_t values = {.ups = -1};
static portMUX_TYPE values_lock = portMUX_INITIALIZER_UNLOCKED;

static bool fan_ready, fan_on, relays_ready;
static const int relay_pins[] = {BTN_WAN, BTN_VPN};
static int64_t relay_until[2];

static const int eth_pins[] = {
    CONFIG_ETH_SPI_MISO_GPIO, CONFIG_ETH_SPI_MOSI_GPIO, CONFIG_ETH_SPI_SCLK_GPIO,
    CONFIG_ETH_SPI_CS_GPIO, CONFIG_ETH_SPI_INT_GPIO, CONFIG_ETH_SPI_RST_GPIO
};

static bool fixed_pin(int gpio)
{
    if (hw_fixed_pin(gpio)) return true;
    for (unsigned i = 0; i < sizeof(eth_pins)/sizeof(*eth_pins); i++)
        if (eth_pins[i] == gpio) return true;
    return false;
}

bool rb27_hardware_pin_reserved(int gpio)
{
    return fixed_pin(gpio) || hw_has_pin(used | rb29_sensor_pins(), gpio);
}

bool rb27_oled_pins_busy(int sda, int scl)
{
    return fixed_pin(sda) || fixed_pin(scl) ||
           hw_oled_conflict(hw_pins(&cfg) | rb29_sensor_pins(), sda, scl);
}

bool rb27_modem_power_available(void) { return atomic_load(&power_ready); }

esp_err_t rb27_modem_power(bool on)
{
    // Only the USB modem restart sequence may request a cycle. A return to
    // normal power must remain possible even if a trial started meanwhile.
    if (!rb27_modem_power_available() || (!on && rb_trial_pending()))
        return ESP_ERR_INVALID_STATE;
    return gpio_set_level(MODEM_EN, on ? 1 : 0);
}

static bool system_busy(uint64_t pins)
{
    int taken[] = {led_gpio, led_strip_gpio, antenna_gpio, antenna_en_gpio};
    for (unsigned i = 0; i < sizeof(taken)/sizeof(*taken); i++)
        if (hw_has_pin(pins, taken[i])) return true;
    for (unsigned i = 0; i < sizeof(eth_pins)/sizeof(*eth_pins); i++)
        if (hw_has_pin(pins, eth_pins[i])) return true;
    bool enabled;
    int sda, scl;
    oled_display_get_config(&enabled, &sda, &scl);
    return enabled && hw_oled_conflict(pins, sda, scl);
}

bool rb29_accessory_busy(uint64_t mask)
{
    return (mask & hw_pins(&cfg)) || system_busy(mask);
}

static bool pins_busy(const hw_config_t *c)
{
    uint64_t pins = hw_pins(c);
    return system_busy(pins) || (pins & rb29_sensor_pins()) ||
           (c->tf && CONFIG_ETH_SPI_HOST == SPI3_HOST);
}

static void pin_status(cJSON *out)
{
    cJSON *map = cJSON_AddObjectToObject(out, "pinUse");
    if (!map) return;
    cJSON_AddItemToObject(map, "eth", cJSON_CreateIntArray(eth_pins, 6));
    cJSON_AddNumberToObject(map, "led", led_gpio);
    cJSON_AddNumberToObject(map, "pixel", led_strip_gpio);
    cJSON_AddNumberToObject(map, "ant", antenna_gpio);
    cJSON_AddNumberToObject(map, "antEn", antenna_en_gpio);
    bool enabled;
    int sda, scl;
    oled_display_get_config(&enabled, &sda, &scl);
    if (enabled) {
        cJSON_AddNumberToObject(map, "sda", sda);
        cJSON_AddNumberToObject(map, "scl", scl);
    }
    uint64_t pins = rb29_sensor_pins();
    cJSON_AddBoolToObject(map, "gps", (pins & SENSOR_GPS) != 0);
    cJSON_AddBoolToObject(map, "contact", (pins & SENSOR_CASE) != 0);
    cJSON_AddBoolToObject(map, "rtu", (pins & SENSOR_RTU) != 0);
    cJSON_AddBoolToObject(map, "spi3", CONFIG_ETH_SPI_HOST == SPI3_HOST);
}

static void add_device(i2c_master_dev_handle_t *dev, int addr)
{
    const i2c_device_config_t c = {.dev_addr_length = I2C_ADDR_BIT_LEN_7,
                                    .device_address = addr, .scl_speed_hz = 100000};
    if (i2c_master_bus_add_device(bus, &c, dev) != ESP_OK) *dev = NULL;
}

static bool read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *bytes, size_t n)
{
    return dev && i2c_master_transmit_receive(dev, &reg, 1, bytes, n, 100) == ESP_OK;
}

static bool write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value)
{
    uint8_t data[] = {reg, value};
    return dev && i2c_master_transmit(dev, data, sizeof(data), 100) == ESP_OK;
}

static bool bme_sample(readings_t *v)
{
    uint8_t id, status, t[6], h1, h[7], raw[5];
    if (!read_regs(bme, 0xd0, &id, 1) || id != 0x60 ||
        !read_regs(bme, 0xf3, &status, 1) || (status & 9) ||
        !read_regs(bme, 0x88, t, sizeof(t)) || !read_regs(bme, 0xa1, &h1, 1) ||
        !read_regs(bme, 0xe1, h, sizeof(h)) ||
        !write_reg(bme, 0xf2, 1) || !write_reg(bme, 0xf4, 0x21)) return false;
    // Forced measurement at 1x temperature and humidity, no pressure.
    vTaskDelay(pdMS_TO_TICKS(20) + 1);
    float c, rh;
    if (!read_regs(bme, 0xf3, &status, 1) || (status & 9) ||
        !read_regs(bme, 0xfa, raw, sizeof(raw)) ||
        !bme_compensate(t, h1, h, raw, &c, &rh)) return false;
    v->ambient_centi = (int)(c * 100);
    v->humidity_centi = (int)(rh * 100);
    return true;
}

static bool gauge_sample(readings_t *v)
{
    uint8_t ver[2], cell[2], soc[2], config[2];
    if (!read_regs(gauge, 8, ver, 2) || !read_regs(gauge, 0x0c, config, 2) ||
        (config[1] & 0x80) || !read_regs(gauge, 2, cell, 2) || !read_regs(gauge, 4, soc, 2) ||
        !hw_charge(ver[0] << 8 | ver[1], cell[0] << 8 | cell[1], soc[0] << 8 | soc[1],
                   &v->battery_mv, &v->charge_pct)) return false;
    bool low = hw_gauge_low(v->gauge_low, v->charge_pct, cfg.low_pct);
    if (low && !v->gauge_low) rb_notice("Низкий заряд аккумулятора");
    if (!low && v->gauge_low) rb_notice("Заряд аккумулятора восстановлен");
    v->gauge_low = low;
    return true;
}

static bool set_rtc(time_t now, uint8_t status)
{
    struct tm tm;
    if (!gmtime_r(&now, &tm) || tm.tm_year < 124 || tm.tm_year >= 200) return false;
    uint8_t time_regs[] = {0, rtc_bcd(tm.tm_sec), rtc_bcd(tm.tm_min), rtc_bcd(tm.tm_hour),
                          tm.tm_wday + 1, rtc_bcd(tm.tm_mday), rtc_bcd(tm.tm_mon + 1),
                          rtc_bcd(tm.tm_year - 100)};
    uint8_t clear_stop[] = {0x0f, (uint8_t)(status & 0x7f)};
    return i2c_master_transmit(rtc, time_regs, sizeof(time_regs), 100) == ESP_OK &&
           i2c_master_transmit(rtc, clear_stop, sizeof(clear_stop), 100) == ESP_OK;
}

static void clock_sample(readings_t *v)
{
    static bool sync_due, first = true;
    uint8_t regs[7], status;
    if (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) sync_due = true;
    v->clock_ok = false;
    if (!read_regs(rtc, 0, regs, sizeof(regs)) || !read_regs(rtc, 0x0f, &status, 1)) return;
    int64_t epoch = rtc_epoch(regs, status);
    time_t now = time(NULL);
    if (sync_due && now >= VALID_CLOCK) {
        v->clock_ok = set_rtc(now, status);
        sync_due = !v->clock_ok;
    } else {
        v->clock_ok = epoch != 0;
        if (first && epoch && now < VALID_CLOCK) {
            struct timeval tv = {.tv_sec = epoch};
            v->seeded = settimeofday(&tv, NULL) == 0;
        }
    }
    first = false;
}

static bool read_ina(uint8_t reg, uint16_t *n)
{
    uint8_t buf[2];
    if (!read_regs(ina, reg, buf, 2)) return false;
    *n = (buf[0] << 8) | buf[1];
    return true;
}

static bool meter_sample(readings_t *v)
{
    uint16_t maker, die, shunt, voltage, mode;
    if (cfg.ina219)
        return read_ina(0, &mode) && read_ina(1, &shunt) && read_ina(2, &voltage) &&
               ina219_sample(mode, voltage, (int16_t)shunt, cfg.shunt_mohm, &v->mv, &v->ma);
    return read_ina(0xfe, &maker) && maker == 0x5449 &&
           read_ina(0xff, &die) && (die >> 4) == 0x226 &&
           read_ina(0, &mode) && (mode & 7) == 7 &&
           read_ina(1, &shunt) && read_ina(2, &voltage) &&
           ina_sample(voltage, (int16_t)shunt, cfg.shunt_mohm, &v->mv, &v->ma);
}

static bool mount_card(void)
{
    spi_bus_config_t io = {.mosi_io_num = TF_MOSI, .miso_io_num = TF_MISO, .sclk_io_num = TF_CLK,
                           .quadwp_io_num = -1, .quadhd_io_num = -1};
    if (spi_bus_initialize(SPI3_HOST, &io, SPI_DMA_CH_AUTO) != ESP_OK) return false;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;
    host.max_freq_khz = 10000;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI3_HOST;
    slot.gpio_cs = TF_CS;
    esp_vfs_fat_sdmmc_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 1};
    sdmmc_card_t *card = NULL;
    if (esp_vfs_fat_sdspi_mount("/rbcard", &host, &slot, &mount, &card) == ESP_OK) return true;
    spi_bus_free(SPI3_HOST);
    return false;
}

static int append_csv(readings_t *v)
{
    char line[192], metrics[32] = ",";
    time_t now = time(NULL);
    if (v->meter_ok) snprintf(metrics, sizeof(metrics), "%d,%d", v->mv, v->ma);
    int n = snprintf(line, sizeof(line),
                     "%" PRId64 ",%" PRId64 ",%s,%d,%" PRIu64 ",%" PRIu64 ",%d,%s\n",
                     now >= VALID_CLOCK ? (int64_t)now : 0, esp_timer_get_time()/1000000,
                     router_active_label(), vpn_is_connected(), get_sta_bytes_received(),
                     get_sta_bytes_sent(), v->ups, metrics);
    if (n <= 0 || (size_t)n >= sizeof(line)) return -1;
    char path[64] = CSV_FILE, header[HW_HEADER_SIZE] = HW_COLUMNS;
    if (cfg.retention) {
        static int swept;
        if (now < VALID_CLOCK || now >= 4102444800LL || rb_trial_pending()) return 2;
        char bme_fields[24] = ",", battery_fields[24] = ",";
        if (v->bme_ok) snprintf(bme_fields, sizeof(bme_fields), "%d,%d", v->ambient_centi, v->humidity_centi);
        if (v->gauge_ok) snprintf(battery_fields, sizeof(battery_fields), "%d,%d", v->battery_mv, v->charge_pct);
        size_t left = sizeof(line) - (n - 1);
        int extra = snprintf(line + n - 1, left, ",%s,%s,%d\n", bme_fields, battery_fields, v->saving);
        if (extra <= 0 || (size_t)extra >= left) return -1;
        n += extra - 1;
        int today = now / 86400;
        if (swept != today) {
            if (!hw_log_sweep("/rbcard", today, cfg.retention, &v->removed)) return -1;
            swept = today;
        }
        hw_day_path(path, "/rbcard", today % HW_LOG_DAYS);
        hw_day_header(header, today);
    }
    FILE *fp = fopen(path, "a+");
    if (!fp) return -1;
    int result = hw_write_row(fp, line, n, header);
    return fclose(fp) ? -1 : result;
}

static void tft_draw(const readings_t *v)
{
    char line[48] = "Waiting for time";
    time_t now = time(NULL);
    struct tm tm;
    tft_row(0, " RouterBox S3", TFT_BLUE);
    if (now >= VALID_CLOCK && localtime_r(&now, &tm))
        strftime(line, sizeof(line), "%Y-%m-%d  %H:%M", &tm);
    tft_row(1, line, TFT_WHITE);
    tft_row(2, router_active_label(), TFT_BLUE);
    bool online = rb_internet_ready(), vpn = vpn_is_connected();
    tft_row(3, online ? "Internet OK" : "Internet pending", online ? TFT_GREEN : TFT_AMBER);
    tft_row(4, vpn ? "VPN up" : "VPN down", vpn ? TFT_GREEN : TFT_WHITE);
    snprintf(line, sizeof(line), "RX %" PRIu64 " MiB", get_sta_bytes_received() >> 20);
    tft_row(5, line, TFT_WHITE);
    snprintf(line, sizeof(line), "TX %" PRIu64 " MiB", get_sta_bytes_sent() >> 20);
    tft_row(6, line, TFT_WHITE);
    if (v->meter_ok) snprintf(line, sizeof(line), "%d mV %d mA", v->mv, v->ma);
    tft_row(7, v->meter_ok ? line : "USB --", TFT_BLUE);
    tft_row(8, v->ups < 0 ? "UPS --" : v->ups & 2 ? "UPS battery low" :
            v->ups ? "UPS on battery" : "UPS mains", v->ups > 0 ? TFT_AMBER : TFT_WHITE);
    tft_row(9, v->card == 2 ? "SD waiting" : v->card > 0 ? "SD logging" : v->card < 0 ? "SD stopped" : "SD --",
            v->card < 0 ? TFT_AMBER : TFT_WHITE);
}

// Runs separately from the SD/I2C task so an I/O stall cannot extend a
// relay pulse or keep cooling inhibited. No filesystem or network calls.
static bool relay_allowed(int64_t now)
{
    return values.sample_ms && now - values.sample_ms < 10000 &&
           hw_relay_allowed(values.ups, cfg.ups, cfg.gauge, values.gauge_ok, values.gauge_low,
                            values.low_valid_ms, now);
}

static void supervise_outputs(void *arg)
{
    int64_t now = esp_timer_get_time() / 1000;
    bool trial = rb_trial_pending();
    portENTER_CRITICAL(&values_lock);
    if (fan_ready) {
        bool valid = values.bme_ok && now - values.sample_ms < 10000;
        bool on = hw_fan(fan_on, valid, values.ambient_centi, cfg.fan_c);
        if (on != fan_on && gpio_set_level(FAN_EN, on) == ESP_OK) fan_on = on;
    }
    if (relays_ready) {
        for (int i = 0; i < 2; i++) {
            if (hw_relay_expired(relay_until[i], now, trial, relay_allowed(now))) {
                if (gpio_set_level(relay_pins[i], 0) == ESP_OK) relay_until[i] = 0;
            }
        }
    }
    portEXIT_CRITICAL(&values_lock);
}

static void init_outputs(void)
{
    if (!cfg.relays && !cfg.fan) return;
    gpio_config_t io = {.pin_bit_mask = HW_FAN, .mode = GPIO_MODE_OUTPUT_OD};
    bool fan = cfg.fan && gpio_set_level(FAN_EN, 1) == ESP_OK && gpio_config(&io) == ESP_OK;
    io.pin_bit_mask = HW_RELAYS;
    io.mode = GPIO_MODE_OUTPUT;
    bool relays = cfg.relays && gpio_set_level(relay_pins[0], 0) == ESP_OK &&
                  gpio_set_level(relay_pins[1], 0) == ESP_OK && gpio_config(&io) == ESP_OK;
    if (!relays && !fan) return;
    esp_timer_handle_t timer;
    const esp_timer_create_args_t args = {.name = "outputs", .callback = supervise_outputs};
    if (esp_timer_create(&args, &timer) != ESP_OK) return;
    if (esp_timer_start_periodic(timer, 100000) != ESP_OK) {
        esp_timer_delete(timer);
        return;
    }
    portENTER_CRITICAL(&values_lock);
    fan_ready = fan_on = fan;
    relays_ready = relays;
    portEXIT_CRITICAL(&values_lock);
}

static esp_err_t relay_command(const cJSON *in)
{
    int i, seconds;
    if (!hw_parse_relay(in, &i, &seconds)) return ESP_ERR_INVALID_ARG;
    int64_t now = esp_timer_get_time() / 1000;
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (seconds && rb_trial_pending()) return result;
    portENTER_CRITICAL(&values_lock);
    if (relays_ready && (!seconds || (relay_allowed(now) && !relay_until[i]))) {
        result = gpio_set_level(relay_pins[i], seconds > 0);
        if (result == ESP_OK) relay_until[i] = seconds ? now + seconds * 1000 : 0;
    }
    portEXIT_CRITICAL(&values_lock);
    return result;
}

// Keep WAN and AP alive. Never increase a lower user limit, or overwrite a
// power setting changed independently while the cap was in effect.
static void saver_update(readings_t *v)
{
    static int8_t prior;
    v->saving = hw_saving(cfg.saver, rb27_car(), v->ups);
    if (!v->saving && !v->tx_limited) return;
    int8_t power;
    if (esp_wifi_get_max_tx_power(&power) != ESP_OK) return;
    if (v->tx_limited && power != 28) v->tx_limited = false;
    if (v->saving && power > 28 && esp_wifi_set_max_tx_power(28) == ESP_OK) {
        prior = power;
        v->tx_limited = true;
    } else if (!v->saving && v->tx_limited && esp_wifi_set_max_tx_power(prior) == ESP_OK) {
        v->tx_limited = false;
    }
}

bool rb27_event_rgb(bool traffic, uint8_t color[3])
{
    if (!atomic_load(&rgb_ready)) return false;
    portENTER_CRITICAL(&values_lock);
    readings_t v = values;
    portEXIT_CRITICAL(&values_lock);
    if (!cfg.rgb && !v.saving) return false;
    int event = hw_rgb_event(rb_internet_ready(), traffic, v.bme_ok && v.ambient_centi >= cfg.fan_c * 100,
                             v.ups, v.gauge_ok && v.gauge_low);
    for (int i = 0; i < 3; i++)
        color[i] = v.saving ? 0 : cfg.colors[event][i] / 4;
    return true;
}

static void poll_inputs(readings_t *v, bool ups_ready, int64_t ms)
{
    static hw_button_t wan, vpn, modem;
    static hw_supervisor_t supervisor;
    if (ups_ready) {
        int bits = (!gpio_get_level(UPS_BAT)) | ((!gpio_get_level(UPS_LOW)) << 1);
        unsigned events = hw_power_events(&supervisor, bits, ms, rb27_car(), rb27_dacha(), &v->ups);
        v->low_valid_ms = supervisor.low_valid_ms;
        if (events & HW_MAINS_LOST) rb_notice("Основное питание отключено. ИБП работает от батареи");
        if (events & HW_MAINS_BACK) rb_notice("Сетевое питание ИБП восстановлено");
        if (events & HW_UPS_LOW) rb_notice("Низкий заряд батареи ИБП");
        if (events & HW_OUTAGE_REMINDER) rb_notice("Дача · Основное питание всё ещё отключено");
    }
    if (!v->buttons_ok) return;
    bool a = hw_press(&wan, !gpio_get_level(BTN_WAN), ms);
    bool b = hw_press(&vpn, !gpio_get_level(BTN_VPN), ms);
    bool c = hw_press(&modem, !gpio_get_level(BTN_MODEM), ms);
    if ((!a && !b && !c) || rb_trial_pending()) return;
    if (a) rb27_toggle_wan();
    else if (b) rb27_toggle_vpn();
    else router_request(true);
}

static bool input_pins(uint64_t mask)
{
    const gpio_config_t io = {.pin_bit_mask = mask, .mode = GPIO_MODE_INPUT,
                              .pull_up_en = GPIO_PULLUP_ENABLE};
    return gpio_config(&io) == ESP_OK;
}

static void publish_readings(const readings_t *v)
{
    portENTER_CRITICAL(&values_lock);
    values = *v;
    portEXIT_CRITICAL(&values_lock);
}

static void hardware_task(void *arg)
{
    readings_t v = {.ups = -1};
    bool ups_ready = cfg.ups && input_pins(HW_UPS);
    v.buttons_ok = cfg.buttons && input_pins(HW_BUTTONS);
    if (bus && cfg.rtc) add_device(&rtc, 0x68);
    if (bus && cfg.ina) add_device(&ina, 0x40);
    if (bus && cfg.bme) add_device(&bme, 0x76);
    if (bus && cfg.gauge) add_device(&gauge, 0x36);
    if (rtc) clock_sample(&v);
    if (cfg.tf) v.card = mount_card() ? 1 : -1;
    v.tft_started = cfg.tft && tft_init();
    int64_t clock_at = 60000, sample_at = 0, meter_at = 0, log_at = cfg.ups ? 5000 : 0;
    for (;;) {
        int64_t ms = esp_timer_get_time() / 1000;
        poll_inputs(&v, ups_ready, ms);
        if (ups_ready) publish_readings(&v);
        if (rtc && ms >= clock_at) {
            clock_at = ms + 60000;
            clock_sample(&v);
        }
        if (ina && ms >= meter_at) {
            meter_at = ms + 250;
            v.meter_ok = meter_sample(&v);
            bool was_low = v.energy.sag;
            hw_energy_update(&v.energy, ms, v.meter_ok, v.mv, v.ma, cfg.sag_mv);
            if (was_low != v.energy.sag)
                rb_notice(v.energy.sag ? "Просадка напряжения питания" : "Напряжение восстановлено");
        }
        if (ms >= sample_at) {
            sample_at = ms + 2000;
            if (bme) v.bme_ok = bme_sample(&v);
            if (gauge) v.gauge_ok = gauge_sample(&v);
            saver_update(&v);
            v.sample_ms = ms;
            // Let the independent outputs timer see alarm states before SD/display I/O.
            publish_readings(&v);
            if (v.card > 0 && ms >= log_at) {
                v.card = append_csv(&v);
                log_at = ms + (v.card == 2 ? 5000 : v.saving ? 300000 : 60000);
                if (v.card == 1) ++v.records;
            }
            static int64_t tft_at;
            if (v.tft_started && ms >= tft_at) {
                tft_draw(&v);
                tft_at = ms + (v.saving ? 30000 : 2000);
            }
        }
        publish_readings(&v);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void rb27_hardware_init(void)
{
    cfg = hw_defaults();
    hw_config_t saved = cfg;
    unsigned version = rb27_load_record(HARDWARE_KEY,&saved,sizeof(saved)) ? 3 :
                       rb27_load_record(HARDWARE_KEY,&saved,HW_V2_SIZE) ? 2 :
                       rb27_load_record(HARDWARE_KEY,&saved,HW_V1_SIZE) ? 1 : 0;
    invalid = version ? saved.version != version || !hw_valid(&saved) : !rb28_record_absent(HARDWARE_KEY);
    if (version && !invalid) {
        cfg = saved;
        cfg.version = 3;
    }
    bool enabled;
    int sda, scl;
    oled_display_get_config(&enabled, &sda, &scl);
    if (enabled && sda >= 0 && sda < 64 && scl >= 0 && scl < 64)
        used = HW_PIN(sda) | HW_PIN(scl);
    uint64_t pins = hw_pins(&cfg);
    used |= pins;
    rb27_sensors_init();
    conflict = pins_busy(&cfg);
    if (conflict) return;
    atomic_store(&rgb_ready, led_strip_is_active());
    if (!pins) return;
    init_outputs();
    if (cfg.power) {
        const gpio_config_t en = {.pin_bit_mask = HW_POWER, .mode = GPIO_MODE_OUTPUT_OD};
        // Preload the high-impedance level before enabling the output.
        if (gpio_set_level(MODEM_EN, 1) == ESP_OK && gpio_config(&en) == ESP_OK)
            atomic_store(&power_ready, true);
    }
    if (pins & HW_I2C) oled_shared_i2c_bus(&bus);
    if (pins & ~HW_POWER)
        started = xTaskCreate(hardware_task, "accessories", 6144, NULL, 1, NULL) == pdPASS;
}

void rb27_hardware_status(cJSON *out)
{
    int64_t now = esp_timer_get_time() / 1000;
    portENTER_CRITICAL(&values_lock);
    readings_t v = values;
    bool ready = relays_ready && relay_allowed(now);
    bool fan = fan_on;
    int left1 = hw_relay_left(relay_until[0], now);
    int left2 = hw_relay_left(relay_until[1], now);
    portEXIT_CRITICAL(&values_lock);
    if (now - v.sample_ms >= 10000) {
        v.bme_ok = v.gauge_ok = v.meter_ok = false;
    }
    if (!hw_ups_fresh(v.low_valid_ms, now)) v.ups = -1;
    pin_status(out);
    cJSON_AddBoolToObject(out, "bme", cfg.bme);
    cJSON_AddBoolToObject(out, "gauge", cfg.gauge);
    cJSON_AddBoolToObject(out, "fan", cfg.fan);
    cJSON_AddBoolToObject(out, "relays", cfg.relays);
    cJSON_AddBoolToObject(out, "saver", cfg.saver);
    cJSON_AddBoolToObject(out, "rgb", cfg.rgb);
    cJSON_AddNumberToObject(out, "fanC", cfg.fan_c);
    cJSON_AddNumberToObject(out, "lowPct", cfg.low_pct);
    cJSON_AddNumberToObject(out, "retention", cfg.retention);
    cJSON_AddNumberToObject(out, "removed", v.removed);
    cJSON_AddBoolToObject(out, "saving", v.saving);
    cJSON_AddBoolToObject(out, "txLimited", v.tx_limited);
    cJSON_AddBoolToObject(out, "car", rb27_car());
    cJSON_AddBoolToObject(out, "dacha", rb27_dacha());
    if (v.ups >= 0) cJSON_AddBoolToObject(out, "mains", !(v.ups & 1));
    if (v.bme_ok) {
        cJSON_AddNumberToObject(out, "ambientC", v.ambient_centi / 100.0);
        cJSON_AddNumberToObject(out, "humidityPct", v.humidity_centi / 100.0);
    }
    if (v.gauge_ok) {
        cJSON_AddNumberToObject(out, "batteryMv", v.battery_mv);
        cJSON_AddNumberToObject(out, "chargePct", v.charge_pct);
        cJSON_AddBoolToObject(out, "chargeLow", v.gauge_low);
    }
    if (fan_ready) cJSON_AddBoolToObject(out, "fanOn", fan);
    if (relays_ready) {
        cJSON_AddBoolToObject(out, "relayOn", left1 > 0 || left2 > 0);
        cJSON_AddNumberToObject(out, "left1", left1);
        cJSON_AddNumberToObject(out, "left2", left2);
    }
    cJSON_AddBoolToObject(out, "relayReady", ready);
    cJSON_AddBoolToObject(out, "rgbReady", atomic_load(&rgb_ready));
    cJSON *colors = cJSON_AddArrayToObject(out, "colors");
    if (colors) for (int i = 0; i < RGB_COUNT; i++) {
        const uint8_t *rgb = cfg.colors[i];
        cJSON_AddItemToArray(colors, cJSON_CreateNumber(rgb[0] << 16 | rgb[1] << 8 | rgb[2]));
    }
    cJSON_AddBoolToObject(out, "rtc", cfg.rtc);
    cJSON_AddBoolToObject(out, "ina", cfg.ina);
    cJSON_AddBoolToObject(out, "ina219", cfg.ina219);
    cJSON_AddNumberToObject(out, "sagMv", cfg.sag_mv);
    cJSON_AddNumberToObject(out, "capacityWh", cfg.capacity_wh);
    cJSON_AddBoolToObject(out, "ups", cfg.ups);
    cJSON_AddBoolToObject(out, "tf", cfg.tf);
    cJSON_AddBoolToObject(out, "tft", cfg.tft);
    cJSON_AddBoolToObject(out, "buttons", cfg.buttons);
    cJSON_AddBoolToObject(out, "power", cfg.power);
    cJSON_AddNumberToObject(out, "shunt", cfg.shunt_mohm);
    cJSON_AddBoolToObject(out, "conflict", conflict);
    cJSON_AddBoolToObject(out, "failed", invalid || (!started && (hw_pins(&cfg) & ~HW_POWER)));
    cJSON_AddBoolToObject(out, "clockOk", v.clock_ok);
    cJSON_AddBoolToObject(out, "seeded", v.seeded);
    cJSON_AddBoolToObject(out, "powerReady", rb27_modem_power_available());
    cJSON_AddBoolToObject(out, "buttonsOk", v.buttons_ok);
    cJSON_AddBoolToObject(out, "tftStarted", v.tft_started);
    cJSON_AddNumberToObject(out, "battery", v.ups);
    cJSON_AddNumberToObject(out, "card", v.card);
    cJSON_AddNumberToObject(out, "records", v.records);
    if (v.energy.sampled) {
        cJSON_AddNumberToObject(out, "wh", v.energy.mw_ms / 3600000000.0);
        cJSON_AddNumberToObject(out, "sagCount", v.energy.sags);
        cJSON_AddNumberToObject(out, "minMv", v.energy.minimum_mv);
    }
    if (v.meter_ok && sensor_fresh(v.energy.last_ms,now,2000)) {
        cJSON_AddNumberToObject(out, "mv", v.mv);
        cJSON_AddNumberToObject(out, "ma", v.ma);
        cJSON_AddNumberToObject(out, "powerW", v.energy.mw / 1000.0);
        if (cfg.sag_mv) cJSON_AddBoolToObject(out, "sag", v.energy.sag);
        int runtime = hw_runtime_minutes(&v.energy, cfg.capacity_wh, v.charge_pct);
        if (runtime >= 0 && v.gauge_ok && (!cfg.ups || (v.ups >= 0 && (v.ups & 1))))
            cJSON_AddNumberToObject(out, "runtimeMin", runtime);
    }
}

esp_err_t rb27_hardware_action(const char *op, const cJSON *in, cJSON *out)
{
    if (!strcmp(op, "relay")) return relay_command(in);
    if (strcmp(op, "save")) return ESP_ERR_INVALID_ARG;
    hw_config_t next;
    if (!hw_parse_settings(in, &next)) return ESP_ERR_INVALID_ARG;
    // Older clients cannot edit the meter type and alarm settings.
    if (!cJSON_GetObjectItemCaseSensitive(in, "ina219")) {
        next.ina219 = cfg.ina219;
        next.sag_mv = cfg.sag_mv;
        next.capacity_wh = cfg.capacity_wh;
    }
    if (pins_busy(&next)) {
        cJSON_AddStringToObject(out, "error", "GPIO/SPI conflict");
        return ESP_ERR_INVALID_STATE;
    }
    return rb27_save_record(HARDWARE_KEY, &next, sizeof(next));
}
#endif
