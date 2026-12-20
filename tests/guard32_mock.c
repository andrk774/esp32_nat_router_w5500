// Exercise the production state machine, NVS validation and bounded POST
// without contacting a router, touching GPIO, or using the network.
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include "rb31_diag.h"
#include "nvs.h"

#define NVS_READONLY 0
#define RTC_NOINIT_ATTR
#define ESP_ERR_INVALID_STATE 4
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(l) assert(!(*(l))++)
#define portEXIT_CRITICAL(l) assert(!(--*(l)))
#define mbedtls_platform_zeroize(p,n) memset(p,0,n)
#define configMAX_TASK_NAME_LEN 16
enum { ESP_RST_POWERON=1,ESP_RST_SW=3,ESP_RST_PANIC,ESP_RST_INT_WDT,ESP_RST_TASK_WDT,
       ESP_RST_WDT,ESP_RST_BROWNOUT=9,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,MALLOC_CAP_INTERNAL=4,
       HTTP_TRANSPORT_OVER_SSL=2,HTTP_METHOD_POST,esp_crt_bundle_attach };
static rb31_snap_t live={1,120000,44000,0,2},previous;
static unsigned cause=ESP_RST_POWERON,posts,status=200,reboots,cycles,notices;
static bool trial,stopped,small,admin=true,online=true,at,hook,can_power=true,restricted,busy;
static uint64_t esp_timer_get_time(void) { return live.sec*1000000ULL; }
static unsigned heap_caps_get_free_size(unsigned cap){assert(cap==6);return live.heap;}
static unsigned heap_caps_get_largest_free_block(unsigned cap){assert(cap==6);return live.largest;}
static unsigned esp_reset_reason(void) { return cause; }
static unsigned esp_random(void) { return reboots+100; }
typedef void *esp_http_client_handle_t;
typedef struct {const char *host,*path; int method,timeout_ms,transport_type,
    crt_bundle_attach,disable_auto_redirect,buffer_size,buffer_size_tx;} esp_http_client_config_t;
static void *esp_http_client_init(const esp_http_client_config_t *cfg);
static int esp_http_client_set_header(void *h,const char *name,const char *value);
static int esp_http_client_open(void *h,int n);
static int esp_http_client_write(void *h,const char *data,int n);
static int esp_http_client_fetch_headers(void *h) {assert(h==&posts);return 4;}
static int esp_http_client_get_status_code(void *h) {assert(h==&posts);return status;}
static void esp_http_client_cleanup(void *h) {assert(h==&posts);}
int nvs_get_blob(int h,const char *key,void *dst,size_t *n);
int nvs_set_blob(int h,const char *key,const void *src,size_t n);

#if CONFIG_HEAP_TASK_TRACKING
typedef void *TaskHandle_t;
typedef struct {char name[16];TaskHandle_t handle;bool is_alive;unsigned overall_current_usage;} task_stat_t;
typedef struct {unsigned task_count;task_stat_t *stat_arr;} heap_all_tasks_stat_t;
static void *heap_caps_calloc(unsigned count,unsigned size,int cap)
{ assert(cap==3);return calloc(count,size); }
static int heap_caps_get_all_task_stat(heap_all_tasks_stat_t *data)
{
    assert(data->task_count>=3);
    data->stat_arr[0]=(task_stat_t){"wan",&live,true,10000+live.sec*4};
    data->stat_arr[1]=(task_stat_t){"dns",&previous,true,32000};
    data->stat_arr[2]=(task_stat_t){"gone",&posts,false,10000+live.sec*5};
    data->task_count=3;
    return ESP_OK;
}
#endif
#include "../main/rb32_guard.c"

static guard_config_t saved;
static modem27_radio_t radio;
static char sent[384];
#define TOKEN "0123456789ABCDEFGHabcdef-_"
static void *esp_http_client_init(const esp_http_client_config_t *cfg)
{
    assert(!lock && cfg->method==HTTP_METHOD_POST && cfg->timeout_ms<=3000);
    assert(!strcmp(cfg->host,"logs.example.org") && !strcmp(cfg->path,"/v1/diagnostics"));
    assert(cfg->disable_auto_redirect && cfg->transport_type==HTTP_TRANSPORT_OVER_SSL &&
           cfg->crt_bundle_attach==esp_crt_bundle_attach);
    ++posts;
    return &posts;
}
static int esp_http_client_set_header(void *h,const char *name,const char *value)
{
    assert(h==&posts);
    if (!strcmp(name,"Authorization")) assert(!strcmp(value,"Bearer " TOKEN));
    else assert(!strcmp(name,"Content-Type") && !strcmp(value,"application/json"));
    return ESP_OK;
}
static int esp_http_client_open(void *h,int n)
{
    assert(h==&posts && n>0 && n<(int)sizeof(sent));
    return ESP_OK;
}
static int esp_http_client_write(void *h,const char *data,int n)
{
    assert(h==&posts && strlen(data)==(unsigned)n && !strstr(data,TOKEN));
    cJSON *payload=cJSON_Parse(data);
    assert(cJSON_IsObject(payload) && cJSON_GetArraySize(payload)==12);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(payload,"schema"))==1);
    cJSON_Delete(payload);
    strcpy(sent,data);
    return n;
}
int nvs_open(const char *ns,int mode,int *h)
{assert(!strcmp(ns,"rb_health") && (mode==0 || mode==1));*h=1;return ESP_OK;}
void nvs_close(int h){assert(h==1);}
int nvs_commit(int h){assert(h==1);return ESP_OK;}
int nvs_get_blob(int h,const char *key,void *dst,size_t *n)
{
    assert(h==1 && !strcmp(key,"guard1") && *n==sizeof(saved));
    memcpy(dst,&saved,*n);
    return ESP_OK;
}
int nvs_set_blob(int h,const char *key,const void *src,size_t n)
{
    assert(h==1 && !strcmp(key,"guard1") && n==sizeof(saved));
    memcpy(&saved,src,n);
    return ESP_OK;
}
rb31_snap_t rb31_previous(void){return previous;}
bool usb_modem_has_at(void){return at;}
static void sample(void)
{
    rb32_guard_sample(live.sec,live.heap);
    rb32_capture(live);
}
bool rb27_safe_mode(void){return false;}
bool rb27_mini(void){return false;}
bool rb27_mobile_blocked(void){return restricted;}
bool rb27_modem_busy(void){return busy;}
bool rb30_ota_power_ok(void){return can_power;}
bool rb_trial_pending(void){return trial || stopped;}
bool rb27_restart_pending(void){return stopped;}
bool rb27_modem_power_available(void){return hook;}
bool rb27_dns_allowed(void){return !restricted;}
bool rb_internet_ready(void){return online;}
bool router_guest_active(void){return false;}
bool is_web_password_set(void){return admin;}
bool rb30_light(void){return small;}
void rb27_request_reboot(void){++reboots;}
void rb_online_wake(void){assert(!lock);}
void rb27_record_notice(const char *msg){assert(*msg && !lock);++notices;}
bool usb_modem_radio(modem27_radio_t *value){*value=radio;return at;}
int usb_modem_recover(unsigned session,unsigned sample)
{
    assert(!lock && !trial && !restricted && can_power && !busy && hook);
    assert(session==radio.session && sample==radio.sample);
    ++cycles;
    return ESP_OK;
}

static int configure(const char *json)
{
    cJSON *obj=cJSON_Parse(json);
    assert(obj);
    int err=rb32_guard_save(obj);
    cJSON_Delete(obj);
    return err;
}

static void boot(unsigned reset)
{
#if CONFIG_HEAP_TASK_TRACKING
    free(tracker);
    tracker=NULL;
#endif
    config=(guard_config_t){0};
    delivery=RB32_DISABLED;
    attempts=retry=serial=0;
    changed=false;
    cause=reset;
    rb32_guard_init();
}

#define REQUEST "{\"confirmed\":true,\"autoPower\":true"
int main(void)
{
    boot(ESP_RST_POWERON);
    sample();
    rb32_emergency(true);
    rb32_deliver();
    assert(!posts && !config.power && !config.host[0]);
    assert(configure(REQUEST "}")==ESP_ERR_INVALID_STATE);
    hook=true;
    assert(configure(REQUEST "}")==ESP_ERR_INVALID_STATE);
    at=true;
    radio=(modem27_radio_t){.session=2,.sample=1,.registration=1,.sim=SIM_READY};
    rb32_usb_check(true);
    assert(configure("{\"autoPower\":true}")==ESP_ERR_INVALID_ARG);
    assert(configure(REQUEST ",\"reportHost\":\"logs.example.org\"}")==ESP_ERR_INVALID_ARG);
    assert(configure(REQUEST ",\"reportHost\":\"logs.example.org\",\"reportToken\":\"short\"}")==ESP_ERR_INVALID_ARG);
    assert(configure(REQUEST ",\"reportHost\":\"logs.example.org\",\"reportToken\":\"" TOKEN "\"}")==ESP_OK);
    assert(reboots==1);
    boot(ESP_RST_SW);
    assert(config.power && !strcmp(config.token,TOKEN));
    assert(configure(REQUEST ",\"reportHost\":\"changed.example.org\"}")==ESP_ERR_INVALID_ARG);
    for (unsigned i=1;i<=11;i++) {
        live.sec=1+60*i;
        live.heap=120000-1024*i;
        sample();
    }
    assert(memory.estimate.rate==61440 && memory.estimate.eta>3600 && !posts);
    cJSON *out=cJSON_CreateObject();
    rb32_guard_status(out);
    char *json=cJSON_PrintUnformatted(out);
    assert(!strstr(json,TOKEN) && strstr(json,"logs.example.org") && !strstr(json,"gone"));
#if CONFIG_HEAP_TASK_TRACKING
    assert(tracking && strstr(json,"\"task\":\"wan\"") && !strstr(json,"\"task\":\"dns\""));
#else
    assert(!tracking && strstr(json,"\"suspects\":[]"));
#endif
    free(json);
    cJSON_Delete(out);

    radio.silent=true;
    for (unsigned i=0;i<6;i++) {
        live.sec+=60;
        ++radio.sample;
        trial=i==2;
        busy=i==3;
        restricted=i==4;
        can_power=i!=5;
        rb32_usb_check(false);
        assert(!cycles);
    }
    can_power=true;
    live.sec+=60;
    ++radio.sample;
    rb32_usb_check(false);
    assert(cycles==1 && notices==1);
    live.stalled=4;
    sample();
    assert(rb32_report_due());
    small=true;rb32_deliver();small=false;
    online=false;rb32_deliver();online=true;
    restricted=true;rb32_deliver();restricted=false;
    trial=true;rb32_deliver();trial=false;
    admin=false;rb32_deliver();admin=true;
    assert(!posts);
    live.largest=15000;
    rb32_deliver();
    assert(!posts && !attempts && !rb32_report_due());
    live.largest=44000;
    live.sec+=60;
    status=302;
    rb32_deliver();rb32_deliver();
    assert(posts==1 && strstr(sent,"\"reason\":\"stall\""));
    live.sec+=60;rb32_deliver();assert(posts==2);
    live.sec+=120;rb32_deliver();assert(posts==3 && delivery==RB32_FAILED);

    rb32_emergency(true);
    assert(posts==3 && pending_reset.generation);
    stopped=true;
    status=200;
    rb32_deliver();
    assert(posts==4 && strstr(sent,"\"reason\":\"ap\"") && !pending_reset.generation);
    stopped=false;
    online=false;
    rb32_emergency(false);
    assert(posts==4);
    boot(ESP_RST_SW);
    assert(!rb32_report_due());
    online=true;
    rb32_deliver();
    assert(posts==5 && strstr(sent,"\"reason\":\"watchdog\""));
    previous=live;
    boot(ESP_RST_PANIC);
    rb32_deliver();
    assert(posts==6 && strstr(sent,"\"reason\":\"panic\"") && strstr(sent,"\"reset\":4"));
    rb32_emergency(false);
    pending_reset.check++;
    boot(ESP_RST_SW);
    assert(!rb32_report_due());
    // A slow decline crossing 64 KiB should report before the TLS budget
    // is exhausted, even if the projected reserve is over an hour away.
    live.sec+=1000;
    live.stalled=0;
    for (unsigned i=0;i<=12;i++) {
        live.sec+=60;
        live.heap=67*1024-256*i;
        sample();
    }
    assert(memory.estimate.eta>3600 && rb32_report_due());
    rb32_deliver();
    assert(posts==7 && strstr(sent,"\"reason\":\"ram\""));
    assert(configure(REQUEST ",\"reportHost\":\"\"}")==ESP_OK);
    assert(!saved.host[0] && !saved.token[0]);
    saved.power=7;
    boot(ESP_RST_SW);
    assert(!config.power && !config.host[0]);
#if CONFIG_HEAP_TASK_TRACKING
    free(tracker);
#endif
    puts("Guard configuration, USB interlocks, RAM attribution, RTC fallback and HTTPS policy passed");
}
