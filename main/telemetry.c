#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include "cJSON.h"
#include "driver/temperature_sensor.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "telemetry_core.h"
#include "rb27.h"
#include "rb27_modem.h"

#define STATS_NAMESPACE "rb_stats"
#define CHECKPOINT_SECONDS 300

static const char *TAG = "telemetry";
static StaticSemaphore_t lock_storage;
static SemaphoreHandle_t lock;
static temperature_sensor_handle_t sensor;
static traffic_meter_t meter;
static int64_t last_checkpoint;
static bool archive_dirty, events_dirty, resetting, storage_error;

typedef struct {
    telemetry_clock_t clock;
    traffic_book_t traffic;
    outage_log_t outages;
    float temperature;
    bool temperature_valid;
} monitor_t;

static monitor_t monitor;
_Static_assert(sizeof(traffic_day_t) == 32, "Update days1 format");
_Static_assert(sizeof(traffic_live_t) == 72, "Update live1 format");
_Static_assert(sizeof(outage_t) == 16, "Update events1 format");

static void load_blob(nvs_handle_t h, const char *key, void *dest, size_t size)
{
    size_t actual = size;
    esp_err_t err = nvs_get_blob(h, key, dest, &actual);
    if (err == ESP_ERR_NVS_NOT_FOUND || (err == ESP_OK && actual == size)) return;
    memset(dest, 0, size);
    storage_error = true; // preserve a record we could not read
    ESP_LOGW(TAG, "Could not load %s (%s, %u bytes)", key, esp_err_to_name(err), (unsigned)actual);
}

// Called with the monitor mutex held. NVS skips writes of unchanged blobs.
// Archive the completed day before replacing the live record. If power is
// lost between writes, the live copy wins when the same date appears twice.
static bool checkpoint(void)
{
    if (resetting || storage_error) return false;
    rb27_history_checkpoint();
    rb29_radio_checkpoint();
    nvs_handle_t h;
    traffic_book_t *book = &monitor.traffic;
    esp_err_t err = nvs_open(STATS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        if (archive_dirty)
            err = nvs_set_blob(h, "days1", book->archive, sizeof(book->archive));
        if (err == ESP_OK)
            err = nvs_set_blob(h, "live1", &book->live, sizeof(book->live));
        if (err == ESP_OK)
            err = nvs_set_blob(h, "events1", monitor.outages.rows, sizeof(monitor.outages.rows));
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err == ESP_OK) archive_dirty = events_dirty = false;
    else ESP_LOGW(TAG, "Checkpoint failed (%s)", esp_err_to_name(err));
    return err == ESP_OK;
}

static void save_on_restart(void)
{
    if (xSemaphoreTake(lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        checkpoint();
        xSemaphoreGive(lock);
    }
}

void rb_monitor_reset(void)
{
    if (lock) xSemaphoreTake(lock, portMAX_DELAY);
    rb27_history_reset();
    rb29_radio_reset();
    resetting = true; // block any subsequent tick or shutdown checkpoint
    nvs_handle_t h;
    esp_err_t err = nvs_open(STATS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_all(h);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "Could not clear statistics (%s)", esp_err_to_name(err));
    if (lock) xSemaphoreGive(lock);
}

static billing_t mobile_period(const traffic_book_t *book, telemetry_clock_t now)
{
    return billing_period(book,now,rb28_billing_day(),rb31_cycle_days(),rb31_cycle_anchor());
}

void rb_monitor_init(void)
{
    if (lock) return;
    lock = xSemaphoreCreateMutexStatic(&lock_storage);
    nvs_handle_t h;
    esp_err_t err = nvs_open(STATS_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_OK) {
        load_blob(h, "days1", monitor.traffic.archive, sizeof(monitor.traffic.archive));
        load_blob(h, "live1", &monitor.traffic.live, sizeof(monitor.traffic.live));
        // Monotonic timestamps only apply within one boot. Keep the last
        // measured duration of any outage interrupted by a reboot.
        load_blob(h, "events1", monitor.outages.rows, sizeof(monitor.outages.rows));
        nvs_close(h);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        storage_error = true;
        ESP_LOGW(TAG, "Could not read statistics (%s)", esp_err_to_name(err));
    }
    billing_t cycle=mobile_period(&monitor.traffic,(telemetry_clock_t){0});
    rb27_traffic(cycle.first,cycle.mobile);
    const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    err = temperature_sensor_install(&config, &sensor);
    if (err == ESP_OK && temperature_sensor_enable(sensor) != ESP_OK) {
        temperature_sensor_uninstall(sensor);
        sensor = NULL;
    }
    if (!sensor) ESP_LOGW(TAG, "Chip temperature unavailable");
    if (esp_register_shutdown_handler(save_on_restart) != ESP_OK)
        ESP_LOGW(TAG, "No shutdown checkpoint available");
}

static void report_changes(outage_change_t change, int mode, int reason, unsigned warning)
{
    char message[128];
    if (change.started) {
        if (reason == RB_LINK_DOWN) rb_notice("Нет подключения к внешней сети");
        else if (reason == RB_DNS_DOWN) rb_notice("DNS не отвечает");
        else rb_notice("Интернет недоступен");
    }
    if (change.switched) {
        snprintf(message, sizeof(message), "Смена подключения на %s", wan_name(mode));
        rb_notice(message);
    }
    if (change.ended) {
        snprintf(message, sizeof(message), "Связь восстановлена через %" PRIu32 " с", change.seconds);
        rb_notice(message);
    }
    if (warning)
        rb_notice(warning == 100 ? "Лимит мобильного трафика за период исчерпан"
                                 : "Израсходовано 80% лимита мобильного трафика за период");
}

void rb_monitor_tick(int mode, int reason, uint64_t rx, uint64_t tx)
{
    if (!lock) return;
    int64_t uptime = esp_timer_get_time() / 1000000;
    telemetry_clock_t now = telemetry_clock(time(NULL));
    int minute = rb_reboot_minute();
    bool trial = rb_trial_pending();
    uint32_t limit = rb_mobile_limit_mib();
    float celsius = 0;
    bool valid = sensor && temperature_sensor_get_celsius(sensor, &celsius) == ESP_OK && isfinite(celsius);

    xSemaphoreTake(lock, portMAX_DELAY);
    if (resetting) {
        xSemaphoreGive(lock);
        return;
    }
    monitor.clock = now;
    monitor.temperature = celsius;
    monitor.temperature_valid = valid;
    rb27_temperature(celsius,valid);
    traffic_book_t *book = &monitor.traffic;
    const unsigned previous=book->live.warning;
    unsigned old_first=mobile_period(book,(telemetry_clock_t){0}).first;
    usage_t delta=traffic_sample(&meter,mode,rx,tx);
    bool rollover = traffic_record(book, now, delta);
    archive_dirty |= rollover;
    billing_t cycle=mobile_period(book,now);
    if (rollover) book->live.warning=cycle.first==old_first ? previous : 0;
    rb27_traffic(cycle.first,cycle.mobile);
    unsigned warning = now.date ? traffic_alert(&book->live,limit,cycle.mobile) : 0;
    outage_change_t change = outages_update(&monitor.outages, mode, reason, now.epoch, uptime);
    bool restart = !rb27_safe_mode() && restart_due(now, minute, trial, book->live.last_restart);
    if (restart) book->live.last_restart = now.date;
    // Coalesce flapping links instead of committing NVS on every transition.
    events_dirty |= change.started || change.ended || change.switched;
    if (restart || rollover || warning || (events_dirty && uptime - last_checkpoint >= 60) ||
        uptime - last_checkpoint >= CHECKPOINT_SECONDS) {
        last_checkpoint = uptime;
        // Never reboot into the same scheduled minute without a durable marker.
        if (!checkpoint()) restart = false;
    }
    xSemaphoreGive(lock);

    if (!rb27_safe_mode())
        rb29_radio_tick(delta.mobile, reason!=RB_OK && reason!=RB_UNKNOWN);
    rb30_resources_tick();
    rb29_health_tick();
    if (!rb27_safe_mode()) rb_access_flush_notice();
    report_changes(change, mode, reason, warning);
    if (!restart) rb28_maintenance_tick();
    if (restart && !rb_trial_pending()) {
        ESP_LOGI(TAG, "Scheduled restart");
        esp_restart();
    }
}

static cJSON *add_row(cJSON *list)
{
    if (!list) return NULL;
    cJSON *row = cJSON_CreateObject();
    if (!row || !cJSON_AddItemToArray(list, row)) {
        cJSON_Delete(row);
        return NULL;
    }
    return row;
}

static void add_usage(cJSON *item, usage_t usage)
{
    if (!item) return;
    cJSON_AddNumberToObject(item, "rx", usage.rx);
    cJSON_AddNumberToObject(item, "tx", usage.tx);
}

void rb_monitor_status(cJSON *root)
{
    if (!root || !lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    monitor_t snapshot = monitor;
    xSemaphoreGive(lock);

    if (snapshot.temperature_valid) cJSON_AddNumberToObject(root, "temperature", snapshot.temperature);
    else cJSON_AddNullToObject(root, "temperature");
    cJSON *events = cJSON_AddArrayToObject(root, "outages");
    for (unsigned i = 0; i < OUTAGE_COUNT; ++i) {
        const outage_t *event = &snapshot.outages.rows[i];
        const char *reason;
        switch (event->reason) {
            case RB_LINK_DOWN: reason = "link"; break;
            case RB_INTERNET_DOWN: reason = "internet"; break;
            case RB_DNS_DOWN: reason = "dns"; break;
            case OUTAGE_SWITCH: reason = "switch"; break;
            default: continue;
        }
        cJSON *row = add_row(events);
        if (!row) break;
        cJSON_AddNumberToObject(row, "start", event->start);
        cJSON_AddNumberToObject(row, "seconds", event->seconds);
        cJSON_AddStringToObject(row, "reason", reason);
        cJSON_AddBoolToObject(row, "active", i == 0 && snapshot.outages.active);
    }
    cJSON *traffic = cJSON_AddObjectToObject(root, "traffic");
    if (!traffic) return;
    traffic_totals_t totals = traffic_totals(&snapshot.traffic, snapshot.clock);
    add_usage(cJSON_AddObjectToObject(traffic, "day"), totals.day);
    add_usage(cJSON_AddObjectToObject(traffic, "week"), totals.week);
    add_usage(cJSON_AddObjectToObject(traffic, "month"), totals.month);
    unsigned day=rb28_billing_day();
    billing_t cycle=mobile_period(&snapshot.traffic,snapshot.clock);
    if (rb31_cycle_days()) cJSON_AddBoolToObject(traffic,"fixedCycle",true);
    cJSON_AddNumberToObject(traffic,"billingDay",day);
    cJSON_AddNumberToObject(traffic,"cycleDays",rb31_cycle_days() ? rb31_cycle_days() : cycle.length);
    cJSON_AddNumberToObject(traffic,"cycleElapsed",cycle.elapsed);
    cJSON_AddNumberToObject(traffic,"cycleMobile",cycle.mobile);
    cJSON_AddNumberToObject(traffic,"mobileBytes",cycle.mobile);
    cJSON_AddBoolToObject(traffic, "mobileWarning", snapshot.clock.date && snapshot.traffic.live.warning);
    cJSON *daily = cJSON_AddArrayToObject(traffic, "daily");
    if (!snapshot.clock.date) return;
    for (int age = TRAFFIC_DAYS - 1; age >= 0; --age) {
        const traffic_day_t *day = traffic_day(&snapshot.traffic, snapshot.clock.number - age);
        if (!day) continue;
        cJSON *row = add_row(daily);
        if (!row) break;
        cJSON_AddNumberToObject(row, "date", day->date);
        add_usage(row, day->usage);
    }
}
#endif
