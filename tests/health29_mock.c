// Exercise the firmware, including NVS checkpoints, with a simulated monotonic clock.
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "nvs.h"
#include "rb27.h"
#define NVS_READONLY 0
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 4
#define ESP_ERR_INVALID_STATE 4
#define LWIP_STATS 1
#define IP_NAPT_MAX 1024
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
#define esp_psram_get_size() 8388608
#define esp_netif_tcpip_exec(f,a) f(a)
enum {ESP_RST_PANIC=4,ESP_RST_INT_WDT,ESP_RST_TASK_WDT,ESP_RST_WDT,ESP_RST_BROWNOUT=9};
struct stats_ip_napt { unsigned nr_active_tcp,nr_active_udp,nr_active_icmp; };
typedef struct { unsigned total_entries,free_entries; } nvs_stats_t;
typedef struct { unsigned size,address; } esp_partition_t;
typedef struct { unsigned offset,size; } esp_partition_pos_t;
typedef struct { unsigned image_len; } esp_image_metadata_t;
static unsigned now_s,logs,nat,notices,reason=1,free_ram=120000,restarted;
static bool online=true,fail_write,fail_commit;
static unsigned char storage[256];
static size_t length;
static const esp_partition_t app={4194304,131072};
#define esp_ota_get_running_partition() (&app)
esp_err_t esp_image_get_metadata(const esp_partition_pos_t *p,esp_image_metadata_t *m)
{ assert(p->offset==app.address && p->size==app.size);m->image_len=2500000;return ESP_OK; }
static unsigned disk_reads;
esp_err_t esp_vfs_fat_info(const char *base,uint64_t *total,uint64_t *available)
{ disk_reads++; assert(!strcmp(base,"/data"));*total=8000000;*available=7900000;return ESP_OK; }
unsigned heap_caps_get_free_size(unsigned flags){return flags==MALLOC_CAP_SPIRAM?7000000:free_ram;}
unsigned heap_caps_get_minimum_free_size(unsigned flags){return 83000;}
unsigned heap_caps_get_largest_free_block(unsigned flags){return 50000;}
void ip_napt_get_stats(struct stats_ip_napt *s){*s=(struct stats_ip_napt){nat,0,0};}
uint64_t esp_timer_get_time(void){return now_s*1000000ULL;}
int esp_reset_reason(void){return reason;}
bool rb_internet_ready(void){return online;}
bool rb27_safe_mode(void){return false;}
bool rb29_settings_valid(void){return true;}
static uint8_t saved_minutes;
bool rb27_load_record(const char *key,void *val,size_t n){
    if (!saved_minutes || strcmp(key,"x27_failback") || n!=1) return false;
    *(uint8_t*)val=saved_minutes;
    return true;
}
esp_err_t rb27_save_record(const char *key,const void *val,size_t n){
    assert(!strcmp(key,"x27_failback") && n==1);
    saved_minutes=*(uint8_t*)val;
    return ESP_OK;
}
void rb27_record_notice(const char *s){notices++;}
unsigned rb29_dns_restarts(void){return restarted;}
bool rb29_reopen_dns(void){restarted++;return true;}
bool rb28_record_absent(const char *key){return true;}
void rb29_wan_status(cJSON *root, bool service){}
esp_err_t rb29_speed(unsigned i){return ESP_OK;}
static unsigned action,slot;
esp_err_t rb30_wan_test(unsigned i,unsigned test){slot=i; action=test;return ESP_OK;}
esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *h){*h=1;return ESP_OK;}
esp_err_t nvs_get_stats(const char *part,nvs_stats_t *s){*s=(nvs_stats_t){1890,800};return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *p,size_t *n){
    if (!length || length>*n) return ESP_FAIL;
    memcpy(p,storage,length);*n=length;return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *key,const void *p,size_t n){
    if(fail_write)return ESP_FAIL;
    assert(n<=sizeof(storage));memcpy(storage,p,n);length=n;return ESP_OK;
}
esp_err_t nvs_erase_all(nvs_handle_t h){length=0;return ESP_OK;}
void nvs_close(nvs_handle_t h){}
esp_err_t nvs_commit(nvs_handle_t h){logs++;return fail_commit?ESP_FAIL:ESP_OK;}
bool rb27_mini(void){return false;}
void rb31_diagnostics(cJSON *out){}
int rb31_configure(const cJSON *in){return ESP_FAIL;}
int rb31_reopen(const cJSON *in){return ESP_FAIL;}
#include "rb27_health.c"

int main(void){
    rb27_health_init();
    cJSON *a=cJSON_Parse("{\"hours\":72,\"confirmed\":true}");
    assert(rb27_health_action("test",a,NULL)==ESP_OK);
    assert(rb27_health_action("test",a,NULL)!=ESP_OK);
    for (now_s=0;now_s<=72*3600;now_s++){
        nat=now_s>=300 && now_s<450?900:100;
        if(now_s<=660 && !(now_s%60)) free_ram-=1024;
        online=now_s>60;
        rb29_health_tick();
    }
    assert(history.run==2 && history.peak==900 && history.offline==60);
    assert(history.elapsed==72*3600 && history.low==120000-12*1024 && notices==2);
    assert(logs==290);
    assert(rb27_health_action("dns",a,NULL)==ESP_OK && restarted==1);
    assert(rb27_health_action("test",a,NULL)==ESP_OK);
    rb29_health_tick();
    reason=ESP_RST_PANIC;
    rb27_health_init();
    assert(history.run==3 && history.crashes==1 && history.boots==2);
    cJSON *out=cJSON_CreateObject();
    rb27_health_status(out);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(out,"appBytes"))==2500000);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(out,"diskFree"))==7900000);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(out,"psramFree"))==7000000);
    cJSON_Delete(out);
    unsigned reads=disk_reads;
    out=cJSON_CreateObject();
    rb31_health_status(out,true);
    assert(disk_reads==reads && !cJSON_GetObjectItem(out,"diskFree"));
    assert(!cJSON_GetObjectItem(out,"nvsSize"));
    assert(cJSON_GetObjectItem(out,"heapFree") && cJSON_GetObjectItem(out,"integrity"));
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(out,"crashes"))==1);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(out,"boots"))==2);
    cJSON_Delete(out);
    cJSON_Delete(a);
    fail_write=true;
    persist(&history);
    assert(history_error);
    fail_write=false;fail_commit=true;
    persist(&history);
    assert(history_error);
    fail_commit=false;
    persist(&history);
    assert(!history_error);
    rb29_health_reset();
    assert(!length);
    rb27_health_init();
    assert(rb30_failback_minutes()==3);
    const char *bad[]={"{\"minutes\":0}","{\"minutes\":1.1}","{\"minutes\":61}","{\"minutes\":true}"};
    for(int i=0;i<4;i++) {
        cJSON *m=cJSON_Parse(bad[i]);
        assert(rb27_health_action("failback",m,NULL)==ESP_ERR_INVALID_ARG);
        cJSON_Delete(m);
    }
    assert(!saved_minutes);
    cJSON *m=cJSON_Parse("{\"minutes\":7}");
    assert(rb27_health_action("failback",m,NULL)==ESP_OK && saved_minutes==7);
    cJSON_Delete(m);
    rb27_health_init();
    assert(rb30_failback_minutes()==7);
    const char *ops[]={"upload","mtu","portal"};
    for(int i=0;i<3;i++) {
        m=cJSON_Parse("{\"slot\":0}");
        assert(rb27_health_action(ops[i],m,NULL)==ESP_ERR_INVALID_ARG);
        cJSON_Delete(m);
        m=cJSON_Parse("{\"slot\":0.5,\"confirmed\":true}");
        assert(rb27_health_action(ops[i],m,NULL)==ESP_ERR_INVALID_ARG);
        cJSON_Delete(m);
        m=cJSON_Parse("{\"slot\":0,\"confirmed\":true}");
        assert(rb27_health_action(ops[i],m,NULL)==ESP_OK);
        assert(action==(unsigned)i+1 && slot==0);
        cJSON_Delete(m);
    }
    puts("72h simulated RAM, disk, NAT, outage, checkpoint and reset passed");
}
