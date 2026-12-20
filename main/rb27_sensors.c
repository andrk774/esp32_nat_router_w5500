#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdio.h>
#include <stdatomic.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if CONFIG_BT_NIMBLE_ENABLED
#include "esp_psram.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#endif
#include "rb27.h"
#include "rb27_sensors_core.h"

#define SENSOR_KEY "x27_sensors"

static sensor_cfg_t cfg;
static bool invalid, conflict, esp_ready, gps_ready, contact_ready, rtu_ready, leak_ready;
static bool ds_ready, pms_ready;
static atomic_bool ble_ready;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

typedef struct {
    int64_t stamp;
    sensor_env_t value;
} radio_t;

static int64_t millis(void);
// Limit interrupt masking to the timing-sensitive part of a single slot.
// Reset and recovery delays run with interrupts enabled.
static portMUX_TYPE ow_lock = portMUX_INITIALIZER_UNLOCKED;

static bool ow_reset(void)
{
    if (!gpio_get_level(DS_PIN)) return false;
    gpio_set_level(DS_PIN,0);
    esp_rom_delay_us(500);
    portENTER_CRITICAL(&ow_lock);
    gpio_set_level(DS_PIN,1);
    esp_rom_delay_us(68);
    bool presence = !gpio_get_level(DS_PIN);
    portEXIT_CRITICAL(&ow_lock);
    esp_rom_delay_us(420);
    return presence && gpio_get_level(DS_PIN);
}

static void ow_write_bit(int bit)
{
    portENTER_CRITICAL(&ow_lock);
    gpio_set_level(DS_PIN,0);
    esp_rom_delay_us(bit ? 5 : 62);
    gpio_set_level(DS_PIN,1);
    portEXIT_CRITICAL(&ow_lock);
    esp_rom_delay_us(bit ? 65 : 8);
}

static int ow_read_bit(void)
{
    portENTER_CRITICAL(&ow_lock);
    gpio_set_level(DS_PIN,0);
    esp_rom_delay_us(2);
    gpio_set_level(DS_PIN,1);
    esp_rom_delay_us(9);
    int bit = gpio_get_level(DS_PIN);
    portEXIT_CRITICAL(&ow_lock);
    esp_rom_delay_us(56);
    return bit;
}

#include "rb27_sensors_ds.h"
typedef struct {
    int64_t stamp;
    uint8_t rom[DS_LIMIT][8], count;
    int16_t raw[DS_LIMIT];
    bool overflow, fault;
} ds_group_t;

// One bus transaction per pass through the shared worker. Never sleep
// through conversion or block serial input for an entire enumeration.
static void poll_ds(ds_group_t *out, int64_t now)
{
    static ds_group_t scan;
    static ds_search_t search;
    static enum { SEARCH, CONVERT, READ } state;
    static int64_t due;
    static int index;
    if (now < due) return;
    if (state == SEARCH) {
        scan.fault = !ds_search(&search);
        for (int i = 0; i < scan.count; ++i)
            if (!memcmp(scan.rom[i],search.rom,8)) scan.fault = true;
        if (!scan.fault) {
            memcpy(scan.rom[scan.count++],search.rom,8);
            if (!search.branch) state = CONVERT;
            else if (scan.count == DS_LIMIT) scan.overflow = true;
            if (!scan.overflow) return;
        }
        scan.count = 0;
    } else if (state == CONVERT) {
        if (ow_reset()) {
            ds_send(0xcc);
            ds_send(0x44);
            due = millis()+800;
            state = READ;
            return;
        }
        scan.count = 0;
        scan.fault = true;
    } else {
        int16_t raw;
        if (ds_read(scan.rom[index],&raw)) scan.raw[index] = raw;
        else {
            scan.raw[index] = INT16_MIN;
            scan.fault = true;
        }
        if (++index < scan.count) return;
    }
    // A delayed scratchpad read cannot make an old conversion fresh.
    scan.stamp = state == READ ? due : now;
    *out = scan;
    scan = (ds_group_t){0};
    search = (ds_search_t){0};
    state = SEARCH;
    index = 0;
    due = now+4000;
}

typedef struct {
    ds_group_t ds;
    int64_t pm_ms;
    uint16_t pm[3];
    int64_t fix_ms, rtu_ms, case_ms, leak_ms;
    double lat, lon, speed;
    int reg;
    bool open, wet;
} wired_t;

static radio_t esp, ble;
static wired_t wired;

bool rb31_pms_enabled(void) { return cfg.pms; }

uint64_t rb29_sensor_pins(void)
{
    return sensor_pins(&cfg);
}

static int64_t millis(void)
{
    return esp_timer_get_time()/1000;
}

// No allocations, logging or other blocking work on the Wi-Fi / BLE tasks.
static void receive(radio_t *slot, const uint8_t *data, size_t length)
{
    radio_t r;
    if (!sensor_ad(data, length, &r.value)) return;
    r.stamp = millis();
    portENTER_CRITICAL(&lock);
    *slot = r;
    portEXIT_CRITICAL(&lock);
}

static void esp_receive(const esp_now_recv_info_t *info, const uint8_t *data, int length)
{
    if (info && info->src_addr && !memcmp(info->src_addr, cfg.esp, 6) && data && length > 0)
        receive(&esp, data, length);
}

static bool ble_supported(void)
{
#if !CONFIG_BT_NIMBLE_ENABLED
    return false;
#elif CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL
    return esp_psram_is_initialized();
#else
    return true;
#endif
}

#if CONFIG_BT_NIMBLE_ENABLED
static int ble_event(struct ble_gap_event *event, void *arg)
{
    if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) atomic_store(&ble_ready, false);
    if (event->type != BLE_GAP_EVENT_DISC) return 0;
    for (int i = 0; i < 6; i++)
        if (event->disc.addr.val[5-i] != cfg.ble[i]) return 0;
    if (event->disc.data) receive(&ble, event->disc.data, event->disc.length_data);
    return 0;
}

static void ble_scan(void)
{
    // Listen for 20 ms per 200 ms. Passive scan does not solicit replies.
    struct ble_gap_disc_params options = {.passive = 1, .itvl = 320, .window = 32};
    uint8_t addr;
    bool ok = !ble_hs_id_infer_auto(0, &addr) &&
              !ble_gap_disc(addr, BLE_HS_FOREVER, &options, ble_event, NULL);
    atomic_store(&ble_ready, ok);
}

static void ble_reset(int reason)
{
    atomic_store(&ble_ready, false);
}

static void ble_loop(void *arg)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}
#endif

static bool serial_start(uart_port_t port)
{
    const bool rtu = port == UART_NUM_2;
    const uart_config_t config = {
        .baud_rate = 9600, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };
    if (uart_is_driver_installed(port) ||
        uart_driver_install(port, 1024, 0, 0, NULL, 0) != ESP_OK) return false;
    if (uart_param_config(port, &config) == ESP_OK &&
        (!rtu || uart_set_mode(port, UART_MODE_RS485_HALF_DUPLEX) == ESP_OK) &&
        uart_set_pin(port, rtu ? RS_TX : UART_PIN_NO_CHANGE, rtu ? RS_RX : GNSS_RX,
                     rtu ? RS_DE : UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) == ESP_OK) return true;
    uart_driver_delete(port);
    return false;
}

static void poll_pm(wired_t *v, int64_t ms)
{
    static pms_t parser;
    static int64_t last_poll, first, last;
    uint8_t data[128];
    if (!sensor_fresh(last_poll,ms,1000)) {
        parser.used = 0;
        v->pm_ms = 0;
        if (uart_flush_input(UART_NUM_1) != ESP_OK) return;
    }
    last_poll = ms;
    int n = uart_read_bytes(UART_NUM_1,data,sizeof(data),0);
    for (int i = 0; i < n; ++i) {
        if (!sensor_pm(&parser,data[i],v->pm)) continue;
        if (!sensor_fresh(last,ms,10000)) first = ms;
        last = ms;
        v->pm_ms = ms-first >= 30000 ? ms : 0;
    }
}

static void poll_gps(wired_t *v, int64_t ms)
{
    static char sentence[100];
    static size_t len;
    uint8_t data[128];
    int n = uart_read_bytes(UART_NUM_1, data, sizeof(data), 0);
    for (int i = 0; i < n; i++) {
        uint8_t ch = data[i];
        if (ch == '$') len = 0;
        else if (!len) continue;
        if (ch == '\n' || ch == '\r') {
            sentence[len] = 0;
            double lat, lon, speed;
            int fix = sensor_rmc(sentence, &lat, &lon, &speed);
            if (fix > 0) {
                v->lat = lat;
                v->lon = lon;
                v->speed = speed;
                v->fix_ms = ms;
            } else if (fix < 0) v->fix_ms = 0;
            len = 0;
        } else if (len < sizeof(sentence)-1 && ch >= 32 && ch < 127) sentence[len++] = ch;
        else len = 0;
    }
}

// One read request at a time. No broadcast or write function. Wait for a
// complete frame without blocking the contact and GNSS polling loop.
static void poll_rtu(wired_t *v, int64_t ms)
{
    static int64_t next, deadline;
    if (deadline && ms >= deadline) {
        uint8_t reply[8];
        int length = uart_read_bytes(UART_NUM_2, reply, sizeof(reply), 0);
        v->reg = sensor_register(reply, length, cfg.slave, cfg.function);
        v->rtu_ms = v->reg >= 0 ? ms : 0;
        deadline = 0;
    }
    if (ms < next || rb_trial_pending()) return;
    next = ms + 5000;
    uint8_t request[8];
    sensor_query(request, cfg.slave, cfg.function, cfg.reg);
    if (uart_flush_input(UART_NUM_2) == ESP_OK &&
        uart_write_bytes(UART_NUM_2, request, sizeof(request)) == sizeof(request))
        deadline = ms + 300;
    else v->rtu_ms = 0;
}

static void poll_sensors(void *arg)
{
    wired_t v = {0};
    sensor_contact_t contact = {0}, leak = {0};
    for (;;) {
        int64_t now = millis();
        if (contact_ready) {
            if (sensor_debounce(&contact, gpio_get_level(CASE_PIN), now))
                rb_notice(contact.open ? "Корпус открыт" : "Корпус закрыт");
            v.open = contact.open;
            v.case_ms = contact.stable ? now : 0;
        }
        if (leak_ready) {
            if (sensor_debounce(&leak, !gpio_get_level(LEAK_PIN), now))
                rb_notice(leak.open ? "Обнаружена протечка воды" : "Датчик протечки сухой");
            v.wet = leak.open;
            v.leak_ms = leak.stable ? now : 0;
        }
        if (gps_ready) poll_gps(&v, now);
        if (pms_ready) poll_pm(&v, now);
        if (ds_ready) poll_ds(&v.ds,now);
        if (rtu_ready) poll_rtu(&v, now);
        portENTER_CRITICAL(&lock);
        wired = v;
        portEXIT_CRITICAL(&lock);
        vTaskDelay(pdMS_TO_TICKS(40) + 1);
    }
}

void rb27_sensors_init(void)
{
    cfg = sensor_defaults();
    sensor_cfg_t saved = cfg;
    bool current = rb27_load_record(SENSOR_KEY, &saved, sizeof(saved));
    if (!current && !rb27_load_record(SENSOR_KEY, &saved, SENSOR_V2_SIZE)) {
        invalid = !rb28_record_absent(SENSOR_KEY);
        return;
    }
    if (current != (saved.version == 3) || !sensor_valid(&saved)) {
        invalid = true;
        return;
    }
    cfg = saved;
    cfg.version = 3;
    conflict = rb29_accessory_busy(sensor_pins(&cfg));
    if (conflict) return;
    if (sensor_mac_set(cfg.esp) && esp_now_init() == ESP_OK) {
        esp_ready = esp_now_register_recv_cb(esp_receive) == ESP_OK;
        if (!esp_ready) esp_now_deinit();
    }
#if CONFIG_BT_NIMBLE_ENABLED
    if (sensor_mac_set(cfg.ble) && ble_supported() && nimble_port_init() == ESP_OK) {
        ble_hs_cfg.sync_cb = ble_scan;
        ble_hs_cfg.reset_cb = ble_reset;
        nimble_port_freertos_init(ble_loop);
    }
#endif
    if (!sensor_pins(&cfg)) return;
    gpio_config_t contact = {.pin_bit_mask = SENSOR_CASE, .mode = GPIO_MODE_INPUT,
                             .pull_up_en = GPIO_PULLUP_ENABLE};
    contact_ready = cfg.contact && gpio_config(&contact) == ESP_OK;
    contact.pin_bit_mask = SENSOR_LEAK;
    leak_ready = cfg.leak && gpio_config(&contact) == ESP_OK;
    gpio_config_t one_wire = {.pin_bit_mask = SENSOR_DS, .mode = GPIO_MODE_INPUT_OUTPUT_OD};
    ds_ready = cfg.ds && gpio_set_level(DS_PIN,1) == ESP_OK && gpio_config(&one_wire) == ESP_OK;
    pms_ready = cfg.pms && serial_start(UART_NUM_1);
    gps_ready = cfg.gps && serial_start(UART_NUM_1);
    rtu_ready = cfg.rtu && serial_start(UART_NUM_2);
    if ((pms_ready || ds_ready || contact_ready || leak_ready || gps_ready || rtu_ready) &&
        xTaskCreate(poll_sensors, "sensors", 4096, NULL, 1, NULL) != pdPASS) {
        if (gps_ready || pms_ready) uart_driver_delete(UART_NUM_1);
        if (rtu_ready) uart_driver_delete(UART_NUM_2);
        pms_ready = ds_ready = leak_ready = contact_ready = gps_ready = rtu_ready = false;
    }
}

static void radio_status(cJSON *out, const uint8_t mac[6], const char *prefix,
                         radio_t r, bool ready, int64_t now)
{
    char addr[18] = "", key[24];
    if (sensor_mac_set(mac))
        snprintf(addr,sizeof(addr),"%02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    snprintf(key,sizeof(key),"%sMac",prefix);
    cJSON_AddStringToObject(out,key,addr);
    snprintf(key,sizeof(key),"%sReady",prefix);
    cJSON_AddBoolToObject(out,key,ready);
    if (!ready || !sensor_fresh(r.stamp,now,180000)) return;
    if (r.value.centi_c != INT16_MIN) {
        snprintf(key,sizeof(key),"%sC",prefix);
        cJSON_AddNumberToObject(out,key,r.value.centi_c/100.0);
    }
    if (r.value.centi_rh >= 0) {
        snprintf(key,sizeof(key),"%sHumidityPct",prefix);
        cJSON_AddNumberToObject(out,key,r.value.centi_rh/100.0);
    }
    if (r.value.pct >= 0) {
        snprintf(key,sizeof(key),"%sBatteryPct",prefix);
        cJSON_AddNumberToObject(out,key,r.value.pct);
    }
}

void rb27_sensors_status(cJSON *out)
{
    portENTER_CRITICAL(&lock);
    radio_t e = esp, b = ble;
    wired_t v = wired;
    portEXIT_CRITICAL(&lock);
    int64_t now = millis();
    cJSON_AddBoolToObject(out,"invalid",invalid);
    cJSON_AddBoolToObject(out,"conflict",conflict);
    cJSON_AddBoolToObject(out,"pmsBusy",rb29_accessory_busy(SENSOR_PMS));
    cJSON_AddBoolToObject(out,"dsBusy",rb29_accessory_busy(SENSOR_DS));
    cJSON_AddBoolToObject(out,"ds",cfg.ds);
    cJSON_AddBoolToObject(out,"dsReady",ds_ready);
    if (ds_ready && sensor_fresh(v.ds.stamp,now,10000)) {
        cJSON_AddBoolToObject(out,"dsOverflow",v.ds.overflow);
        cJSON_AddBoolToObject(out,"dsFault",v.ds.fault);
        cJSON *probes = cJSON_AddArrayToObject(out,"probes");
        for (int i = 0; probes && i < v.ds.count; i++) {
            cJSON *probe = cJSON_CreateObject();
            if (!probe) break;
            cJSON_AddItemToArray(probes,probe);
            char name[17];
            for (int b = 0; b < 8; b++) snprintf(name+2*b,3,"%02X",v.ds.rom[i][b]);
            cJSON_AddStringToObject(probe,"rom",name);
            if (v.ds.raw[i] != INT16_MIN) cJSON_AddNumberToObject(probe,"c",v.ds.raw[i]/16.0);
        }
    }
    cJSON_AddBoolToObject(out,"pms",cfg.pms);
    cJSON_AddBoolToObject(out,"pmsReady",pms_ready);
    if (pms_ready && sensor_fresh(v.pm_ms,now,10000)) {
        cJSON_AddNumberToObject(out,"pm1",v.pm[0]);
        cJSON_AddNumberToObject(out,"pm25",v.pm[1]);
        cJSON_AddNumberToObject(out,"pm10",v.pm[2]);
    }
    cJSON_AddBoolToObject(out,"gpsBusy",rb29_accessory_busy(SENSOR_GPS));
    cJSON_AddBoolToObject(out,"rtuBusy",rb29_accessory_busy(SENSOR_RTU));
    cJSON_AddBoolToObject(out,"contactBusy",rb29_accessory_busy(SENSOR_CASE));
    cJSON_AddBoolToObject(out,"leakBusy",rb29_accessory_busy(SENSOR_LEAK));
    cJSON_AddBoolToObject(out,"gps",cfg.gps);
    cJSON_AddBoolToObject(out,"gpsReady",gps_ready);
    cJSON_AddBoolToObject(out,"shareGps",cfg.share_gps);
    if (cfg.gps && !rb_trial_pending() && sensor_fresh(v.fix_ms,now,10000)) {
        cJSON_AddNumberToObject(out,"lat",v.lat);
        cJSON_AddNumberToObject(out,"lon",v.lon);
        if (v.speed >= 0) cJSON_AddNumberToObject(out,"speedKmh",v.speed);
    }
    cJSON_AddBoolToObject(out,"contact",cfg.contact);
    cJSON_AddBoolToObject(out,"contactReady",contact_ready);
    if (sensor_fresh(v.case_ms,now,500)) cJSON_AddBoolToObject(out,"caseOpen",v.open);
    cJSON_AddBoolToObject(out,"leak",cfg.leak);
    cJSON_AddBoolToObject(out,"leakReady",leak_ready);
    if (sensor_fresh(v.leak_ms,now,500)) cJSON_AddBoolToObject(out,"wet",v.wet);
    cJSON_AddBoolToObject(out,"rtu",cfg.rtu);
    cJSON_AddBoolToObject(out,"rtuReady",rtu_ready);
    cJSON_AddNumberToObject(out,"slave",cfg.slave);
    cJSON_AddNumberToObject(out,"function",cfg.function);
    cJSON_AddNumberToObject(out,"reg",cfg.reg);
    if (sensor_fresh(v.rtu_ms,now,6000)) cJSON_AddNumberToObject(out,"rtuValue",v.reg);
    cJSON_AddBoolToObject(out,"bleSupported",ble_supported());
    radio_status(out,cfg.esp,"esp",e,esp_ready,now);
    radio_status(out,cfg.ble,"ble",b,atomic_load(&ble_ready),now);
}

esp_err_t rb27_sensors_action(const char *op, const cJSON *in, cJSON *out)
{
    sensor_cfg_t next;
    if (strcmp(op,"save") || !sensor_parse(in, &next)) return ESP_ERR_INVALID_ARG;
    if (!cJSON_GetObjectItemCaseSensitive(in,"leak")) next.leak = cfg.leak;
    if (!cJSON_GetObjectItemCaseSensitive(in,"ds")) {
        next.ds = cfg.ds;
        next.pms = cfg.pms;
    }
    if (!sensor_valid(&next)) return ESP_ERR_INVALID_ARG;
    if (sensor_mac_set(next.ble) && !ble_supported()) return ESP_ERR_NOT_SUPPORTED;
    if (rb29_accessory_busy(sensor_pins(&next))) {
        cJSON_AddStringToObject(out, "error", "GPIO conflict");
        return ESP_ERR_INVALID_STATE;
    }
    return rb27_save_record(SENSOR_KEY, &next, sizeof(next));
}
#endif
