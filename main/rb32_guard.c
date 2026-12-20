// Only the HTTPS worker owns a connection. An emergency callback stages a
// fixed, numeric snapshot and wakes that worker without waiting for it.
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_heap_task_info.h"
#include "esp_http_client.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "rb27.h"
#include "rb27_hardware.h"
#include "rb27_modem.h"
#include "rb31_diag.h"
#include "rb32_guard.h"
#include "rb32_model.h"
#include "rb_online.h"
#include "router_control.h"
#include "usb_modem_uplink.h"
#include "web_password.h"

typedef struct {
    uint32_t generation;
    uint8_t version,power;
    char host[97],token[97];
} guard_config_t;
static guard_config_t config; // immutable between boots
static atomic_bool changed,initialized;
static unsigned seconds(void) { return esp_timer_get_time()/1000000; }

typedef struct { char name[16]; unsigned growth,seconds; } suspect_t;
typedef struct {
    unsigned count;
    rb32_estimate_t estimate;
    suspect_t suspects[3];
} memory_t;
static memory_t memory={.estimate.eta=-1};
static bool tracking;
static rb32_usb_t usb;
static bool power_error;

enum { RB32_NONE,RB32_RAM,RB32_STALL,RB32_WATCHDOG,RB32_AP,RB32_PANIC,RB32_RESET };
enum { RB32_DISABLED,RB32_REPORT_IDLE,RB32_PENDING,RB32_SENT,RB32_FAILED };
static const char *const reasons[]={"","ram","stall","watchdog","ap","panic","reset"};
typedef struct {
    rb31_snap_t stats;
    rb32_estimate_t estimate;
    unsigned failures,cycles,reset,reason;
} report_t;
static RTC_NOINIT_ATTR struct {
    uint32_t generation,check;
    report_t report;
} pending_reset;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static rb31_snap_t current;
static report_t report;
static unsigned delivery,attempts,retry,serial;

#if CONFIG_HEAP_TASK_TRACKING
// The diagnostic build allocates one bounded scratch area in PSRAM.
// IDF copies names and totals under its own lock. Never dereference a task
// handle after that lock is released, even for a name lookup.
enum { MAX_TRACKED=48 };
typedef struct {
    TaskHandle_t handle;
    char name[configMAX_TASK_NAME_LEN];
    rb32_window_t growth;
    bool seen;
} task_history_t;
static struct {
    task_stat_t tasks[MAX_TRACKED];
    task_history_t history[MAX_TRACKED];
} *tracker;

static void sample_tasks(unsigned now,memory_t *out)
{
    heap_all_tasks_stat_t data={.task_count=MAX_TRACKED,.stat_arr=tracker->tasks};
    if (heap_caps_get_all_task_stat(&data)!=ESP_OK) return;
    for (unsigned i=0;i<data.task_count;i++) {
        task_stat_t *t=&data.stat_arr[i];
        if (!t->is_alive || !t->handle || !t->name[0]) continue;
        task_history_t *h=NULL;
        for (unsigned j=0;j<MAX_TRACKED;j++) {
            task_history_t *slot=tracker->history+j;
            if (!slot->handle) h=slot;
            if (slot->handle==t->handle) { h=slot;break; }
        }
        if (!h) continue;
        if (h->handle!=t->handle || strncmp(h->name,t->name,sizeof(h->name))) {
            *h=(task_history_t){.handle=t->handle};
            memcpy(h->name,t->name,sizeof(h->name));
        }
        h->seen=true;
        rb32_observe(&h->growth,now,t->overall_current_usage);
        unsigned growth=rb32_growth(&h->growth);
        if (!growth) continue;
        suspect_t candidate={.growth=growth,.seconds=now-h->growth.points[0].sec};
        snprintf(candidate.name,sizeof(candidate.name),"%.15s",t->name);
        for (unsigned j=0;j<3;j++) {
            if (candidate.growth<=out->suspects[j].growth) continue;
            suspect_t dropped=out->suspects[j];
            out->suspects[j]=candidate;
            candidate=dropped;
        }
    }
    for (unsigned i=0;i<MAX_TRACKED;i++) {
        task_history_t *h=tracker->history+i;
        if (!h->seen) h->handle=NULL;
        h->seen=false;
    }
}
#endif

static bool valid(const guard_config_t *cfg)
{
    if (cfg->version!=1 || cfg->power>1 || !cfg->generation ||
        !memchr(cfg->host,0,sizeof(cfg->host)) || !memchr(cfg->token,0,sizeof(cfg->token))) return false;
    if (!cfg->host[0]) return !cfg->token[0];
    size_t n=strspn(cfg->token,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
    return rb32_hostname(cfg->host) && n>=24 && !cfg->token[n];
}

static uint32_t checksum(const report_t *r)
{
    uint32_t value=0x52333244;
    const uint8_t *bytes=(const uint8_t *)r;
    for (unsigned i=0;i<sizeof(*r);i++) value=value*33+bytes[i];
    return value;
}

void rb32_guard_init(void)
{
    if (rb27_safe_mode() || rb27_mini()) return;
#if CONFIG_HEAP_TASK_TRACKING
    tracker=heap_caps_calloc(1,sizeof(*tracker),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    tracking=tracker!=NULL;
#endif
    // Dedicated key outside configuration export and rollback archives.
    // A factory reset already erases this namespace.
    nvs_handle_t h;
    if (nvs_open("rb_health",NVS_READONLY,&h)==ESP_OK) {
        size_t n=sizeof(config);
        if (nvs_get_blob(h,"guard1",&config,&n)!=ESP_OK || n!=sizeof(config) || !valid(&config))
            config=(guard_config_t){0};
        nvs_close(h);
    }
    unsigned cause=esp_reset_reason();
    if (config.host[0]) {
        delivery=RB32_REPORT_IDLE;
        rb31_snap_t prior=rb31_previous();
        if (cause==ESP_RST_SW && pending_reset.generation==config.generation &&
            pending_reset.check==checksum(&pending_reset.report) &&
            (pending_reset.report.reason==RB32_AP || pending_reset.report.reason==RB32_WATCHDOG)) {
            report=pending_reset.report;
            delivery=RB32_PENDING;
        } else if (prior.sec && (cause==ESP_RST_PANIC || cause==ESP_RST_INT_WDT ||
                   cause==ESP_RST_TASK_WDT || cause==ESP_RST_WDT || cause==ESP_RST_BROWNOUT)) {
            report=(report_t){.stats=prior,.reset=cause,.estimate.eta=-1,
                .reason=cause==ESP_RST_PANIC ? RB32_PANIC : RB32_RESET};
            delivery=RB32_PENDING;
        }
    }
    pending_reset.generation=0; // one handoff only
    initialized=true;
}

bool rb32_power_enabled(void)
{
    return config.power && rb27_modem_power_available() && !changed;
}

esp_err_t rb32_guard_save(const cJSON *in)
{
    const cJSON *power=cJSON_GetObjectItemCaseSensitive(in,"autoPower");
    const cJSON *host=cJSON_GetObjectItemCaseSensitive(in,"reportHost");
    const cJSON *token=cJSON_GetObjectItemCaseSensitive(in,"reportToken");
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirmed")) || !cJSON_IsBool(power) ||
        (host && (!cJSON_IsString(host) || strlen(host->valuestring)>96)) ||
        (token && (!host || !cJSON_IsString(token) || strlen(token->valuestring)>96)))
        return ESP_ERR_INVALID_ARG;
    if (changed || rb_trial_pending() || !is_web_password_set() ||
        (cJSON_IsTrue(power) && !config.power && (!usb_modem_has_at() || !rb27_modem_power_available())))
        return ESP_ERR_INVALID_STATE;
    guard_config_t next={.version=1,.power=cJSON_IsTrue(power),.generation=esp_random()|1u};
    const char *name=host ? host->valuestring : config.host;
    strcpy(next.host,name);
    if (token) strcpy(next.token,token->valuestring);
    else if (!strcmp(name,config.host)) strcpy(next.token,config.token);
    esp_err_t result=ESP_ERR_INVALID_ARG;
    if (valid(&next)) {
        nvs_handle_t h;
        result=nvs_open("rb_health",NVS_READWRITE,&h);
        if (result==ESP_OK) {
            result=nvs_set_blob(h,"guard1",&next,sizeof(next));
            if (result==ESP_OK) result=nvs_commit(h);
            nvs_close(h);
        }
    }
    mbedtls_platform_zeroize(&next,sizeof(next));
    if (result==ESP_OK) {
        changed=true;
        rb27_request_reboot();
    }
    return result;
}

void rb32_usb_check(bool up)
{
    modem27_radio_t r;
    rb32_poll_t poll={0};
    if (usb_modem_radio(&r))
        poll=(rb32_poll_t){r.session,r.sample,r.silent,up,
            up && r.sim==SIM_READY && r.registration==1};
    bool enabled=rb32_power_enabled();
    bool allowed=enabled && !rb_trial_pending() && !router_guest_active() &&
        !rb27_modem_busy() && !rb27_mobile_blocked() && rb30_ota_power_ok();
    unsigned now=seconds();
    portENTER_CRITICAL(&lock);
    bool cycle=rb32_usb_observe(&usb,now,poll,enabled,allowed);
    portEXIT_CRITICAL(&lock);
    if (!cycle) return;
    // A private command can acquire the port between observations.
    // The driver also verifies the session under its own operation lock.
    bool ok=rb32_power_enabled() && !rb_trial_pending() && !rb27_modem_busy() &&
        !rb27_mobile_blocked() && rb30_ota_power_ok() &&
        usb_modem_recover(poll.session,poll.sample)==ESP_OK;
    portENTER_CRITICAL(&lock);
    power_error=!ok;
    if (!ok) usb.state=RB32_BLOCKED;
    portEXIT_CRITICAL(&lock);
    rb27_record_notice(ok ? "Unresponsive USB modem: power cycle requested" :
                            "USB modem power recovery blocked or failed");
}

static void stage(unsigned reason)
{
    if (!config.host[0] || changed) return;
    unsigned reset=esp_reset_reason();
    portENTER_CRITICAL(&lock);
    if (current.sec && (delivery!=RB32_PENDING || reason==RB32_AP || reason==RB32_WATCHDOG)) {
        report=(report_t){current,memory.estimate,usb.failures,usb.cycles,reset,reason};
        delivery=RB32_PENDING;
        attempts=retry=0;
        ++serial;
        if (reason==RB32_AP || reason==RB32_WATCHDOG) {
            pending_reset.report=report;
            pending_reset.check=checksum(&report);
            pending_reset.generation=config.generation;
        }
    }
    portEXIT_CRITICAL(&lock);
    rb_online_wake();
}

void rb32_emergency(bool ap) { stage(ap ? RB32_AP : RB32_WATCHDOG); }

void rb32_guard_sample(unsigned sec,unsigned bytes)
{
    static rb32_window_t window;
    rb32_observe(&window,sec,bytes);
    memory_t out={.count=window.n,.estimate=rb32_forecast(&window)};
#if CONFIG_HEAP_TASK_TRACKING
    if (tracking) sample_tasks(sec,&out);
#endif
    portENTER_CRITICAL(&lock);
    memory=out;
    portEXIT_CRITICAL(&lock);
}

// Independent of the WAN task so a stalled monitor can still be reported.
void rb32_capture(rb31_snap_t s)
{
    static unsigned last_warning;
    static bool warning;
    if (!initialized) return;
    portENTER_CRITICAL(&lock);
    current=s;
    rb32_estimate_t estimate=memory.estimate;
    portEXIT_CRITICAL(&lock);
    // Slow declines may cross the TLS budget long before the reserve.
    bool pressure=rb30_light() || (estimate.eta>=0 && estimate.eta<=3600) ||
                  (estimate.rate && s.heap<=64*1024);
    bool active=pressure || s.stalled;
    if (active && !warning && (!last_warning || s.sec-last_warning>=900)) {
        last_warning=s.sec;
        stage(pressure ? RB32_RAM : RB32_STALL);
    }
    warning=active;
}

bool rb32_report_due(void)
{
    if (!config.host[0] || changed) return false;
    unsigned now=seconds();
    portENTER_CRITICAL(&lock);
    bool due=delivery==RB32_PENDING && (!retry || (int32_t)(now-retry)>=0);
    bool emergency=report.reason==RB32_AP;
    portEXIT_CRITICAL(&lock);
    return due && (!rb_trial_pending() || (emergency && rb27_restart_pending())) && !router_guest_active() &&
        !rb30_light() && rb27_dns_allowed() && rb_internet_ready() &&
        time(NULL)>=1704067200 && is_web_password_set();
}

static bool send_report(const report_t *r)
{
    char body[384],auth[104];
    int length=snprintf(body,sizeof(body),
        "{\"schema\":1,\"reason\":\"%s\",\"uptime\":%u,\"heap\":%u,\"largest\":%u,"
        "\"stalled\":%u,\"txErrors\":%u,\"lossPerHour\":%u,\"eta\":%d,"
        "\"usbFailures\":%u,\"cycles\":%u,\"reset\":%u}",
        reasons[r->reason],(unsigned)r->stats.sec,(unsigned)r->stats.heap,(unsigned)r->stats.largest,
        (unsigned)r->stats.stalled,(unsigned)r->stats.tx_errors,r->estimate.rate,r->estimate.eta,
        r->failures,r->cycles,r->reset);
    if (length<0 || (size_t)length>=sizeof(body)) return false;
    esp_http_client_config_t cfg={
        .host=config.host,.path="/v1/diagnostics",.transport_type=HTTP_TRANSPORT_OVER_SSL,
        .method=HTTP_METHOD_POST,.timeout_ms=3000,.disable_auto_redirect=true,
        .crt_bundle_attach=esp_crt_bundle_attach,.buffer_size=512,.buffer_size_tx=512
    };
    esp_http_client_handle_t h=esp_http_client_init(&cfg);
    if (!h) return false;
    snprintf(auth,sizeof(auth),"Bearer %s",config.token);
    bool ok=esp_http_client_set_header(h,"Authorization",auth)==ESP_OK &&
        esp_http_client_set_header(h,"Content-Type","application/json")==ESP_OK &&
        esp_http_client_open(h,length)==ESP_OK &&
        esp_http_client_write(h,body,length)==length &&
        esp_http_client_fetch_headers(h)>=0 && esp_http_client_get_status_code(h)==200;
    esp_http_client_cleanup(h);
    mbedtls_platform_zeroize(auth,sizeof(auth));
    return ok;
}

void rb32_deliver(void)
{
    if (!rb32_report_due()) return;
    // This profile uses internal TLS buffers (16 KiB in, 4 KiB out).
    // Check after releasing the bot connection, keeping headroom for the
    // handshake and router. Deferrals do not consume a network retry.
    unsigned caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    if (heap_caps_get_free_size(caps)<48*1024 || heap_caps_get_largest_free_block(caps)<20*1024) {
        unsigned next=seconds()+60;
        portENTER_CRITICAL(&lock);
        retry=next;
        portEXIT_CRITICAL(&lock);
        return;
    }
    portENTER_CRITICAL(&lock);
    report_t copy=report;
    unsigned ticket=serial;
    portEXIT_CRITICAL(&lock);
    bool sent=send_report(&copy);
    unsigned now=seconds();
    portENTER_CRITICAL(&lock);
    if (serial==ticket) {
        if (sent) {
            delivery=RB32_SENT;
            pending_reset.generation=0;
        } else if (++attempts>=3) delivery=RB32_FAILED;
        else retry=now+60*attempts;
    }
    portEXIT_CRITICAL(&lock);
}

void rb32_guard_status(cJSON *health)
{
    static const char *const states[]={"idle","ok","suspect","hung","blocked","cooldown",
                                       "exhausted","recovering"};
    static const char *const deliveries[]={"disabled","idle","pending","sent","failed"};
    if (!initialized) return;
    cJSON *g=cJSON_AddObjectToObject(health,"guard");
    if (!g) return;
    portENTER_CRITICAL(&lock);
    memory_t m=memory;
    rb32_usb_t u=usb;
    bool error=power_error;
    unsigned state=delivery,reason=report.reason;
    portEXIT_CRITICAL(&lock);
    unsigned now=seconds();
    cJSON_AddBoolToObject(g,"autoPower",config.power);
    cJSON_AddBoolToObject(g,"powerAvailable",usb_modem_has_at() && rb27_modem_power_available());
    cJSON_AddStringToObject(g,"usbState",states[u.state]);
    cJSON_AddNumberToObject(g,"usbFailures",u.failures);
    cJSON_AddNumberToObject(g,"cycles",u.cycles);
    cJSON_AddNumberToObject(g,"usbWait",u.next>now ? u.next-now : 0);
    cJSON_AddBoolToObject(g,"powerError",error);
    cJSON_AddNumberToObject(g,"samples",m.count);
    cJSON_AddNumberToObject(g,"lossPerHour",m.estimate.rate);
    cJSON_AddNumberToObject(g,"eta",m.estimate.eta);
    cJSON_AddBoolToObject(g,"tracking",tracking);
    cJSON *list=cJSON_AddArrayToObject(g,"suspects");
    for (unsigned i=0;list && i<3 && m.suspects[i].growth;i++) {
        cJSON *item=cJSON_CreateObject();
        if (!item) break;
        cJSON_AddItemToArray(list,item);
        cJSON_AddStringToObject(item,"task",m.suspects[i].name);
        cJSON_AddNumberToObject(item,"growth",m.suspects[i].growth);
        cJSON_AddNumberToObject(item,"seconds",m.suspects[i].seconds);
    }
    cJSON_AddStringToObject(g,"reportHost",config.host);
    cJSON_AddStringToObject(g,"delivery",deliveries[state]);
    cJSON_AddStringToObject(g,"reason",reasons[reason]);
}
