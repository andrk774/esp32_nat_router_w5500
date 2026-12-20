// Inject only platform events. Exercise the production observation and policy paths.
#include <arpa/inet.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "rb27.h"
#define RTC_NOINIT_ATTR
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(l) ((void)(l))
#define portEXIT_CRITICAL(l) ((void)(l))
typedef int portMUX_TYPE;
enum { MALLOC_CAP_INTERNAL=1,MALLOC_CAP_8BIT=2,ESP_RST_POWERON=1,ETH_EVENT=8,
       ETHERNET_EVENT_DISCONNECTED,ETHERNET_EVENT_STOP,ETHERNET_EVENT_CONNECTED,
       ETH_CMD_G_SPEED,ETH_CMD_G_DUPLEX_MODE,ETH_SPEED_100M,ETH_DUPLEX_FULL,
       ESP_EVENT_ANY_ID, HTTP_METHOD_HEAD };
static uint64_t now;
static unsigned dns,requests,scans,notices;
static bool pending,small,permitted=true;
static int cause=1,saved,code=200;
typedef void *esp_timer_handle_t,*esp_eth_handle_t,*esp_http_client_handle_t;
typedef int esp_event_base_t,eth_speed_t,eth_duplex_t;
typedef struct {const char *name;void (*callback)(void *);bool skip_unhandled_events;} esp_timer_create_args_t;
typedef struct esp_eth_mac_s {int (*transmit)(struct esp_eth_mac_s *,uint8_t *,uint32_t);} esp_eth_mac_t;
typedef struct {const char *url;int method,timeout_ms,crt_bundle_attach,disable_auto_redirect,
    buffer_size,buffer_size_tx;} esp_http_client_config_t;
static int esp_crt_bundle_attach=1;
static uint64_t esp_timer_get_time(void){return now*1000000;}
static int esp_reset_reason(void){return cause;}
static int esp_timer_create(const esp_timer_create_args_t *c,void **t){*t=&cause;assert(c->callback);return 0;}
static int esp_timer_start_periodic(void *t,int delay){assert(delay==5000000);return 0;}
static void esp_timer_delete(void *t){}
static unsigned heap_caps_get_free_size(int caps){return 89000;}
static unsigned heap_caps_get_largest_free_block(int caps){return 41000;}
static void esp_event_handler_register(int event,int id,void (*cb)(void*,int,int,void*),void *arg){}
static int esp_eth_ioctl(void *h,int cmd,int *p){*p=cmd==ETH_CMD_G_SPEED?ETH_SPEED_100M:ETH_DUPLEX_FULL;return ESP_OK;}
static void *esp_http_client_init(esp_http_client_config_t *c){
    assert(!strncmp(c->url,"https://",8) && c->disable_auto_redirect && c->crt_bundle_attach);
    assert(c->method==HTTP_METHOD_HEAD && c->timeout_ms<=5000);
    requests++;
    return &requests;
}
static int esp_http_client_perform(void *p){return ESP_OK;}
static void esp_http_client_cleanup(void *p){}
static int esp_http_client_get_status_code(void *p){return code;}
bool rb27_safe_mode(void){return false;}
bool rb27_mini(void){return false;}
bool rb30_light(void){return small;}
bool rb_trial_pending(void){return pending;}
bool rb27_dns_allowed(void){return permitted;}
bool rb_internet_ready(void){return true;}
void rb27_record_notice(const char *text){notices++;}
bool rb27_load_record(const char *k,void *data,size_t n){*(uint8_t *)data=saved;return !!saved;}
esp_err_t rb27_save_record(const char *k,const void *data,size_t n){
    assert(n==1 && !strcmp(k,"x27_monitor"));saved=*(const uint8_t*)data;return ESP_OK;
}
int rb31_dns_time(uint32_t ip){assert(ip);dns++;return 22;}
esp_err_t rb_scan_request(void){scans++;return ESP_OK;}
static int send_frame(esp_eth_mac_t *mac,uint8_t *p,uint32_t n){return n?ESP_OK:ESP_FAIL;}
#include "../main/rb31_diag.c"
int main(void)
{
    rb31_init();
    now=125;rb31_checks();
    assert(!requests && !dns && !scans);
    esp_eth_mac_t mac={send_frame};
    rb31_track_mac(&mac);
    assert(mac.transmit(&mac,NULL,4)==ESP_OK && mac.transmit(&mac,NULL,0)==ESP_FAIL);
    void *handle=&mac;
    link_event(handle,0,ETHERNET_EVENT_CONNECTED,&handle);
    assert(ethernet==100 && tx==2 && tx_errors==1);
    link_event(handle,0,ETHERNET_EVENT_DISCONNECTED,&handle);
    assert(!ethernet);
    assert(!rb31_heartbeat(RB31_DNS));capture(NULL);
    now+=20;capture(NULL);capture(NULL);
    assert(missed[RB31_DNS]==1 && rb31_heartbeat(RB31_DNS) && !rb31_heartbeat(RB31_DNS));
    rb31_recovered(RB31_DNS);
    capture(NULL);assert(!now_stalled && resumed[RB31_DNS]==1);
    cJSON *input=cJSON_Parse("{\"flags\":31}");
    assert(rb31_configure(input)!=ESP_OK);
    cJSON_AddBoolToObject(input,"confirmed",true);
    cJSON *v=cJSON_GetObjectItem(input,"flags");
    cJSON_SetNumberValue(v,31.5);assert(rb31_configure(input)!=ESP_OK);
    cJSON_SetNumberValue(v,31);assert(rb31_configure(input)==ESP_OK);
    cJSON_SetNumberValue(v,33);assert(rb31_configure(input)!=ESP_OK);
    cJSON_AddNumberToObject(input,"task",RB31_WORKERS);
    assert(rb31_reopen(input)!=ESP_OK);
    cJSON_SetNumberValue(cJSON_GetObjectItem(input,"task"),RB31_DNS);
    assert(rb31_reopen(input)==ESP_OK);
    assert(rb31_heartbeat(RB31_DNS) && !rb31_heartbeat(RB31_HTTPS));
    cJSON_Delete(input);
    cause=4;rb31_init();
    assert(previous.count==4 && rb31_recent(&previous,0).tx_errors==1);
    pending=true;rb31_checks();pending=false;small=true;rb31_checks();
    assert(!requests && !dns && !scans);
    small=false;permitted=false;rb31_checks();assert(!dns && !requests && scans==1);
    permitted=true;
    for(int i=0;i<10;i++)rb31_checks();
    assert(dns==3 && requests==3 && scans==1);
    now+=901;code=503;
    for(int i=0;i<10;i++)rb31_checks();
    assert(dns==6 && requests==6 && notices==3);
    const uint8_t id[6]={2,3,4,5,6,7};
    for(int i=0;i<3;i++)rb31_disconnect(id);
    uint32_t load[3]={99,1510,800}; rb31_scan(load);
    cJSON *root=cJSON_CreateObject();
    rb31_diagnostics(root);
    cJSON *d=cJSON_GetObjectItem(root,"monitor");
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(d,"previous"))==4);
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(d,"unstable"))==1);
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(d,"channels"))==1);
    cJSON_Delete(root);
    puts("Monitor opt-in, RTC recovery, stalled tasks, Ethernet errors and scheduled checks passed");
}
