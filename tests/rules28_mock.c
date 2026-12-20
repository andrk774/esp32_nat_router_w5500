#include <assert.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define ESP_ERR_INVALID_STATE 4
enum { WIFI_IF_AP=1,WIFI_MODE_AP,WIFI_MODE_STA,WIFI_MODE_APSTA,WIFI_AUTH_OPEN,WIFI_SECOND_CHAN_NONE };
typedef int esp_timer_handle_t;
typedef int wifi_mode_t;
typedef int wifi_second_chan_t;
typedef struct { const char *name; void (*callback)(void *); } esp_timer_create_args_t;
typedef struct { struct { int authmode; char password[64]; } ap; } wifi_config_t;
typedef struct { int num; } wifi_sta_list_t;
static wifi_config_t wifi={.ap={.password="Permanent123"}};
static int mode=WIFI_MODE_AP, stations, reboots, scans, changes, deauths;
static uint32_t sec;
static bool trial,guest,wan_wifi,stopped,fail_start,fail_arm,fail_config,fail_deauth;
static uint64_t duration_us;
static void (*alarm_cb)(void *);
static int64_t esp_timer_get_time(void){return (int64_t)sec*1000000;}
static int esp_timer_create(const esp_timer_create_args_t *args, int *id)
{ alarm_cb=args->callback; *id=1; return ESP_OK; }
static int esp_timer_start_once(int id,uint64_t us)
{ if (fail_arm) return ESP_FAIL; assert(!duration_us); duration_us=us; return ESP_OK; }
static int esp_timer_stop(int id){duration_us=0;return ESP_OK;}
static int esp_wifi_get_mode(int *m){*m=mode;return ESP_OK;}
static int esp_wifi_set_mode(int m){mode=m;return ESP_OK;}
static int esp_wifi_start(void){if(fail_start)return ESP_FAIL;stopped=false;return ESP_OK;}
static int esp_wifi_stop(void){stopped=true;return ESP_OK;}
static int esp_wifi_get_config(int n,wifi_config_t *cfg){*cfg=wifi;return ESP_OK;}
bool rb28_temporary_wifi(void);
static int esp_wifi_set_config(int n,wifi_config_t *cfg)
{
    assert(rb28_temporary_wifi());
    if(fail_config)return ESP_FAIL;
    wifi=*cfg;return ESP_OK;
}
static int esp_wifi_deauth_sta(int n){assert(!n);if(fail_deauth)return ESP_FAIL;deauths++;return ESP_OK;}
static int esp_wifi_ap_get_sta_list(wifi_sta_list_t *l){l->num=stations;return ESP_OK;}
static int esp_wifi_get_channel(uint8_t *v,int *s){*v=1;return ESP_OK;}
static int esp_wifi_set_channel(uint8_t v,int s){assert(v==6);changes++;return ESP_OK;}
static void mbedtls_platform_zeroize(void *p,size_t n){memset(p,0,n);}
#include "rb27_rules.c"

char *ap_passwd="Permanent123";
uint8_t ap_channel,ap_nat_enabled=1;
bool ap_disabled;
int32_t vpn_enabled;
static rb28_settings_t stored;
bool rb27_load_record(const char *k,void *p,size_t n)
{ assert(n==sizeof(stored)); memcpy(p,&stored,n); return true; }
int rb27_save_record(const char *k,const void *p,size_t n)
{ assert(n==sizeof(stored)); memcpy(&stored,p,n); return ESP_OK; }
static bool mini,reserve_enabled;
bool rb27_mini(void){return mini;}
bool rb30_reserve_enabled(void){return reserve_enabled;}
bool rb_trial_pending(void){return trial;}
bool router_guest_active(void){return guest;}
bool router_wifi_primary(void){return wan_wifi;}
int rb_scan_request(void){scans++;return ESP_OK;}
void rb27_reboot(void){reboots++;}
bool rb27_doh_enabled(void){return false;}
const char *rb28_dns_fallback(void){return "";}
// Neither call is allowed before the asynchronous AP start event.
int delete_portmap_tab(void){assert(false);return ESP_FAIL;}
int apply_portmap_tab(void){assert(false);return ESP_FAIL;}

static int action(const char *op,const char *json)
{
    cJSON *body=cJSON_Parse(json);
    assert(body);
    int rc=rb27_rules_action(op,body,NULL);
    cJSON_Delete(body);
    return rc;
}

#define SETTINGS "{\"backupOnly\":true,\"autoChannel\":true,\"days\":1,\"start\":1380," \
    "\"end\":60,\"fallback\":2,\"guestDown\":128,\"guestUp\":32,\"background\":4000," \
    "\"macs\":[\"02:12:34:56:78:90\"],"
#define HOSTS "\"hosts\":[\"printer 42\"],"
#define PORTS "\"ports\":[\"udp 3478-3481\",\"TCP 443\"]}"
static void config_round_trip(void)
{
    assert(action("save",SETTINGS HOSTS PORTS)==ESP_OK);
    assert(stored.background==4000 && stored.ports[0].last==3481 && stored.hosts[0].octet==42);
    assert(action("save",SETTINGS HOSTS "\"ports\":[\"TCP 65536\"]}")==ESP_ERR_INVALID_ARG);
    assert(action("save",SETTINGS HOSTS "\"ports\":[\"UDP 88-1\"]}")==ESP_ERR_INVALID_ARG);
    assert(action("save",SETTINGS "\"hosts\":[\"bad.host 2\"]," PORTS)==ESP_ERR_INVALID_ARG);
    assert(action("save",SETTINGS "\"hosts\":[\"nas 2\",\"NAS 4\"]," PORTS)==ESP_ERR_INVALID_ARG);
    assert(action("save",SETTINGS "\"hosts\":[\"nas 255\"]," PORTS)==ESP_ERR_INVALID_ARG);
    mini=true;
    rb27_rules_init();
    assert(rb28_settings.mac_count==1 && !rb28_settings.auto_channel && !rb28_settings.backup_only);
    mini=false;
    rb27_rules_init();
    cJSON *body=cJSON_CreateObject();
    rb27_rules_status(body);
    assert(!rb27_rules_action("save",body,NULL));
    reserve_enabled=true;
    cJSON_SetBoolValue(cJSON_GetObjectItem(body,"backupOnly"),false);
    cJSON_DeleteItemFromArray(cJSON_GetObjectItem(body,"macs"),0);
    assert(rb27_rules_action("save",body,NULL)==ESP_ERR_INVALID_ARG);
    reserve_enabled=false;
    cJSON_Delete(body);
    assert(!memcmp(&stored,&rb28_settings,sizeof(stored)));
    stored.mac_count=0;
    assert(!valid_settings(&stored));
    stored=rb28_settings; stored.start=stored.end;
    assert(!valid_settings(&stored));
    stored=rb28_settings; stored.end=stored.start-1;
    assert(!valid_settings(&stored));
    stored=rb28_settings; memset(stored.hosts[0].name,'x',sizeof(stored.hosts[0].name));
    assert(!valid_settings(&stored));
    assert(!action("pause","{}") && atomic_load(&rb28_paused));
    assert(!action("resume","{}") && !atomic_load(&rb28_paused));
}

static void schedule(void)
{
    policy_time_t t={.date=20260105,.minute=1380};
    sec=60;
    rb28_rules_tick(t);
    assert(!stopped && scans==1);
    rb28_rules_channel(6);
    stations=1; rb28_rules_channel(6);
    stations=0; rb28_rules_channel(6);
    assert(!changes);
    rb28_rules_channel(6);assert(changes==1);
    wan_wifi=true;
    rb28_rules_channel(6);rb28_rules_channel(6);assert(changes==1);
    wan_wifi=false;
    sec=300; trial=true;
    rb28_rules_tick(t); assert(!stopped);
    trial=false; guest=true;
    rb28_rules_tick(t); assert(!stopped);
    guest=false; fail_arm=true;
    rb28_rules_tick(t); assert(!stopped);
    fail_arm=false;
    rb28_rules_tick(t);
    assert(stopped && !ap_disabled && duration_us==7260000000ULL && !rb28_temporary_wifi());
    t.minute=60;t.weekday=1;sec+=7200;
    fail_start=true;rb28_rules_tick(t);
    assert(stopped);alarm_cb(NULL);assert(reboots==1);
    fail_start=false;rb28_rules_tick(t);
    assert(!stopped && !duration_us && !ap_disabled);
    wan_wifi=true;mode=WIFI_MODE_APSTA;
    t.minute=1390;t.weekday=0;
    rb28_rules_tick(t);assert(mode==WIFI_MODE_STA);
    t.date=0;
    rb28_rules_tick(t);assert(mode==WIFI_MODE_APSTA);
}

static void passwords(void)
{
    policy_time_t t={0};
    assert(action("temporary","{\"password\":\"short\",\"minutes\":5}")==ESP_ERR_INVALID_ARG);
    assert(action("temporary","{\"password\":\"Visitor123\",\"minutes\":4}")==ESP_ERR_INVALID_ARG);
    const char *input="{\"password\":\"Visitor123\",\"minutes\":5}";
    assert(!rb28_temporary_wifi());
    assert(!action("temporary",input) && rb28_temporary_wifi());
    assert(action("temporary",input)==ESP_ERR_INVALID_STATE);
    rb28_rules_tick(t);
    assert(!strcmp(wifi.ap.password,ap_passwd));
    sec+=5;rb28_rules_tick(t);
    assert(!strcmp(wifi.ap.password,"Visitor123") && !requested[0] && deauths==1 && rb28_temporary_wifi());
    cJSON *body=cJSON_CreateObject();
    rb27_rules_status(body);
    char *json=cJSON_PrintUnformatted(body);
    assert(!strstr(json,"Visitor") && !strstr(json,ap_passwd));
    cJSON_free(json);
    cJSON_Delete(body);
    sec+=299;rb28_rules_tick(t);
    assert(!strcmp(wifi.ap.password,"Visitor123"));
    sec++;rb28_rules_tick(t);
    assert(!strcmp(wifi.ap.password,ap_passwd) && !duration_us && deauths==2 && !rb28_temporary_wifi());
    assert(!action("temporary",input));
    sec+=5;rb28_rules_tick(t);
    assert(!action("restore","{}") && rb28_temporary_wifi());
    fail_config=true;
    rb28_rules_tick(t);
    assert(rb28_temporary_wifi() && reboots==2); // no QR on a failed restoration
    fail_config=false;fail_deauth=true;
    rb28_rules_tick(t);
    assert(rb28_temporary_wifi() && reboots==3); // original config applied, client still present
    fail_deauth=false;
    rb28_rules_tick(t);
    assert(!strcmp(wifi.ap.password,ap_passwd) && !duration_us && deauths==4 && !rb28_temporary_wifi());
}

int main(void)
{
    config_round_trip();
    schedule();
    passwords();
    puts("Rules 2.8 driver simulation passed");
}
