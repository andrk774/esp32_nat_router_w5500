#include <stdatomic.h>
#include <math.h>
#include <stdlib.h>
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
#include "insight28.h"
#include "rb27_modem.h"
#include "esp_random.h"
#include "freertos/semphr.h"
#include "nvs.h"

enum { HOME, TRAVEL, INDUSTRIAL, MINI, CAR, DACHA };
typedef struct {
    uint8_t version, preset, cap, notify, priority[6], pad[2];
    uint32_t rate;
} system_cfg_t;

static system_cfg_t cfg={.version=1};
enum { QUOTA_OPEN, QUOTA_CAPPED, QUOTA_OVERRIDDEN };
static atomic_int quota;
static int billing_period; // only updated by the traffic monitor
static atomic_int speed; // kbit/s, -1 busy, -2 failed
static portMUX_TYPE data_lock=portMUX_INITIALIZER_UNLOCKED;
static client_book_t book;
static client_labels_t labels;
static bool book_dirty, resetting;
static atomic_bool book_error;
static StaticSemaphore_t labels_storage;
static SemaphoreHandle_t labels_mutex;
static uint32_t boot, sequence;
enum { NOTICES=12, TEMPS=60 };
typedef struct { uint32_t sec; char text[160]; } notice_t;
static notice_t notices[NOTICES];
static struct { uint32_t slot; int16_t tenths; bool valid; } temps[TEMPS];
static struct { int8_t dbm; uint32_t slot; } samples[96];

bool rb27_mini(void) { return cfg.preset==MINI; }
bool rb27_industrial(void) { return cfg.preset==INDUSTRIAL; }
bool rb27_car(void) { return cfg.preset==CAR; }
bool rb27_dacha(void) { return cfg.preset==DACHA; }
bool rb27_travel(void) { return cfg.preset==TRAVEL || rb27_car(); }
static bool quota_blocked(void) { return atomic_load(&quota)==QUOTA_CAPPED; }
bool rb27_mobile_blocked(void) { return rb27_roaming_blocked() || quota_blocked() || rb30_spend_blocked(); }
bool rb30_mobile_link_blocked(void) { return rb27_roaming_blocked() || quota_blocked() || rb30_spend_denied(); }
void rb27_mobile_override(bool enabled)
{
    if (enabled && (rb27_roaming_blocked() || rb30_spend_blocked())) return;
    int before=enabled ? QUOTA_CAPPED : QUOTA_OVERRIDDEN;
    atomic_compare_exchange_strong(&quota,&before,enabled ? QUOTA_OVERRIDDEN : QUOTA_CAPPED);
}
void rb27_traffic(int current, uint64_t bytes)
{
    if (!current) current=-1;
    const bool reached=limit_reached(cfg.cap,rb_mobile_limit_mib(),bytes);
    // Publish a new period in one step. A concurrent unlock cannot turn an
    // open period into an overridden one, even if it observed the old cap.
    if (current!=billing_period || !reached) {
        billing_period=current;
        atomic_store(&quota,reached ? QUOTA_CAPPED : QUOTA_OPEN);
    } else {
        int before=QUOTA_OPEN;
        atomic_compare_exchange_strong(&quota,&before,QUOTA_CAPPED);
    }
}

static esp_err_t write_stats(const char *key,const void *src,size_t size)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open("rb_stats",NVS_READWRITE,&h);
    if (err!=ESP_OK) return err;
    err=nvs_set_blob(h,key,src,size);
    if (err==ESP_OK) err=nvs_commit(h);
    nvs_close(h);
    return err;
}

static uint32_t utc(void)
{
    time_t t=time(NULL);
    return t>=CLIENT_EPOCH && t<=UINT32_MAX ? (uint32_t)t : 0;
}

// The telemetry mutex serializes checkpoint/reset. Keep flash I/O off the
// Wi-Fi event loop. Concurrent joins mark the next snapshot dirty again.
void rb27_history_checkpoint(void)
{
    uint32_t now=utc(),sec=esp_timer_get_time()/1000000;
    if (!now || resetting) return;
    portENTER_CRITICAL(&data_lock);
    book_dirty |= client_sync(&book,now,sec);
    bool pending=book_dirty;
    portEXIT_CRITICAL(&data_lock);
    if (!pending) return;
    client_book_t *snapshot=malloc(sizeof(*snapshot));
    if (!snapshot) { atomic_store(&book_error,true); return; }
    portENTER_CRITICAL(&data_lock);
    *snapshot=book;
    book_dirty=false;
    portEXIT_CRITICAL(&data_lock);
    bool failed=write_stats("joins1",snapshot,sizeof(*snapshot))!=ESP_OK;
    free(snapshot);
    atomic_store(&book_error,failed);
    if (failed) {
        portENTER_CRITICAL(&data_lock);
        book_dirty=true;
        portEXIT_CRITICAL(&data_lock);
    }
}

void rb27_history_reset(void)
{
    if (labels_mutex) xSemaphoreTake(labels_mutex,portMAX_DELAY);
    resetting=true;
    portENTER_CRITICAL(&data_lock);
    book=(client_book_t){0};
    labels=(client_labels_t){0};
    sequence=0;
    portEXIT_CRITICAL(&data_lock);
    if (labels_mutex) xSemaphoreGive(labels_mutex);
}

void rb27_system_init(void)
{
    labels_mutex=xSemaphoreCreateMutexStatic(&labels_storage);
    boot=esp_random();
    nvs_handle_t h;
    if (nvs_open("rb_stats",NVS_READONLY,&h)==ESP_OK) {
        size_t n=sizeof(book);
        if (nvs_get_blob(h,"joins1",&book,&n)!=ESP_OK || n!=sizeof(book) ||
            book.count>CLIENT_EVENTS) book=(client_book_t){0};
        for (unsigned i=0;i<book.count;i++)
            if (book.rows[i].time<CLIENT_EPOCH || !policy_valid_mac(book.rows[i].mac))
                book.count=0;
        n=sizeof(labels);
        if (nvs_get_blob(h,"labels1",&labels,&n)!=ESP_OK || n!=sizeof(labels))
            labels=(client_labels_t){0};
        for (unsigned i=0;i<CLIENT_LABELS;i++) {
            client_label_t *e=&labels.entries[i];
            if (!policy_valid_mac(e->mac) || e->icon>=CLIENT_ICONS ||
                !memchr(e->name,0,sizeof(e->name)) || !client_label_valid(e->name))
                *e=(client_label_t){0};
        }
        nvs_close(h);
    }
    system_cfg_t saved={0};
    if (rb27_load_record("x27_system",&saved,sizeof(saved)) && saved.version==1 &&
        saved.preset<=DACHA && saved.cap<=1 && saved.notify<=1 &&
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

void rb27_record_notice(const char *message)
{
    if (!message || !*message || rb27_mini() || rb27_safe_mode() || router_guest_active()) return;
    notice_t entry={.sec=esp_timer_get_time()/1000000};
    if (strlen(message)>=sizeof(entry.text)) return;
    strcpy(entry.text,message);
    portENTER_CRITICAL(&data_lock);
    notices[sequence++%NOTICES]=entry;
    portEXIT_CRITICAL(&data_lock);
}

void rb27_client_event(const uint8_t mac[6],bool joined)
{
    if (rb27_mini() || rb27_safe_mode() || router_guest_active() || !policy_valid_mac(mac)) return;
    uint32_t now=utc(),sec=esp_timer_get_time()/1000000;
    portENTER_CRITICAL(&data_lock);
    bool alert=client_append(&book,mac,joined,client_known(&labels,mac),now,sec);
    book_dirty=true;
    portEXIT_CRITICAL(&data_lock);
    if (alert) {
        char value[18],msg[112];
        mac_text(value,mac);
        snprintf(msg,sizeof(msg),"RouterBox · Неизвестное устройство Wi-Fi %s",value);
        if (cfg.notify) rb_notice(msg);
        else rb27_record_notice(msg);
    }
}

void rb27_temperature(float celsius,bool valid)
{
    uint32_t slot=esp_timer_get_time()/5000000;
    unsigned i=slot%TEMPS;
    valid=valid && isfinite(celsius) && celsius>=-50 && celsius<=150;
    int16_t value=valid ? (int16_t)lroundf(celsius*10) : 0;
    portENTER_CRITICAL(&data_lock);
    temps[i].slot=slot;
    temps[i].tenths=value;
    temps[i].valid=valid;
    portEXIT_CRITICAL(&data_lock);
}

// Included in password-protected status. Only copy values under the spinlock.
void rb27_dashboard(cJSON *root)
{
    uint32_t sec=esp_timer_get_time()/1000000;
    cJSON *graph=cJSON_AddArrayToObject(root,"temperatures");
    if (graph) for (unsigned i=0;i<TEMPS;i++) {
        uint32_t slot=sec/5-(TEMPS-1-i);
        unsigned j=slot%TEMPS;
        portENTER_CRITICAL(&data_lock);
        bool valid=temps[j].valid && temps[j].slot==slot;
        int value=temps[j].tenths;
        portEXIT_CRITICAL(&data_lock);
        cJSON_AddItemToArray(graph,valid ? cJSON_CreateNumber(value/10.0) : cJSON_CreateNull());
    }
    if (router_guest_active()) return;
    cJSON *list=cJSON_AddArrayToObject(root,"devices");
    if (list) for (unsigned i=0;i<CLIENT_LABELS;i++) {
        portENTER_CRITICAL(&data_lock);
        client_label_t e=labels.entries[i];
        portEXIT_CRITICAL(&data_lock);
        if (!policy_valid_mac(e.mac)) continue;
        cJSON *item=cJSON_CreateObject();
        if (!item) break;
        cJSON_AddItemToArray(list,item);
        char mac[18];
        mac_text(mac,e.mac);
        cJSON_AddStringToObject(item,"mac",mac);
        cJSON_AddStringToObject(item,"name",e.name);
        cJSON_AddNumberToObject(item,"icon",e.icon);
    }
    portENTER_CRITICAL(&data_lock);
    uint32_t count=sequence;
    portEXIT_CRITICAL(&data_lock);
    cJSON_AddNumberToObject(root,"noticeBoot",boot);
    cJSON *log=cJSON_AddArrayToObject(root,"notices");
    if (log) for (unsigned i=0;i<count && i<NOTICES;i++) {
        portENTER_CRITICAL(&data_lock);
        notice_t e=notices[(count-i-1)%NOTICES];
        bool overwritten=sequence-count+i>=NOTICES;
        portEXIT_CRITICAL(&data_lock);
        if (overwritten) break;
        cJSON *row=cJSON_CreateObject();
        if (!row) break;
        cJSON_AddItemToArray(log,row);
        cJSON_AddNumberToObject(row,"id",count-i);
        cJSON_AddNumberToObject(row,"age",sec>=e.sec?sec-e.sec:0);
        cJSON_AddStringToObject(row,"text",e.text);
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
    esp_http_client_handle_t client=rb30_light()?NULL:esp_http_client_init(&config);
    int result=-2;
    if (client) {
        int64_t deadline=esp_timer_get_time()+30000000;
        if (esp_http_client_open(client,0)==ESP_OK && esp_http_client_fetch_headers(client)>=0 &&
            esp_http_client_get_status_code(client)==200) {
            int total=0;
            char block[1024];
            int64_t start=esp_timer_get_time();
            while (total<524288 && esp_timer_get_time()<deadline && !rb30_light() && !rb_trial_pending() &&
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
    int current_quota=atomic_load(&quota);
    cJSON_AddBoolToObject(out,"blocked",current_quota==QUOTA_CAPPED);
    cJSON_AddBoolToObject(out,"override",current_quota==QUOTA_OVERRIDDEN);
    cJSON_AddBoolToObject(out,"cap",cfg.cap);
    cJSON_AddBoolToObject(out,"notify",cfg.notify);
    cJSON_AddNumberToObject(out,"preference",rb27_preference());
    char value[18]="";
    if (cfg.rate) mac_text(value,cfg.priority);
    cJSON_AddStringToObject(out,"priority",value);
    cJSON_AddNumberToObject(out,"rate",cfg.rate);
    if (rb30_light()) {
        cJSON_AddArrayToObject(out,"signal");
        cJSON_AddArrayToObject(out,"history");
        return;
    }
    uint32_t sec=esp_timer_get_time()/1000000;
    client_book_t copy;
    int signal[96];
    portENTER_CRITICAL(&data_lock);
    copy=book;
    for (unsigned i=0;i<96;i++) {
        uint32_t slot=sec/900-95+i;
        signal[i]=samples[slot%96].slot==slot ? samples[slot%96].dbm : 0;
    }
    portEXIT_CRITICAL(&data_lock);
    cJSON *graph=cJSON_AddArrayToObject(out,"signal");
    if (graph) for (unsigned i=0;i<96;i++)
        cJSON_AddItemToArray(graph,signal[i]?cJSON_CreateNumber(signal[i]):cJSON_CreateNull());
    if (router_guest_active()) return;
    uint32_t now=utc();
    client_sync(&copy,now,sec);
    cJSON_AddBoolToObject(out,"historyError",atomic_load(&book_error));
    // One short string per record reduces heap pressure from cJSON nodes.
    // UTC seconds (or negative seconds ago before sync), event kind and MAC.
    cJSON *log=cJSON_AddArrayToObject(out,"history");
    if (log) for (unsigned i=copy.count;i>0;i--) {
        const client_event_t *e=&copy.rows[i-1];
        if (!now && e->time>=CLIENT_EPOCH) continue;
        char row[40];
        mac_text(value,e->mac);
        snprintf(row,sizeof(row),"%s%lu,%c,%s",now?"":"-",
                 (unsigned long)(now?e->time:sec-e->time),
                 e->alerted?'!':e->joined?'+':'-',value);
        cJSON_AddItemToArray(log,cJSON_CreateString(row));
    }
}

static esp_err_t label_action(const cJSON *in)
{
    const char *name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"name"));
    const char *address=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"mac"));
    const cJSON *icon=cJSON_GetObjectItemCaseSensitive(in,"icon");
    const cJSON *remove=cJSON_GetObjectItemCaseSensitive(in,"remove");
    uint8_t mac[6];
    if (!policy_parse_mac(address,mac) || !cJSON_IsNumber(icon) || icon->valuedouble!=icon->valueint ||
        !cJSON_IsBool(remove)) return ESP_ERR_INVALID_ARG;
    if (!labels_mutex || xSemaphoreTake(labels_mutex,pdMS_TO_TICKS(1000))!=pdTRUE)
        return ESP_ERR_INVALID_STATE;
    client_labels_t next=labels;
    esp_err_t err=ESP_ERR_INVALID_ARG;
    if (!resetting && client_set_label(&next,mac,name,icon->valueint,cJSON_IsTrue(remove))) {
        err=write_stats("labels1",&next,sizeof(next));
        if (err==ESP_OK) {
            portENTER_CRITICAL(&data_lock);
            labels=next;
            portEXIT_CRITICAL(&data_lock);
        }
    }
    xSemaphoreGive(labels_mutex);
    return err;
}

esp_err_t rb27_system_action(const char *op,const cJSON *in,cJSON *out)
{
    if (!strcmp(op,"label")) return label_action(in);
    if (!strcmp(op,"restart")) {
        rb27_request_reboot();
        return ESP_OK;
    }
    if (!strcmp(op,"speed")) {
        if (rb30_light() || !rb_internet_ready() || time(NULL)<1704067200 || atomic_load(&speed)==-1 ||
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
    if (!strcmp(op,"allow") || !strcmp(op,"allowOnce")) {
        int before=atomic_load(&quota);
        if (before==QUOTA_OPEN) return ESP_ERR_INVALID_STATE;
        // A retried companion command must never toggle the cutoff back on.
        bool enable=!strcmp(op,"allowOnce") || before==QUOTA_CAPPED;
        if (enable && (rb27_roaming_blocked() || rb30_spend_blocked())) return ESP_ERR_INVALID_STATE;
        if (!enable || before==QUOTA_CAPPED) rb27_mobile_override(enable);
        int target=enable ? QUOTA_OVERRIDDEN : QUOTA_CAPPED;
        return atomic_load(&quota)==target ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    if (strcmp(op,"save")) return ESP_ERR_INVALID_ARG;
    system_cfg_t next={.version=1};
    const cJSON *preset=cJSON_GetObjectItemCaseSensitive(in,"preset");
    const cJSON *cap=cJSON_GetObjectItemCaseSensitive(in,"cap");
    const cJSON *notify=cJSON_GetObjectItemCaseSensitive(in,"notify");
    const cJSON *rate=cJSON_GetObjectItemCaseSensitive(in,"rate");
    const char *mac=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"priority"));
    if (!cJSON_IsNumber(preset) || preset->valuedouble!=preset->valueint ||
        preset->valueint<0 || preset->valueint>DACHA || !cJSON_IsBool(cap) || !cJSON_IsBool(notify) ||
        !cJSON_IsNumber(rate) || rate->valuedouble!=rate->valueint || rate->valueint<0 ||
        rate->valueint>POLICY_MAX_RATE || (rate->valueint && !policy_parse_mac(mac,next.priority)))
        return ESP_ERR_INVALID_ARG;
    next.preset=preset->valueint;
    next.cap=cJSON_IsTrue(cap);
    next.notify=cJSON_IsTrue(notify);
    next.rate=rate->valueint;
    return rb27_save_record("x27_system",&next,sizeof(next));
}
