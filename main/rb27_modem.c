#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL

#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
#include <inttypes.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "rb27.h"
#include "router_runtime.h"
#include "rb27_hardware.h"
#include "rb27_modem.h"
#include "usb_modem_uplink.h"
#include "modem29_parse.h"

#define RADIO_KEY "x27_radio"
#define USSD_KEY "x27_ussd"
#define CACHE_US INT64_C(60000000)

typedef enum { READ_SMS, USSD, SET_BAND, SEND_SMS, RADIO_TASK } operation_t;
static void (*radio_work)(void);
typedef struct {
    operation_t op;
    unsigned session, value, last, ticket;
    bool busy;
    int64_t expires, requested;
    uint64_t card;
    unsigned plan_slot;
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

typedef struct { uint8_t version, home_only, automatic; } radio_cfg_t;
static radio_cfg_t policy;
bool rb30_slot_apn;
static atomic_uint align_until;
enum { MOBILE_DOWN, MOBILE_WAIT, MOBILE_DNS, MOBILE_UPSTREAM, MOBILE_OK };
static atomic_int link_state;
static int64_t send_after;

void rb27_modem_policy_init(void)
{
    radio_cfg_t saved;
    bool loaded=rb27_load_record(RADIO_KEY,&saved,sizeof(saved));
    if (loaded && saved.version==1 && saved.home_only<=1 && saved.automatic<=1) policy=saved;
    else {
        // Only a confirmed missing key gets first-install defaults.
        policy=(radio_cfg_t){.version=1,.home_only=loaded || !rb28_record_absent(RADIO_KEY)};
    }
    usb_modem_policy(policy.home_only, policy.automatic);
}

bool rb27_roaming_blocked(void)
{
    return policy.home_only && (router_profile.mode>=WAN_PPP || router_profile.backup>=WAN_PPP) &&
           !usb_modem_home();
}

static bool aligning(int64_t sec)
{
    return sec < atomic_load(&align_until);
}

// The WAN task calls this on its one-second tick. AT work remains on
// the existing I/O worker and never stalls route selection.
bool rb27_modem_poll_due(int64_t sec)
{
    static int64_t last = -60;
    bool fast = aligning(sec);
    bool waiting_apn = (policy.automatic || rb30_slot_apn) && !router_profile.apn[0] &&
                       atomic_load(&link_state)!=MOBILE_OK;
    if (!fast && !policy.home_only && !waiting_apn) return false;
    int period = fast ? 2 : 5;
    if (sec-last<period) return false;
    last=sec;
    return !rb27_modem_busy();
}

void rb27_modem_link(bool up, int internet, int dns)
{
    atomic_store(&link_state,!up ? MOBILE_DOWN : internet==0 ? MOBILE_UPSTREAM :
        dns==0 ? MOBILE_DNS : internet>0 && dns>0 ? MOBILE_OK : MOBILE_WAIT);
}

const char *rb29_modem_diagnosis(const modem27_radio_t *radio)
{
    int mode = router_profile.backup ? router_profile.backup : router_profile.mode;
    if (mode < WAN_PPP) return "disabled";
    int link = atomic_load(&link_state);
    bool roaming_block = rb27_roaming_blocked();
    if (!roaming_block && rb30_spend_blocked()) return "spend";
    if (!roaming_block && rb27_mobile_blocked()) return "quota";
    if (!roaming_block && link==MOBILE_OK) return "ok";
    if (radio) {
        if (radio->sim==SIM_MISSING) return "sim";
        if (radio->sim==SIM_PIN_NEEDED) return "pin";
        if (radio->sim==SIM_PUK_NEEDED) return "puk";
        if (radio->registration==3) return "denied";
        if (radio->registration==2) return "searching";
        if (radio->registration==0) return "unregistered";
    }
    if (roaming_block) return radio && radio->registration==5 ? "roaming" : "unverified";
    if (link==MOBILE_WAIT) return "testing";
    if (link==MOBILE_DNS) return "dns";
    if (radio && ((radio->rsrp!=-999 && radio->rsrp<=-115) ||
        (radio->rssi!=-999 && radio->rssi<=-105))) return "weak";
    if (link==MOBILE_UPSTREAM) return "upstream";
    if (!radio) return "usb";
    return "ppp";
}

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
    bool allowed = !rb_trial_pending() && !rb27_safe_mode() &&
        !(manual ? rb27_mobile_blocked() : rb30_mobile_link_blocked());
    int link=atomic_load(&link_state);
    // A modem that never supplies DNS can leave the probe result unknown.
    // Wait at least one full standalone probe interval before giving up.
    static int64_t waiting;
    if (!allowed || link!=MOBILE_WAIT) waiting=0;
    else if (!waiting) waiting=sec+1;
    bool tested=link!=MOBILE_WAIT || (waiting && sec+1-waiting>=90);
    bool retry_apn = allowed && !manual && (policy.automatic || rb30_slot_apn) &&
        !router_profile.apn[0] && tested && usb_modem_retry_apn(link==MOBILE_OK);
    bool restart = modem27_restart(&recovery, sec, healthy, allowed && watchdog,
                                   (allowed && manual) || retry_apn);
    atomic_store(&retries, recovery.attempts);
    atomic_store(&wait_seconds, recovery.next > sec ? (unsigned)(recovery.next - sec) : 0);
    return restart;
}

void rb27_modem_status(cJSON *out)
{
    modem27_radio_t radio;
    bool available = usb_modem_radio(&radio);
    cJSON_AddBoolToObject(out, "at", available);
    cJSON_AddBoolToObject(out, "homeOnly", policy.home_only);
    cJSON_AddBoolToObject(out, "autoApn", policy.automatic);
    cJSON_AddBoolToObject(out, "manualApn", router_profile.apn[0]!=0);
    cJSON_AddBoolToObject(out, "roamingBlocked", rb27_roaming_blocked());
    cJSON_AddStringToObject(out, "diagnosis", rb29_modem_diagnosis(available ? &radio : NULL));
    cJSON_AddBoolToObject(out, "power", rb27_modem_power_available());
    cJSON_AddNumberToObject(out, "backoff", atomic_load(&wait_seconds));
    cJSON_AddNumberToObject(out, "level", atomic_load(&retries));
    cJSON_AddNumberToObject(out, "preset", preset);
    if (available) {
        cJSON_AddNumberToObject(out, "session", radio.session);
        cJSON_AddNumberToObject(out, "sample", radio.sample);
        cJSON_AddNumberToObject(out, "registration", radio.registration);
        cJSON_AddStringToObject(out, "carrier", *radio.carrier ? radio.carrier : radio.plmn);
        if (radio.rssi!=-999) cJSON_AddNumberToObject(out, "rssi", radio.rssi);
        if (radio.cell) cJSON_AddNumberToObject(out, "cellId", radio.cell_id);
        if (radio.sector) {
            cJSON_AddNumberToObject(out, "pci", radio.pci);
            cJSON_AddNumberToObject(out, "earfcn", radio.earfcn);
        }
        const char *suggested = modem28_detect(&radio), *applied = usb_modem_auto_apn();
        if (suggested) cJSON_AddStringToObject(out, "suggested", suggested);
        if (applied && *applied) cJSON_AddStringToObject(out, "applied", applied);
        cJSON_AddNumberToObject(out,"apnState",radio.apn_state);
        if (radio.apn_manual) cJSON_AddBoolToObject(out,"slotManual",true);
        if (radio.apn_fallback) cJSON_AddBoolToObject(out,"apnFallback",true);
        const modem30_brand_t *mvno=modem30_mvno(&radio);
        if (mvno) {
            cJSON_AddStringToObject(out,"mvno",mvno->name);
            cJSON_AddStringToObject(out,"mvnoSource",radio.spn ? "sim" : "network");
        }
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
        int64_t remaining = send_after - esp_timer_get_time();
        if (remaining>0) cJSON_AddNumberToObject(out, "cooldown", (remaining+999999)/1000000);
        xSemaphoreGive(jobs);
    }
}

static void run(void *unused)
{
    (void)unused;
    // While busy, only this task writes job.message. No cached contents go
    // into diagnostics, status polls, backup, NVS or system logs.
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (job.op==RADIO_TASK) radio_work(); // reports skipped jobs too
    else if (!rb_trial_pending() && !rb27_safe_mode()) {
        switch (job.op) {
        case RADIO_TASK: break;
        case SEND_SMS: err = usb_modem_send(job.session, job.message.from, job.message.text); break;
        case READ_SMS: err = usb_modem_sms(job.session, job.value, job.last, &job.message); break;
        case USSD: err = usb_modem_balance(job.session, job.value, &job.message); break;
        case SET_BAND: err = usb_modem_band(job.session, job.value); break;
        }
    }
    xSemaphoreTake(jobs, portMAX_DELAY);
    if (job.op==SEND_SMS) memset(&job.message, 0, sizeof(job.message));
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
static esp_err_t submit(operation_t op, unsigned value, unsigned last, unsigned session, cJSON *out,
                        const modem27_message_t *payload)
{
    if (job.busy || job.ticket) return ESP_ERR_INVALID_STATE;
    unsigned ticket = out ? (esp_random() & 0x7fffffff) | 1 : 0;
    if (out && !cJSON_AddNumberToObject(out, "ticket", ticket)) return ESP_ERR_NO_MEM;
    job = (job_t){.op=op, .value=value, .last=last, .session=session, .busy=true, .ticket=ticket};
    if (payload) job.message = *payload;
    if (xTaskCreate(run, "modem_at", 5120, NULL, 3, NULL) != pdPASS) {
        memset(&job, 0, sizeof(job));
        return ESP_ERR_NO_MEM;
    }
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
        err = submit(USSD, preset, 0, radio.session, NULL, NULL);
        if (err == ESP_OK) err = ESP_ERR_NOT_FINISHED;
    }
    xSemaphoreGive(jobs);
    return err;
}

esp_err_t rb29_modem_start(void (*operation)(void), bool sms)
{
    if (!operation || !atomic_load(&initialized) || rb_trial_pending() || rb27_safe_mode())
        return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(jobs,0)!=pdTRUE) return ESP_ERR_TIMEOUT;
    expire();
    esp_err_t err=ESP_ERR_INVALID_STATE;
    if (!job.busy && !job.ticket && (!sms || esp_timer_get_time()>=send_after)) {
        radio_work=operation;
        err=submit(RADIO_TASK,0,0,0,NULL,NULL);
        if (err==ESP_OK && sms) send_after=esp_timer_get_time()+30000000;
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
    bool package=job.op==USSD && job.value>=11;
    bool same = usb_modem_radio(&radio) && radio.session == job.session &&
        (!package || (job.plan_slot==radio.slot && job.card==radio.card));
    bool ok = same && job.error == ESP_OK;
    cJSON_AddBoolToObject(out, "success", ok);
    if (same && job.op == READ_SMS && job.message.slot) cJSON_AddNumberToObject(out, "slot", job.message.slot);
    if (ok && (job.op == READ_SMS || job.op == USSD)) {
        cJSON_AddStringToObject(out, "text", job.message.text);
        if (job.op == READ_SMS) {
            cJSON_AddStringToObject(out, "from", job.message.from);
            cJSON_AddBoolToObject(out, "unread", job.message.unread);
            cJSON_AddBoolToObject(out,"tariffChange",modem29_tariff(job.message.text));
        } else {
            uint64_t bytes;
            if (modem29_data(job.message.text,&bytes)) {
                cJSON_AddNumberToObject(out,"dataBytes",bytes);
                uint64_t local;
                unsigned slot;
                bool night;
                if (job.requested && rb31_radio_remaining(&radio,job.requested,&slot,&night,&local)) {
                    cJSON_AddNumberToObject(out,"planSlot",slot);
                    cJSON_AddBoolToObject(out,"night",night);
                    cJSON_AddNumberToObject(out,"localBytes",local);
                    cJSON_AddNumberToObject(out,"difference",(double)bytes-(double)local);
                }
            }
        }
    }
    memset(&job, 0, sizeof(job));
    return ESP_OK;
}

esp_err_t rb27_modem_action(const char *op, const cJSON *in, cJSON *out)
{
    if (!atomic_load(&initialized)) return ESP_ERR_INVALID_STATE;
    if (!strcmp(op,"policy")) {
        const cJSON *guard=cJSON_GetObjectItemCaseSensitive(in,"homeOnly");
        const cJSON *automatic=cJSON_GetObjectItemCaseSensitive(in,"autoApn");
        if (!cJSON_IsBool(guard) || !cJSON_IsBool(automatic)) return ESP_ERR_INVALID_ARG;
        radio_cfg_t saved={1,cJSON_IsTrue(guard),cJSON_IsTrue(automatic)};
        return rb27_save_record(RADIO_KEY, &saved, sizeof(saved));
    }
    if (!strcmp(op,"balanceOnly")) {
        char amount[32];
        esp_err_t err=rb27_modem_balance(amount,sizeof(amount));
        if (err==ESP_ERR_NOT_FINISHED) {
            cJSON_AddBoolToObject(out,"pending",true);
            return ESP_OK;
        }
        if (err==ESP_OK) cJSON_AddStringToObject(out,"amount",amount);
        return err;
    }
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
    else if (!strcmp(op,"align")) {
        const cJSON *enable=cJSON_GetObjectItemCaseSensitive(in,"enabled");
        if (cJSON_IsBool(enable)) {
            unsigned end = cJSON_IsTrue(enable) ? esp_timer_get_time()/1000000+180 : 0;
            atomic_store(&align_until,end);
            err=ESP_OK;
        }
    } else if (!strcmp(op,"send")) {
        const char *phone=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"phone"));
        const char *text=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"text"));
        char pdu[MODEM28_PDU];
        if (integer(in,"session")!=(int)radio.session || esp_timer_get_time()<send_after)
            err=ESP_ERR_INVALID_STATE;
        else if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirm")) &&
                 modem28_submit(phone,text,pdu)) {
            modem27_message_t payload={0};
            // Already limited to 16 bytes and 70 BMP characters respectively.
            memcpy(payload.from,phone,strlen(phone)+1);
            memcpy(payload.text,text,strlen(text)+1);
            err=submit(SEND_SMS,0,0,radio.session,out,&payload);
            if (err==ESP_OK) send_after=esp_timer_get_time()+30000000;
        }
    } else if (!strcmp(op, "balance")) {
        if (code >= 1 && code <= 3) err = submit(USSD, code, 0, radio.session, out, NULL);
    } else if (!strcmp(op,"package")) {
        // One-shot checks only. Never persist these as bot balance presets.
        if (code>=11 && code<=13 && integer(in,"session")==(int)radio.session &&
            cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirm"))) {
            err=submit(USSD,code,0,radio.session,out,NULL);
            if (err==ESP_OK) {
                job.requested=time(NULL);
                job.plan_slot=radio.slot;
                job.card=radio.card;
            }
        }
    } else if (!strcmp(op, "sms")) {
        int slot = integer(in, "slot");
        if (!radio.sms) err = ESP_ERR_NOT_SUPPORTED;
        else if (slot >= 1 && slot <= (int)radio.total) {
            bool find = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "find"));
            unsigned last = slot + (find ? 7 : 0);
            if (last > radio.total) last = radio.total;
            err = submit(READ_SMS, slot, last, radio.session, out, NULL);
        }
    } else if (!strcmp(op, "band")) {
        int band = integer(in, "band");
        if (!radio.ec25 || !radio.bands) err = ESP_ERR_NOT_SUPPORTED;
        else if (modem27_valid_band(band)) err = submit(SET_BAND, band, 0, radio.session, out, NULL);
    }
    xSemaphoreGive(jobs);
    return err;
}
#endif
