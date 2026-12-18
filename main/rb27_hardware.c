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
#include "rb27_hardware_log.h"
#include "rb27_hardware_tft.h"

#define HARDWARE_KEY "x27_hw"
#define VALID_CLOCK 1704067200LL
#define CSV_FILE "/rbcard/RB27.CSV"

static hw_config_t cfg;
static uint64_t used;
static bool invalid, conflict, started;
static atomic_bool power_ready;
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t rtc, ina;
typedef struct {
    bool clock_ok, seeded, meter_ok, tft_started, buttons_ok;
    int mv, ma, ups, card;
    unsigned records;
} readings_t;
static readings_t values = {.ups = -1};
static portMUX_TYPE values_lock = portMUX_INITIALIZER_UNLOCKED;

bool rb27_hardware_pin_reserved(int gpio)
{
    return hw_has_pin(used, gpio);
}

bool rb27_oled_pins_busy(int sda, int scl)
{
    return hw_oled_conflict(hw_pins(&cfg), sda, scl);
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

static bool pins_busy(const hw_config_t *c)
{
    uint64_t pins = hw_pins(c);
    int taken[] = {led_gpio, led_strip_gpio, antenna_gpio, antenna_en_gpio,
                   CONFIG_ETH_SPI_MISO_GPIO, CONFIG_ETH_SPI_MOSI_GPIO, CONFIG_ETH_SPI_SCLK_GPIO,
                   CONFIG_ETH_SPI_CS_GPIO, CONFIG_ETH_SPI_INT_GPIO, CONFIG_ETH_SPI_RST_GPIO};
    for (unsigned i = 0; i < sizeof(taken)/sizeof(*taken); i++)
        if (hw_has_pin(pins, taken[i])) return true;
    bool enabled;
    int sda, scl;
    oled_display_get_config(&enabled, &sda, &scl);
    return (enabled && hw_oled_conflict(pins, sda, scl)) ||
           (c->tf && CONFIG_ETH_SPI_HOST == SPI3_HOST);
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

static int append_csv(const readings_t *v)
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
    // No formatting, truncation, rotation or arbitrary filename. Refuse a
    // pre-existing file without our exact header or an incomplete last row.
    FILE *fp = fopen(CSV_FILE, "a+");
    if (!fp) return -1;
    int result = hardware_log_write(fp, line, n);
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
    tft_row(9, v->card > 0 ? "SD logging" : v->card < 0 ? "SD stopped" : "SD --",
            v->card < 0 ? TFT_AMBER : TFT_WHITE);
}

static void poll_inputs(readings_t *v, bool ups_ready, int64_t ms)
{
    static hw_button_t wan, vpn, modem;
    static hw_ups_t ups;
    if (ups_ready) {
        int bits = (!gpio_get_level(UPS_BAT)) | ((!gpio_get_level(UPS_LOW)) << 1);
        if (hw_stable_ups(&ups, bits, ms) && bits != v->ups) {
            int old = v->ups;
            v->ups = bits;
            if ((bits & 1) && (old < 0 || !(old & 1))) rb_notice("ИБП работает от батареи");
            if (!(bits & 1) && old >= 0 && (old & 1)) rb_notice("Сетевое питание ИБП восстановлено");
            if ((bits & 2) && (old < 0 || !(old & 2))) rb_notice("Низкий заряд батареи ИБП");
        }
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

static void hardware_task(void *arg)
{
    readings_t v = {.ups = -1};
    bool ups_ready = cfg.ups && input_pins(HW_UPS);
    v.buttons_ok = cfg.buttons && input_pins(HW_BUTTONS);
    if (bus && cfg.rtc) add_device(&rtc, 0x68);
    if (bus && cfg.ina) add_device(&ina, 0x40);
    if (rtc) clock_sample(&v);
    if (cfg.tf) v.card = mount_card() ? 1 : -1;
    v.tft_started = cfg.tft && tft_init();
    int64_t clock_at = 60000, sample_at = 0, log_at = cfg.ups ? 5000 : 0;
    for (;;) {
        int64_t ms = esp_timer_get_time() / 1000;
        poll_inputs(&v, ups_ready, ms);
        if (rtc && ms >= clock_at) {
            clock_at = ms + 60000;
            clock_sample(&v);
        }
        if (ms >= sample_at) {
            sample_at = ms + 2000;
            if (ina) v.meter_ok = meter_sample(&v);
            if (v.card > 0 && ms >= log_at) {
                log_at = ms + 60000;
                v.card = append_csv(&v);
                if (v.card > 0) ++v.records;
            }
            if (v.tft_started) tft_draw(&v);
        }
        portENTER_CRITICAL(&values_lock);
        values = v;
        portEXIT_CRITICAL(&values_lock);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void rb27_hardware_init(void)
{
    hw_config_t saved;
    cfg = (hw_config_t){.version = 1, .shunt_mohm = 10};
    if (rb27_load_record(HARDWARE_KEY, &saved, sizeof(saved))) {
        invalid = !hw_valid(&saved);
        if (!invalid) cfg = saved;
    }
    bool enabled;
    int sda, scl;
    oled_display_get_config(&enabled, &sda, &scl);
    if (enabled && sda >= 0 && sda < 64 && scl >= 0 && scl < 64)
        used = HW_PIN(sda) | HW_PIN(scl);
    uint64_t pins = hw_pins(&cfg);
    if (!pins) return;
    used |= pins;
    conflict = pins_busy(&cfg);
    if (conflict) return;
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
    portENTER_CRITICAL(&values_lock);
    readings_t v = values;
    portEXIT_CRITICAL(&values_lock);
    cJSON_AddBoolToObject(out, "rtc", cfg.rtc);
    cJSON_AddBoolToObject(out, "ina", cfg.ina);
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
    if (v.meter_ok) {
        cJSON_AddNumberToObject(out, "mv", v.mv);
        cJSON_AddNumberToObject(out, "ma", v.ma);
    }
}

esp_err_t rb27_hardware_action(const char *op, const cJSON *in, cJSON *out)
{
    if (strcmp(op, "save")) return ESP_ERR_INVALID_ARG;
    hw_config_t next = {.version = 1};
    const struct { const char *name; uint8_t *dest; } fields[] = {
        {"rtc", &next.rtc}, {"ina", &next.ina}, {"ups", &next.ups}, {"tf", &next.tf},
        {"tft", &next.tft}, {"buttons", &next.buttons}, {"power", &next.power}
    };
    for (unsigned i = 0; i < sizeof(fields)/sizeof(*fields); ++i) {
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(in, fields[i].name);
        if (!cJSON_IsBool(j)) return ESP_ERR_INVALID_ARG;
        *fields[i].dest = cJSON_IsTrue(j);
    }
    const cJSON *shunt = cJSON_GetObjectItemCaseSensitive(in, "shunt");
    if (!cJSON_IsNumber(shunt) || shunt->valuedouble != shunt->valueint ||
        shunt->valueint < 1 || shunt->valueint > 100) return ESP_ERR_INVALID_ARG;
    next.shunt_mohm = shunt->valueint;
    if (pins_busy(&next)) {
        cJSON_AddStringToObject(out, "error", "GPIO/SPI conflict");
        return ESP_ERR_INVALID_STATE;
    }
    return rb27_save_record(HARDWARE_KEY, &next, sizeof(next));
}
#endif
