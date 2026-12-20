#include <assert.h>
#include <time.h>
#include "insight28.h"
#include "rb27.h"
#include "nvs.h"

static unsigned seconds;
static time_t epoch;
static bool fail,guest,roaming;
static unsigned outbound,writes;
static client_book_t log_flash;
static client_labels_t label_flash;

#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NO_MEM 5
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
#define pdMS_TO_TICKS(x) (x)
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
typedef int StaticSemaphore_t;
typedef int *SemaphoreHandle_t;
static int *xSemaphoreCreateMutexStatic(int *p) {return p;}
static int xSemaphoreTake(int *p,unsigned t) {assert(!*p);return *p=1;}
static void xSemaphoreGive(int *p) {assert(*p);*p=0;}
static int64_t esp_timer_get_time(void) {return seconds*1000000LL;}
static uint32_t esp_random(void) {return 31;}
#define time(x) epoch
#define esp_get_free_heap_size() 50000
#define esp_get_minimum_free_heap_size() 40000
#define esp_reset_reason() 1
typedef struct { const char *url; int timeout_ms,crt_bundle_attach,disable_auto_redirect; } esp_http_client_config_t;
typedef void *esp_http_client_handle_t;
#define esp_crt_bundle_attach 0
#define esp_http_client_init(c) ((void)(c),NULL)
#define esp_http_client_open(c,n) ESP_FAIL
#define esp_http_client_fetch_headers(c) 0
#define esp_http_client_get_status_code(c) 0
#define esp_http_client_read(c,b,n) ((void)(b),(void)(n),0)
#define esp_http_client_cleanup(c) ((void)(c))
#define xTaskCreate(fn,...) ((void)(fn),0)
#define vTaskDelete(p) ((void)(p))
#include "rb27_system.c"
#undef time

router_profile_t router_profile;
bool router_guest_active(void){return guest;}
static bool light;
bool rb30_light(void){return light;}
bool rb27_safe_mode(void){return false;}
static bool spend, waiting_clock;
bool rb30_spend_denied(void){return spend && !waiting_clock;}
bool rb30_spend_blocked(void){return spend;}
bool rb27_roaming_blocked(void){return roaming;}
bool rb_internet_ready(void){return light;}
bool rb_trial_pending(void){return false;}
bool rb27_outbound_allowed(void){return light;}
void rb27_request_reboot(void){assert(false);}
void rb27_toggle_wan(void){assert(false);}
void rb27_clear_preference(void){}
int rb27_preference(void){return -1;}
static bool unlock_during_tick;
uint32_t rb_mobile_limit_mib(void)
{
    if (unlock_during_tick) {
        unlock_during_tick=false;
        rb27_mobile_override(true); // simulate the HTTP task preempting a billing rollover
    }
    return 10;
}
void rb_notice(const char *message){outbound++;rb27_record_notice(message);}
bool rb27_load_record(const char *key,void *dst,size_t n){return false;}
esp_err_t rb27_save_record(const char *key,const void *src,size_t n){return ESP_FAIL;}
int nvs_open(const char *ns,int mode,int *h){assert(!strcmp(ns,"rb_stats"));*h=1;return ESP_OK;}
void nvs_close(int h){}
int nvs_commit(int h){return ESP_OK;}
static void *location(const char *k,size_t n)
{
    if(!strcmp(k,"joins1")) {assert(n==sizeof(log_flash));return &log_flash;}
    assert(!strcmp(k,"labels1") && n==sizeof(label_flash));return &label_flash;
}
int nvs_set_blob(int h,const char *k,const void *data,size_t n)
{
    if(fail) return ESP_FAIL;
    memcpy(location(k,n),data,n);
    ++writes;
    return ESP_OK;
}
int nvs_get_blob(int h,const char *k,void *data,size_t *n)
{
    memcpy(data,location(k,*n),*n);
    return ESP_OK;
}

#define get cJSON_GetObjectItemCaseSensitive
static cJSON *snapshot(void)
{
    cJSON *root=cJSON_CreateObject();
    rb27_dashboard(root);
    rb27_system_status(root);
    return root;
}

static void budget_bootstrap(void)
{
    // Both DHCP leases are valid. Only the USB route can reach NTP.
    spend=waiting_clock=true;
    assert(rb27_mobile_blocked()); // AP traffic remains denied
    health_t ethernet={0}, usb={0};
    for (int i=0;i<3;i++) {
        record_probe(&ethernet,false);
        if (!rb30_mobile_link_blocked()) record_probe(&usb,true);
    }
    int next=preferred_link(0,true,true,ethernet,usb);
    assert(select_route(next,-1,true,true,false,true,rb30_mobile_link_blocked())==1);
    roaming=true;
    assert(rb30_mobile_link_blocked());
    roaming=false;
    cfg.cap=1;
    rb27_traffic(1,10*1048576);
    assert(rb30_mobile_link_blocked());
    rb27_traffic(1,0);
    cfg.cap=0;
    waiting_clock=false; // the RUB cap itself was reached
    assert(rb30_mobile_link_blocked());
    assert(select_route(next,-1,true,true,false,true,rb30_mobile_link_blocked())==-1);
    spend=false;
    assert(!rb30_mobile_link_blocked() && !rb27_mobile_blocked());
}
int main(void)
{
    const uint8_t a[]={2,3,4,5,6,7};
    rb27_system_init();
    budget_bootstrap();
    rb27_temperature(40.5,true);
    rb27_client_event(a,true);
    seconds=5;
    rb27_temperature(0,false);
    rb27_history_checkpoint();
    assert(!outbound && !writes);
    cJSON *data=snapshot();
    assert(!strcmp(cJSON_GetArrayItem(get(data,"history"),0)->valuestring,"-5,!,02:03:04:05:06:07"));
    assert(cJSON_GetArraySize(get(data,"notices"))==1);
    assert(cJSON_GetArrayItem(get(data,"temperatures"),58)->valuedouble==40.5);
    assert(cJSON_IsNull(cJSON_GetArrayItem(get(data,"temperatures"),59)));
    cJSON_Delete(data);

    cJSON *request=cJSON_Parse("{\"name\":\"Room\",\"mac\":\"02:03:04:05:06:07\",\"icon\":2,\"remove\":false}");
    fail=true;
    assert(rb27_system_action("label",request,NULL)!=ESP_OK);
    data=snapshot();
    assert(!cJSON_GetArraySize(get(data,"devices")));
    cJSON_Delete(data);
    epoch=1750000005;
    rb27_history_checkpoint();
    data=snapshot();
    assert(cJSON_IsTrue(get(data,"historyError")));
    cJSON_Delete(data);
    fail=false;
    assert(rb27_system_action("label",request,NULL)==ESP_OK);
    rb27_history_checkpoint();
    rb27_history_checkpoint();
    assert(writes==2);
    rb27_system_init();
    budget_bootstrap();
    seconds=1;
    epoch=1750010000;
    light=true;
    assert(rb27_system_action("speed",NULL,NULL)==ESP_ERR_INVALID_STATE);
    light=false;
    cfg.notify=1;
    rb27_client_event(a,true);
    assert(!outbound);
    data=snapshot();
    assert(!strcmp(get(cJSON_GetArrayItem(get(data,"devices"),0),"name")->valuestring,"Room"));
    assert(!strcmp(cJSON_GetArrayItem(get(data,"history"),1)->valuestring,"1750000000,!,02:03:04:05:06:07"));
    cJSON_Delete(data);
    cJSON_ReplaceItemInObject(request,"remove",cJSON_CreateTrue());
    assert(rb27_system_action("label",request,NULL)==ESP_OK);
    cJSON_Delete(request);
    rb27_client_event(a,true);
    rb27_client_event(a,true);
    assert(outbound==1);
    guest=true;
    rb27_client_event((const uint8_t[]){2,0,0,0,0,1},true);
    assert(outbound==1);
    data=snapshot();
    assert(!get(data,"notices") && !get(data,"devices") && !get(data,"history"));
    cJSON_Delete(data);
    guest=false;
    roaming=true;
    rb27_mobile_override(true);
    assert(rb27_mobile_blocked());
    data=snapshot();
    assert(cJSON_IsFalse(get(data,"blocked")));
    cJSON_Delete(data);
    spend=true; roaming=false;
    rb27_mobile_override(true);
    assert(rb27_mobile_blocked()); // ordinary quota release must not cancel the RUB cap
    spend=false;
    cfg.cap=1;
    roaming=false;
    assert(rb27_system_action("allowOnce",NULL,NULL)!=ESP_OK);
    rb27_traffic(1,10*1048576);
    spend=true;
    assert(rb27_system_action("allowOnce",NULL,NULL)!=ESP_OK);
    rb27_mobile_override(true);
    spend=false;
    assert(rb27_mobile_blocked());
    roaming=true;
    assert(rb27_system_action("allowOnce",NULL,NULL)!=ESP_OK);
    assert(rb27_system_action("allow",NULL,NULL)!=ESP_OK);
    rb27_mobile_override(true);
    roaming=false;
    assert(rb27_mobile_blocked());
    assert(rb27_system_action("allowOnce",NULL,NULL)==ESP_OK);
    assert(!rb27_mobile_blocked());
    assert(rb27_system_action("allowOnce",NULL,NULL)==ESP_OK);
    assert(!rb27_mobile_blocked());
    assert(rb27_system_action("allow",NULL,NULL)==ESP_OK);
    assert(rb27_mobile_blocked());
    assert(rb27_system_action("allowOnce",NULL,NULL)==ESP_OK);
    rb27_traffic(2,10*1048576);
    assert(rb27_mobile_blocked());
    unlock_during_tick=true;
    rb27_traffic(3,0);
    assert(!rb27_mobile_blocked());
    rb27_traffic(3,10*1048576);
    assert(rb27_mobile_blocked());
    rb27_history_reset();
    rb27_history_checkpoint();
    assert(writes==3);
    puts("Client label storage, notification privacy and dashboard telemetry passed");
}
