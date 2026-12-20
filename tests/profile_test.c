#include <stdio.h>
#include <assert.h>
#include "router_control.c"
#include "dns_filter_core.h"
char *ap_ssid="Home";
bool ap_disabled,client_stats_enabled;
uint8_t ap_nat_enabled,ap_known_only,ap_ssid_hidden;
uint32_t my_ap_ip;
static bool pending,fail;
static int saves;
static router_profile_t persisted;
static rb_options_t saved_options;
static bool admin, trial, writing;
static int begins,rollbacks,probes;
static char home_name[33];

bool rb27_roaming_blocked(void){return false;}
bool rb30_spend_blocked(void){return false;}
void rb30_resources_status(cJSON *root) { (void)root; }
void rb27_dashboard(cJSON *root){ (void)root; }
bool rb27_restart_pending(void){return false;}
bool rb27_update_busy(void){return false;}
bool rb27_safe_mode(void){return false;}
bool rb28_temporary_wifi(void){return false;}
bool rb27_mobile_blocked(void){return false;}
bool is_web_password_set(void){return admin;}
int set_web_password_hashed(const char *value){admin = strlen(value)>=8; return admin ? ESP_OK : ESP_FAIL;}
int save_ap_settings(const char *name,const char *pw){
    assert(strlen(pw)>=8);
    strcpy(home_name,name);
    return ESP_OK;
}
void rb_monitor_init(void) {}
void rb_monitor_status(cJSON *root) {}
void rb_online_status(cJSON *root) {}
void rb_online_start(const rb_options_t *o) {}
int rb_scan_request(void){probes++;return ESP_OK;}
int rb_check_updates(void){probes++;return ESP_OK;}
bool recovery_pending(void){return trial;}
int recovery_begin(void){assert(!writing); writing=true; begins++;return ESP_OK;}
int recovery_finish(int err){assert(writing); writing=false; if (err!=ESP_OK) rollbacks++;return err;}
int recovery_confirm(void){trial=false;return ESP_OK;}
void recovery_status(cJSON *root){}
int nvs_open(const char *ns,int mode,int*h){*h=1;return ESP_OK;}
int nvs_set_blob(int h,const char *k,const void *p,size_t len){
    if (fail) return ESP_FAIL;
    if (!strcmp(k,OPTIONS_KEY)){
        assert(len==sizeof(saved_options));memcpy(&saved_options,p,len);
    }else{
        assert(!strcmp(k,PROFILE_KEY) && len==sizeof(persisted));memcpy(&persisted,p,len);
    }
    return ESP_OK;
}
int nvs_get_blob(int h,const char *k,void *p,size_t *len){
    if (!strcmp(k,OPTIONS_KEY)){
        assert(*len==sizeof(saved_options));memcpy(p,&saved_options,*len);
    }else{
        assert(!strcmp(k,PROFILE_KEY) && *len==sizeof(persisted));memcpy(p,&persisted,*len);
    }
    return ESP_OK;
}
int nvs_commit(int h){saves++;return ESP_OK;}
void nvs_close(int h){}
bool dns_filter_validate(const char *s){return dns_valid_list(s);}
bool ota_trial_pending(void){return pending;}
const char *ota_trial_status(void){return "valid";}
int router_request(bool reset){return ESP_OK;}
cJSON *client_policy_list(void){return cJSON_CreateArray();}
int client_policy_set(const cJSON *p){return ESP_OK;}
void client_policy_init(void){}
int get_connected_clients(connected_client_t *c,int n){return n>0;}
int client_stats_get_all(client_stats_entry_t *o,int n){return 0;}
uint32_t dns_filter_blocked(void){return 7;}
void router_wan_status(cJSON *s, bool service){cJSON_AddBoolToObject(s,"internet",true);}
// Fail each cJSON allocation independently, including array creation and key copies.
static size_t calls, fail_at, outstanding;
static void *allocate(size_t bytes)
{
    if (++calls == fail_at) return NULL;
    void *p=malloc(bytes);
    if (p) ++outstanding;
    return p;
}
static void release(void *p)
{
    if (p) --outstanding;
    free(p);
}

static size_t check_allocations(bool service)
{
    cJSON_Hooks hooks={allocate,release};
    cJSON_InitHooks(&hooks);
    size_t total=0;
    for (fail_at=0; fail_at<=total; ++fail_at) {
        calls=0;
        cJSON *root=router_status(service);
        if (!fail_at) {
            total=calls;
            assert(cJSON_IsTrue(cJSON_GetObjectItem(root,"internet")));
            assert(cJSON_GetObjectItem(root,"uptime") && cJSON_GetObjectItem(root,"policies"));
            cJSON *settings=cJSON_GetObjectItem(root,"settings");
            assert(cJSON_GetObjectItem(settings,"backup") && cJSON_GetObjectItem(settings,"mobileLimit"));
            assert(!!cJSON_GetObjectItem(settings,"wifiSsid") == !service);
            assert(!!cJSON_GetObjectItem(root,"ssid") == !service);
            cJSON *client=cJSON_GetArrayItem(cJSON_GetObjectItem(root,"clients"),0);
            assert(cJSON_GetObjectItem(client,"mac") && cJSON_GetObjectItem(client,"rx"));
            assert(!!cJSON_GetObjectItem(client,"name") == !service);
        }
        cJSON_Delete(root);
        if (outstanding) fprintf(stderr,"Allocation %zu/%zu leaked %zu blocks\n",fail_at,total,outstanding);
        assert(!outstanding);
    }
    cJSON_InitHooks(NULL);
    return total;
}

static int run(const char *s){
    cJSON *o=cJSON_Parse(s);
    assert(o);
    bool reboot=true;
    int rc=router_action(o,&reboot);
    const char *action=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o,"action"));
    assert(reboot==(rc==ESP_OK && (!strcmp(action,"save") || !strcmp(action,"wizard"))));
    cJSON_Delete(o);
    return rc;
}
#define SAVE(fields) run("{\"action\":\"save\"," fields "}")
int main(void) {
    assert(!SAVE("\"mode\":\"eth\",\"backup\":\"ppp\",\"apn\":\"internet.test\",\"watchdog\":true"));
    assert(persisted.mode==WAN_ETH && persisted.backup==WAN_PPP && persisted.watchdog);
    assert(SAVE("\"mode\":\"wifi\",\"wifiOpen\":true,\"wifiSsid\":\"Upstream\",\"backup\":\"ppp\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"mode\":\"wifi\",\"wifiSsid\":\"WiFi\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"guest\":true,\"guestPassword\":\"tiny\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"guest\":true,\"guestPassword\":\"Password123\",\"guestSsid\":\"Home\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"guestMinutes\":1441")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"domains\":\"https://ads.example.org/\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"apn\":\"bad index\"")==ESP_ERR_INVALID_ARG);
    assert(saves==1);
    pending=true;
    assert(SAVE("\"mode\":\"eth\"")==ESP_ERR_INVALID_STATE);
    pending=false;fail=true;
    assert(SAVE("\"mode\":\"eth\"")==ESP_FAIL);
    fail=false;
    assert(!SAVE("\"mode\":\"wifi\",\"wifiSsid\":\"Testing\",\"wifiPassword\":\"%Header+123456\",\"tz\":\"MSK-3\",\"domains\":\"ads.example.org\""));
    router_load();
    int before_guest = saves;
    assert(SAVE("\"mode\":\"eth\",\"guest\":true,\"guestPassword\":\"PrivateTestGuest\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"domains\":\"new.test\",\"guest\":true,\"guestPassword\":\"PrivateTestGuest\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"smart\":true,\"guest\":true,\"guestPassword\":\"PrivateTestGuest\"")==ESP_ERR_INVALID_ARG);
    assert(saves==before_guest);
    assert(!SAVE("\"guest\":true,\"guestPassword\":\"PrivateTestGuest\",\"guestMinutes\":60"));
    router_load();
    assert(router_guest_active() && !persisted.guest && delay==3600000000ull);
    assert(SAVE("\"mode\":\"eth\"")==ESP_ERR_INVALID_ARG);
    router_load();
    assert(!router_guest_active() && router_wifi_primary());
    assert(!SAVE("\"wifiPassword\":\"\",\"guestPassword\":\"\""));
    assert(!strcmp(persisted.wifi_password,"%Header+123456") && !strcmp(persisted.guest_password,"PrivateTestGuest"));
    cJSON *root=router_status(false);char *text=cJSON_PrintUnformatted(root);
    assert(strstr(text,"Testing") && !strstr(text,"Header") && !strstr(text,"PrivateTestGuest"));
    assert(strstr(text,"ads.example.org") && strstr(text,"MSK-3"));
    cJSON_Delete(root); free(text);
    assert(rollbacks==1 && !writing);
    assert(SAVE("\"mobileLimit\":1.1")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"rebootTime\":\"24:01\"")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"telegramEnabled\":true")==ESP_ERR_INVALID_ARG);
    assert(SAVE("\"telegramToken\":\"000000:simulated\",\"telegramChat\":\"-10\"")==ESP_ERR_INVALID_ARG);
    assert(run("{\"action\":\"wizard\",\"apSsid\":\"MyAP\",\"apPassword\":\"example-1\",\"adminPassword\":\"abc\"}")==ESP_ERR_INVALID_ARG);
    assert(!run("{\"action\":\"wizard\",\"apSsid\":\"MyAP\",\"apPassword\":\"example-1\",\"adminPassword\":\"example-2\",\"mode\":\"eth\"}"));
    assert(!strcmp(home_name,"MyAP") && admin);
    assert(run("{\"action\":\"wizard\",\"apSsid\":\"MyAP\",\"apPassword\":\"example-1\",\"adminPassword\":\"example-2\"}")==ESP_ERR_INVALID_ARG);
    assert(!SAVE("\"smart\":true,\"mobileLimit\":5120,\"rebootTime\":\"04:20\",\"telegramEnabled\":true,\"telegramToken\":\"000000:simulated\",\"telegramChat\":\"-1023456789\""));
    router_load();
    assert(rb_smart_enabled() && rb_mobile_limit_mib()==5120 && rb_reboot_minute()==260);
    assert(SAVE("\"telegramChat\":\"-abc\"")==ESP_ERR_INVALID_ARG);
    root=router_status(false);text=cJSON_PrintUnformatted(root);
    assert(strstr(text,"04:20") && strstr(text,"\"telegramConfigured\":true"));
    assert(!strstr(text,"simulated") && !strstr(text,"1023456789") && !strstr(text,"example-"));
    cJSON_Delete(root);free(text);
    trial=true;
    int old_begins=begins;
    assert(SAVE("\"mode\":\"eth\"")==ESP_ERR_INVALID_STATE && begins==old_begins);
    assert(!run("{\"action\":\"confirm\"}") && !trial);
    assert(!run("{\"action\":\"updates\"}"));
    assert(!run("{\"action\":\"scan\"}") && probes==2);
    size_t full=check_allocations(false), compact=check_allocations(true);
    printf("Status fixture cJSON allocations: %zu dashboard, %zu service\n",full,compact);
    assert(compact<full);
    puts("Router profile integration: PASS");
}
