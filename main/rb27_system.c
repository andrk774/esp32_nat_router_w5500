#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rb27.h"
#include "rb27_rules.h"
#include "router_runtime.h"
#include "policy_core.h"

enum { HOME, TRAVEL, INDUSTRIAL, MINI };
typedef struct {
    uint8_t version, preset, cap, notify, priority[6], pad[2];
    uint32_t rate;
} system_cfg_t;

static system_cfg_t cfg={.version=1};
static atomic_bool blocked, bypass;
static atomic_int month;
static atomic_int speed; // kbit/s, -1 busy, -2 failed
static portMUX_TYPE data_lock=portMUX_INITIALIZER_UNLOCKED;
typedef struct { uint8_t mac[6]; bool joined; uint32_t sec; } event_t;
static event_t events[32];
static uint32_t pos;
static struct { int8_t dbm; uint32_t slot; } samples[96];

bool rb27_mini(void) { return cfg.preset==MINI; }
bool rb27_industrial(void) { return cfg.preset==INDUSTRIAL; }
bool rb27_travel(void) { return cfg.preset==TRAVEL; }
bool rb27_mobile_blocked(void) { return atomic_load(&blocked) && !atomic_load(&bypass); }
void rb27_mobile_override(bool enabled) { atomic_store(&bypass,enabled && atomic_load(&blocked)); }
void rb27_traffic(int current, uint64_t bytes)
{
    if (!current) current=-1;
    if (atomic_exchange(&month,current)!=current) atomic_store(&bypass,false);
    atomic_store(&blocked,limit_reached(cfg.cap,rb_mobile_limit_mib(),bytes));
}

void rb27_system_init(void)
{
    system_cfg_t saved={0};
    if (rb27_load_record("x27_system",&saved,sizeof(saved)) && saved.version==1 &&
        saved.preset<=MINI && saved.cap<=1 && saved.notify<=1 &&
        saved.rate<=POLICY_MAX_RATE && (!saved.rate || policy_valid_mac(saved.priority)))
        cfg=saved;
}
bool rb27_priority_enabled(void) { return cfg.rate!=0; }

uint32_t rb27_background_rate(const uint8_t mac[6], bool *priority)
{
    *priority = cfg.rate && !memcmp(cfg.priority,mac,6);
    return cfg.rate;
}

static void mac_text(char value[18],const uint8_t m[6])
{
    snprintf(value,18,"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);
}

void rb27_client_event(const uint8_t mac[6],bool joined)
{
    if (rb27_mini() || rb27_safe_mode() || router_guest_active()) return;
    bool unseen=true;
    event_t e={.joined=joined,.sec=esp_timer_get_time()/1000000};
    memcpy(e.mac,mac,6);
    portENTER_CRITICAL(&data_lock);
    for (unsigned i=0;i<32;i++) if (!memcmp(events[i].mac,mac,6)) unseen=false;
    events[pos++%32]=e;
    portEXIT_CRITICAL(&data_lock);
    if (joined && unseen && cfg.notify) {
        char value[18],msg[96];
        mac_text(value,mac);
        snprintf(msg,sizeof(msg),"RouterBox · Новое устройство Wi-Fi %s",value);
        rb_notice(msg);
    }
}

void rb27_tick(int rssi)
{
    if (rssi>=0 || rssi < -127 || rb27_mini()) return;
    uint32_t slot=esp_timer_get_time()/900000000;
    portENTER_CRITICAL(&data_lock);
    samples[slot%96].slot=slot;
    samples[slot%96].dbm=rssi;
    portEXIT_CRITICAL(&data_lock);
}

static void speed_test(void *arg)
{
    esp_http_client_config_t config={
        .url="https://speed.cloudflare.com/__down?bytes=524288",
        .timeout_ms=8000,.crt_bundle_attach=esp_crt_bundle_attach,
        .disable_auto_redirect=true,
    };
    esp_http_client_handle_t client=esp_http_client_init(&config);
    int result=-2;
    if (client) {
        int64_t deadline=esp_timer_get_time()+30000000;
        if (esp_http_client_open(client,0)==ESP_OK && esp_http_client_fetch_headers(client)>=0 &&
            esp_http_client_get_status_code(client)==200) {
            int total=0;
            char block[1024];
            int64_t start=esp_timer_get_time();
            while (total<524288 && esp_timer_get_time()<deadline && !rb_trial_pending() &&
                   rb27_outbound_allowed()) {
                int left=524288-total;
                int n=esp_http_client_read(client,block,left<1024 ? left : 1024);
                if (n<=0) break;
                total+=n;
            }
            int64_t elapsed=esp_timer_get_time()-start;
            if (total==524288 && elapsed>0) {
                int64_t rate=8000LL*total/elapsed;
                if (rate>0 && rate<=INT32_MAX) result=(int)rate;
            }
        }
        esp_http_client_cleanup(client);
    }
    atomic_store(&speed,result);
    vTaskDelete(NULL);
}

void rb27_system_status(cJSON *out)
{
    cJSON_AddBoolToObject(out,"safe",rb27_safe_mode());
    cJSON_AddNumberToObject(out,"preset",cfg.preset);
    cJSON_AddNumberToObject(out,"reset",esp_reset_reason());
    cJSON_AddNumberToObject(out,"freeHeap",esp_get_free_heap_size());
    cJSON_AddNumberToObject(out,"minHeap",esp_get_minimum_free_heap_size());
    cJSON_AddNumberToObject(out,"speed",atomic_load(&speed));
    cJSON_AddBoolToObject(out,"blocked",rb27_mobile_blocked());
    cJSON_AddBoolToObject(out,"override",atomic_load(&bypass));
    cJSON_AddBoolToObject(out,"cap",cfg.cap);
    cJSON_AddBoolToObject(out,"notify",cfg.notify);
    cJSON_AddNumberToObject(out,"preference",rb27_preference());
    char value[18]="";
    if (cfg.rate) mac_text(value,cfg.priority);
    cJSON_AddStringToObject(out,"priority",value);
    cJSON_AddNumberToObject(out,"rate",cfg.rate);
    uint32_t sec=esp_timer_get_time()/1000000;
    event_t copy[32];
    int signal[96];
    portENTER_CRITICAL(&data_lock);
    uint32_t count=pos;
    memcpy(copy,events,sizeof(copy));
    for (unsigned i=0;i<96;i++) {
        uint32_t slot=sec/900-95+i;
        signal[i]=samples[slot%96].slot==slot ? samples[slot%96].dbm : 0;
    }
    portEXIT_CRITICAL(&data_lock);
    cJSON *graph=cJSON_AddArrayToObject(out,"signal");
    if (graph) for (unsigned i=0;i<96;i++)
        cJSON_AddItemToArray(graph,signal[i]?cJSON_CreateNumber(signal[i]):cJSON_CreateNull());
    cJSON *log=cJSON_AddArrayToObject(out,"events");
    if (log) for (unsigned i=0;i<count && i<32;i++) {
        event_t *e=&copy[(count-i-1)%32];
        cJSON *row=cJSON_CreateObject();
        if (!row) break;
        cJSON_AddItemToArray(log,row);
        mac_text(value,e->mac);
        cJSON_AddStringToObject(row,"mac",value);
        cJSON_AddNumberToObject(row,"age",sec>=e->sec?sec-e->sec:0);
        cJSON_AddBoolToObject(row,"joined",e->joined);
    }
}

esp_err_t rb27_system_action(const char *op,const cJSON *in,cJSON *out)
{
    if (!strcmp(op,"restart")) {
        rb27_request_reboot();
        return ESP_OK;
    }
    if (!strcmp(op,"speed")) {
        if (!rb_internet_ready() || time(NULL)<1704067200 || atomic_load(&speed)==-1 ||
            !rb27_outbound_allowed()) return ESP_ERR_INVALID_STATE;
        atomic_store(&speed,-1);
        if (xTaskCreate(speed_test,"rb_speed",11264,NULL,2,NULL)!=pdPASS) {
            atomic_store(&speed,-2);
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }
    if (!strcmp(op,"switch") && router_profile.backup && !rb27_mobile_blocked()) {
        rb27_toggle_wan();
        return ESP_OK;
    }
    if (!strcmp(op,"auto")) { rb27_clear_preference(); return ESP_OK; }
    if (!strcmp(op,"allow") && atomic_load(&blocked)) {
        rb27_mobile_override(!atomic_load(&bypass));
        return ESP_OK;
    }
    if (strcmp(op,"save")) return ESP_ERR_INVALID_ARG;
    system_cfg_t next={.version=1};
    const cJSON *preset=cJSON_GetObjectItemCaseSensitive(in,"preset");
    const cJSON *cap=cJSON_GetObjectItemCaseSensitive(in,"cap");
    const cJSON *notify=cJSON_GetObjectItemCaseSensitive(in,"notify");
    const cJSON *rate=cJSON_GetObjectItemCaseSensitive(in,"rate");
    const char *mac=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"priority"));
    if (!cJSON_IsNumber(preset) || preset->valuedouble!=preset->valueint ||
        preset->valueint<0 || preset->valueint>MINI || !cJSON_IsBool(cap) || !cJSON_IsBool(notify) ||
        !cJSON_IsNumber(rate) || rate->valuedouble!=rate->valueint || rate->valueint<0 ||
        rate->valueint>POLICY_MAX_RATE || (rate->valueint && !policy_parse_mac(mac,next.priority)))
        return ESP_ERR_INVALID_ARG;
    next.preset=preset->valueint;
    next.cap=cJSON_IsTrue(cap);
    next.notify=cJSON_IsTrue(notify);
    next.rate=rate->valueint;
    return rb27_save_record("x27_system",&next,sizeof(next));
}
