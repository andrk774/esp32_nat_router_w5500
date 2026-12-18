#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "rb27.h"
#include "rb27_hardware.h"
#include "rb27_modem.h"
#include "usb_modem_uplink.h"
#include "modem27_parse.h"

#define USSD_KEY "x27_ussd"
#define CACHE_US INT64_C(60000000)

typedef enum { READ_SMS, USSD, SET_BAND } operation_t;
typedef struct {
    operation_t op;
    unsigned session, value, last, ticket;
    bool busy;
    int64_t expires;
    esp_err_t error;
    modem27_message_t message;
} job_t;

static job_t job;
static struct {
    char amount[32];
    unsigned session;
    int64_t expires;
} balance;
static uint8_t preset;
static SemaphoreHandle_t jobs;
static atomic_bool initialized;
static atomic_uint retries, wait_seconds;

void rb27_modem_init(void)
{
    static StaticSemaphore_t storage;
    jobs = xSemaphoreCreateMutexStatic(&storage);
    if (!rb27_load_record(USSD_KEY, &preset, sizeof(preset)) || preset > 3) preset = 0;
    if (rb27_modem_power_available()) usb_modem_power_hook(rb27_modem_power);
    atomic_store(&initialized, true);
}

static void expire(void)
{
    int64_t now = esp_timer_get_time();
    if (!job.busy && job.ticket && now >= job.expires) memset(&job, 0, sizeof(job));
    if (balance.expires && now >= balance.expires) memset(&balance, 0, sizeof(balance));
}

bool rb27_modem_busy(void)
{
    if (!atomic_load(&initialized)) return false;
    if (xSemaphoreTake(jobs, 0) != pdTRUE) return true;
    expire();
    bool busy = job.busy;
    xSemaphoreGive(jobs);
    return busy;
}

bool rb27_modem_restart_due(int64_t sec, bool healthy, bool watchdog, bool manual)
{
    static modem27_recovery_t recovery; // owned by WAN monitor
    if (rb27_modem_busy()) return false; // Do not spend a retry during a long USSD.
    bool allowed = !rb_trial_pending() && !rb27_safe_mode() && !rb27_mobile_blocked();
    bool restart = modem27_restart(&recovery, sec, healthy, allowed && watchdog, allowed && manual);
    atomic_store(&retries, recovery.attempts);
    atomic_store(&wait_seconds, recovery.next > sec ? (unsigned)(recovery.next - sec) : 0);
    return restart;
}

void rb27_modem_status(cJSON *out)
{
    modem27_radio_t radio;
    bool available = usb_modem_radio(&radio);
    cJSON_AddBoolToObject(out, "at", available);
    cJSON_AddBoolToObject(out, "power", rb27_modem_power_available());
    cJSON_AddNumberToObject(out, "backoff", atomic_load(&wait_seconds));
    cJSON_AddNumberToObject(out, "level", atomic_load(&retries));
    cJSON_AddNumberToObject(out, "preset", preset);
    if (available) {
        cJSON_AddBoolToObject(out, "ec25", radio.ec25);
        if (radio.rsrp != -999) cJSON_AddNumberToObject(out, "rsrp", radio.rsrp);
        if (radio.rsrq_x2 != -999) cJSON_AddNumberToObject(out, "rsrq", radio.rsrq_x2 / 2.0);
        if (radio.sinr_x5 != -999) cJSON_AddNumberToObject(out, "sinr", radio.sinr_x5 / 5.0);
        if (radio.sms) {
            cJSON_AddNumberToObject(out, "used", radio.used);
            cJSON_AddNumberToObject(out, "slots", radio.total);
        }
        if (radio.ec25 && radio.bands) {
            char mask[19];
            snprintf(mask, sizeof(mask), "0x%" PRIX64, radio.bands);
            cJSON_AddStringToObject(out, "bands", mask);
        }
    }
    if (jobs && xSemaphoreTake(jobs, 0) == pdTRUE) {
        expire();
        cJSON_AddBoolToObject(out, "busy", job.busy);
        xSemaphoreGive(jobs);
    }
}

static void run(void *unused)
{
    // While busy, only this task writes job.message. No cached contents go
    // into diagnostics, status polls, backup, NVS or system logs.
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (!rb_trial_pending() && !rb27_safe_mode()) {
        switch (job.op) {
        case READ_SMS: err = usb_modem_sms(job.session, job.value, job.last, &job.message); break;
        case USSD: err = usb_modem_balance(job.session, job.value, &job.message); break;
        case SET_BAND: err = usb_modem_band(job.session, job.value); break;
        }
    }
    xSemaphoreTake(jobs, portMAX_DELAY);
    job.error = err;
    job.expires = esp_timer_get_time() + CACHE_US;
    if (job.op == USSD && job.value == preset) {
        memset(&balance, 0, sizeof(balance));
        balance.expires = job.expires;
        balance.session = job.session;
        if (err == ESP_OK) modem27_amount(job.message.text, balance.amount, sizeof(balance.amount));
    }
    job.busy = false;
    if (!job.ticket) memset(&job, 0, sizeof(job)); // Telegram only needs the amount
    xSemaphoreGive(jobs);
    vTaskDelete(NULL);
}

// Called with jobs held. A second admin or the bot cannot overwrite a
// private reply before its originating view collects it.
static esp_err_t submit(operation_t op, unsigned value, unsigned last, unsigned session, cJSON *out)
{
    if (job.busy || job.ticket) return ESP_ERR_INVALID_STATE;
    unsigned ticket = out ? (esp_random() & 0x7fffffff) | 1 : 0;
    job = (job_t){.op=op, .value=value, .last=last, .session=session, .busy=true, .ticket=ticket};
    if (xTaskCreate(run, "modem_at", 4352, NULL, 3, NULL) != pdPASS) {
        memset(&job, 0, sizeof(job));
        return ESP_ERR_NO_MEM;
    }
    if (out) cJSON_AddNumberToObject(out, "ticket", ticket);
    return ESP_OK;
}

esp_err_t rb27_modem_balance(char *out, size_t size)
{
    modem27_radio_t radio;
    if (!out || size < sizeof(balance.amount)) return ESP_ERR_INVALID_ARG;
    *out = 0;
    if (!atomic_load(&initialized) || !preset || rb_trial_pending() ||
        rb27_safe_mode() || !usb_modem_radio(&radio)) return ESP_ERR_NOT_SUPPORTED;
    if (xSemaphoreTake(jobs, 0) != pdTRUE) return ESP_ERR_NOT_FINISHED;
    expire();
    esp_err_t err;
    if (balance.expires && balance.session == radio.session) {
        memcpy(out, balance.amount, sizeof(balance.amount));
        err = *out ? ESP_OK : ESP_FAIL;
    } else if (job.busy || job.ticket) err = ESP_ERR_NOT_FINISHED;
    else {
        err = submit(USSD, preset, 0, radio.session, NULL);
        if (err == ESP_OK) err = ESP_ERR_NOT_FINISHED;
    }
    xSemaphoreGive(jobs);
    return err;
}

static int integer(const cJSON *in, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(in, name);
    return cJSON_IsNumber(item) && item->valuedouble == item->valueint ? item->valueint : -1;
}

static esp_err_t collect(const cJSON *in, cJSON *out)
{
    if (!job.ticket || integer(in, "ticket") != (int)job.ticket) return ESP_ERR_INVALID_STATE;
    cJSON_AddBoolToObject(out, "pending", job.busy);
    if (job.busy) return ESP_OK;
    modem27_radio_t radio;
    bool same = usb_modem_radio(&radio) && radio.session == job.session;
    bool ok = same && job.error == ESP_OK;
    cJSON_AddBoolToObject(out, "success", ok);
    if (same && job.op == READ_SMS && job.message.slot) cJSON_AddNumberToObject(out, "slot", job.message.slot);
    if (ok && job.op != SET_BAND) {
        cJSON_AddStringToObject(out, "text", job.message.text);
        if (job.op == READ_SMS) {
            cJSON_AddStringToObject(out, "from", job.message.from);
            cJSON_AddBoolToObject(out, "unread", job.message.unread);
        }
    }
    memset(&job, 0, sizeof(job));
    return ESP_OK;
}

esp_err_t rb27_modem_action(const char *op, const cJSON *in, cJSON *out)
{
    if (!atomic_load(&initialized)) return ESP_ERR_INVALID_STATE;
    int code = integer(in, "preset");
    if (!strcmp(op, "save")) {
        if (code < 0 || code > 3) return ESP_ERR_INVALID_ARG;
        uint8_t value = code;
        return rb27_save_record(USSD_KEY, &value, sizeof(value));
    }
    if (xSemaphoreTake(jobs, pdMS_TO_TICKS(100)) != pdTRUE) return ESP_ERR_TIMEOUT;
    expire();
    esp_err_t err = ESP_ERR_INVALID_ARG;
    modem27_radio_t radio;
    if (!strcmp(op, "result")) err = collect(in, out);
    else if (!usb_modem_radio(&radio)) err = ESP_ERR_NOT_SUPPORTED;
    else if (!strcmp(op, "balance")) {
        if (code >= 1 && code <= 3) err = submit(USSD, code, 0, radio.session, out);
    } else if (!strcmp(op, "sms")) {
        int slot = integer(in, "slot");
        if (!radio.sms) err = ESP_ERR_NOT_SUPPORTED;
        else if (slot >= 1 && slot <= (int)radio.total) {
            bool find = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "find"));
            unsigned last = slot + (find ? 7 : 0);
            if (last > radio.total) last = radio.total;
            err = submit(READ_SMS, slot, last, radio.session, out);
        }
    } else if (!strcmp(op, "band")) {
        int band = integer(in, "band");
        if (!radio.ec25 || !radio.bands) err = ESP_ERR_NOT_SUPPORTED;
        else if (modem27_valid_band(band)) err = submit(SET_BAND, band, 0, radio.session, out);
    }
    xSemaphoreGive(jobs);
    return err;
}
#endif
