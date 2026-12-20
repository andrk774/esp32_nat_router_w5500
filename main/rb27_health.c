#include <stdatomic.h>
#include <time.h>
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_ota_ops.h"
#include "esp_image_format.h"
#include "esp_vfs_fat.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "lwip/stats.h"
#include "lwip/lwip_napt.h"
#include "nvs.h"
#include "recovery.h"
#include "rb29_health.h"
#include "rb31_diag.h"
#include "rb32_guard.h"

typedef struct { char ip[2][16]; } probes_t;
typedef struct { unsigned boots,crashes,reset[8],run,duration,elapsed,low,peak,offline; } log_t;
static probes_t probes={{"1.1.1.1","8.8.8.8"}};
static log_t history;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static atomic_bool ready,history_error;
static unsigned nat_count,heap_free,heap_min,previous_restarts;
static bool suspected,integrity;
static int trend;
static uint32_t app_bytes,app_slot;
static rb29_window_t window;
static atomic_int requested;
static atomic_uint failback_minutes=3;

unsigned rb30_failback_minutes(void) { return atomic_load(&failback_minutes); }

static void persist(log_t *entry)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open("rb_health",NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_blob(h,"history",entry,sizeof(*entry));
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    history_error=err!=ESP_OK;
}

void rb29_health_reset(void)
{
    atomic_store(&ready,false);
    nvs_handle_t h;
    if (nvs_open("rb_health",NVS_READWRITE,&h)==ESP_OK) {
        nvs_erase_all(h); nvs_commit(h); nvs_close(h);
    }
}

uint32_t rb29_endpoint(unsigned slot)
{
    if (slot>1) return 0;
    if (!ready) return inet_addr(slot?"8.8.8.8":"1.1.1.1");
    return inet_addr(probes.ip[slot]);
}

void rb27_health_init(void)
{
    probes_t p;
    bool valid_probes=rb27_load_record("x27_checks",&p,sizeof(p)) &&
        memchr(p.ip[0],0,16) && memchr(p.ip[1],0,16) &&
        rb29_target(p.ip[0]) && rb29_target(p.ip[1]) && strcmp(p.ip[0],p.ip[1]);
    if (valid_probes) probes=p;
    integrity=(valid_probes || rb28_record_absent("x27_checks")) && rb29_settings_valid();
    uint8_t minutes;
    if (rb27_load_record("x27_failback",&minutes,sizeof(minutes)) && minutes && minutes<=60)
        failback_minutes=minutes;
    else {
        failback_minutes=3;
        if (!rb28_record_absent("x27_failback")) integrity=false;
    }
    const esp_partition_t *running=esp_ota_get_running_partition();
    if (running) {
        esp_partition_pos_t pos={.offset=running->address,.size=running->size};
        esp_image_metadata_t meta={0};
        if (esp_image_get_metadata(&pos,&meta)==ESP_OK && meta.image_len<=pos.size) {
            app_bytes=meta.image_len;
            app_slot=pos.size;
        }
    }
    nvs_handle_t h;
    if (nvs_open("rb_health",NVS_READONLY,&h)==ESP_OK) {
        size_t n=sizeof(history);
        log_t copy;
        if (nvs_get_blob(h,"history",&copy,&n)==ESP_OK && n==sizeof(history)) history=copy;
        nvs_close(h);
    }
    unsigned reason=esp_reset_reason();
    memmove(history.reset+1,history.reset,7*sizeof(unsigned));
    history.reset[0]=reason;
    history.boots++;
    if (reason==ESP_RST_PANIC || reason==ESP_RST_TASK_WDT || reason==ESP_RST_INT_WDT ||
        reason==ESP_RST_WDT || reason==ESP_RST_BROWNOUT) history.crashes++;
    if (history.run==1) history.run=3; // interrupted by reboot
    persist(&history);
    ready=true;
}

static esp_err_t read_nat(void *dest)
{
#if LWIP_STATS
    struct stats_ip_napt data;
    ip_napt_get_stats(&data);
    *(unsigned*)dest=data.nr_active_tcp+data.nr_active_udp+data.nr_active_icmp;
#endif
    return ESP_OK;
}

void rb29_health_tick(void)
{
    if (!ready) return;
    static unsigned sampled,next,checkpoint,started;
    static bool high;
    unsigned now=esp_timer_get_time()/1000000;
    unsigned free_bytes=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    unsigned minimum=heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    unsigned used=nat_count;
    if (now>=next) {
        next=now+10;
        esp_netif_tcpip_exec(read_nat,&used);
        if (!high && used*100u>=85*IP_NAPT_MAX) rb27_record_notice("NAT table above 85%");
        high=used*100u>=85*IP_NAPT_MAX;
    }
    int request=atomic_exchange(&requested,0);
    bool log=request!=0,online=rb_internet_ready(),leak=false;
    bool sample=now>=sampled;
    unsigned restarts=rb29_dns_restarts();
    if (restarts!=previous_restarts) {
        previous_restarts=restarts;
        rb27_record_notice("DNS relay restarted");
    }
    portENTER_CRITICAL(&lock);
    heap_free=free_bytes;heap_min=minimum;nat_count=used;
    if (sample) {
        sampled=now+60;
        rb29_observe(&window,free_bytes);
        trend=window.values[window.n-1]-window.values[0];
        leak=!suspected && rb29_leak(&window);
        suspected=rb29_leak(&window);
    }
    if (request>0) {
        started=now;
        history.run=1; history.duration=request*3600;
        history.elapsed=history.offline=0; history.low=free_bytes; history.peak=used;
        checkpoint=now+900;
    } else if (request<0 && history.run==1) history.run=4;
    if (history.run==1) {
        if (free_bytes<history.low) history.low=free_bytes;
        if (used>history.peak) history.peak=used;
        if (!online) history.offline+=now-started-history.elapsed;
        history.elapsed=now-started;
        if (now>=checkpoint) { log=true; checkpoint=now+900; }
        if (history.elapsed>=history.duration) {history.run=2;log=true;}
    }
    log_t copy=history;
    portEXIT_CRITICAL(&lock);
#if CONFIG_ROUTER_UNIVERSAL
    if (sample) rb32_guard_sample(now,free_bytes);
#endif
    if (log) persist(&copy);
    if (leak) rb27_record_notice("Sustained internal RAM decline");
}

void rb31_health_status(cJSON *out, bool service)
{
    portENTER_CRITICAL(&lock);
    log_t h=history;
    unsigned nat=nat_count,available=heap_free,low=heap_min;
    int slope=trend;
    bool leak=suspected;
    portEXIT_CRITICAL(&lock);
    cJSON_AddBoolToObject(out,"integrity",integrity);
    cJSON_AddNumberToObject(out,"heapTrend",slope);
    cJSON_AddNumberToObject(out,"heapFree",available);
    cJSON_AddNumberToObject(out,"heapMin",low);
    cJSON_AddNumberToObject(out,"natUsed",nat);
    cJSON_AddNumberToObject(out,"natCapacity",IP_NAPT_MAX);
    cJSON_AddNumberToObject(out,"crashes",h.crashes);
    cJSON_AddNumberToObject(out,"boots",h.boots);
    cJSON *reasons=cJSON_AddArrayToObject(out,"resets");
    for (unsigned i=0;reasons && i<8 && i<h.boots;i++) cJSON_AddItemToArray(reasons,cJSON_CreateNumber(h.reset[i]));
    rb29_wan_status(out,service);
    if (service) return;
    cJSON_AddBoolToObject(out,"historyError",history_error);
    cJSON_AddBoolToObject(out,"suspected",leak);
    cJSON_AddNumberToObject(out,"largest",heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(out,"psramFree",heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddNumberToObject(out,"psramSize",esp_psram_get_size());
    if (app_slot) {
        cJSON_AddNumberToObject(out,"appBytes",app_bytes);
        cJSON_AddNumberToObject(out,"appSlot",app_slot);
    }
    uint64_t total,free_bytes;
    if (esp_vfs_fat_info("/data",&total,&free_bytes)==ESP_OK) {
        cJSON_AddNumberToObject(out,"diskFree",free_bytes);
        cJSON_AddNumberToObject(out,"diskSize",total);
    }
    nvs_stats_t nvs;
    if (nvs_get_stats(NULL,&nvs)==ESP_OK) {
        cJSON_AddNumberToObject(out,"nvsFree",nvs.free_entries);
        cJSON_AddNumberToObject(out,"nvsSize",nvs.total_entries);
    }
    cJSON_AddNumberToObject(out,"dnsRestarts",rb29_dns_restarts());
    cJSON_AddNumberToObject(out,"test",h.run);
    cJSON_AddNumberToObject(out,"duration",h.duration);
    cJSON_AddNumberToObject(out,"elapsed",h.elapsed);
    cJSON_AddNumberToObject(out,"low",h.low);
    cJSON_AddNumberToObject(out,"peak",h.peak);
    cJSON_AddNumberToObject(out,"offline",h.offline);
    cJSON_AddStringToObject(out,"primary",probes.ip[0]);
    cJSON_AddStringToObject(out,"secondary",probes.ip[1]);
    cJSON_AddNumberToObject(out,"failbackMinutes",rb30_failback_minutes());
    rb31_diagnostics(out);
#if CONFIG_ROUTER_UNIVERSAL
    rb32_guard_status(out);
#endif
}

void rb27_health_status(cJSON *out) { rb31_health_status(out,false); }

esp_err_t rb27_health_action(const char *op,const cJSON *in,cJSON *out)
{
    if (!ready || rb27_safe_mode()) return ESP_ERR_INVALID_STATE;
#if CONFIG_ROUTER_UNIVERSAL
    if (!strcmp(op,"guard")) return rb27_mini() ? ESP_ERR_INVALID_STATE : rb32_guard_save(in);
#endif
    if (!strcmp(op,"monitor")) return rb27_mini() ? ESP_ERR_INVALID_STATE : rb31_configure(in);
    if (!strcmp(op,"reopen")) return rb31_reopen(in);
    if (!strcmp(op,"dns")) return rb29_reopen_dns() ? ESP_OK : ESP_ERR_INVALID_STATE;
    if (!strcmp(op,"failback")) {
        const cJSON *m=cJSON_GetObjectItemCaseSensitive(in,"minutes");
        if (!cJSON_IsNumber(m) || m->valuedouble!=m->valueint || m->valueint<1 || m->valueint>60)
            return ESP_ERR_INVALID_ARG;
        uint8_t minutes=m->valueint;
        return rb27_save_record("x27_failback",&minutes,sizeof(minutes));
    }
    if (!strcmp(op,"endpoints")) {
        const char *a=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"primary"));
        const char *b=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"secondary"));
        if (!a || !b || !rb29_target(a) || !rb29_target(b) || !strcmp(a,b)) return ESP_ERR_INVALID_ARG;
        probes_t p={0};
        strcpy(p.ip[0],a);strcpy(p.ip[1],b);
        return rb27_save_record("x27_checks",&p,sizeof(p));
    }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirmed"))) return ESP_ERR_INVALID_ARG;
    if (!strcmp(op,"speed") || !strcmp(op,"upload") || !strcmp(op,"mtu") || !strcmp(op,"portal")) {
        const cJSON *i=cJSON_GetObjectItemCaseSensitive(in,"slot");
        if (!cJSON_IsNumber(i) || !(i->valuedouble==0 || i->valuedouble==1)) return ESP_ERR_INVALID_ARG;
        if (!strcmp(op,"speed")) return rb29_speed(i->valueint);
        unsigned test=!strcmp(op,"upload") ? RB30_UPLOAD : !strcmp(op,"mtu") ? RB30_MTU : RB30_PORTAL;
        return rb30_wan_test(i->valueint,test);
    }
    if (!strcmp(op,"test")) {
        const cJSON *i=cJSON_GetObjectItemCaseSensitive(in,"hours");
        if (!cJSON_IsNumber(i) || !(i->valuedouble==0 || i->valuedouble==24 ||
            i->valuedouble==48 || i->valuedouble==72)) return ESP_ERR_INVALID_ARG;
        portENTER_CRITICAL(&lock);
        bool running=history.run==1;
        portEXIT_CRITICAL(&lock);
        if (running==(i->valueint!=0)) return ESP_ERR_INVALID_STATE;
        int zero=0;
        if (atomic_compare_exchange_strong(&requested,&zero,i->valueint?i->valueint:-1)) return ESP_OK;
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_ERR_INVALID_ARG;
}
