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
int nvs_open(const char *ns,int mode,int*h){*h=1;return ESP_OK;}
int nvs_set_blob(int h,const char *k,const void *p,size_t len){
    assert(len==sizeof(persisted));
    if (fail) return ESP_FAIL;
    memcpy(&persisted,p,len);
    return ESP_OK;
}
int nvs_get_blob(int h,const char *k,void *p,size_t *len){memcpy(p,&persisted,*len);return ESP_OK;}
int nvs_commit(int h){saves++;return ESP_OK;}
void nvs_close(int h){}
bool dns_filter_validate(const char *s){return dns_valid_list(s);}
bool ota_trial_pending(void){return pending;}
const char *ota_trial_status(void){return "valid";}
int router_request(bool reset){return ESP_OK;}
cJSON *client_policy_list(void){return cJSON_CreateArray();}
int client_policy_set(const cJSON *p){return ESP_OK;}
void client_policy_init(void){}
int get_connected_clients(connected_client_t *c,int n){return 0;}
int client_stats_get_all(client_stats_entry_t *o,int n){return 0;}
uint32_t dns_filter_blocked(void){return 7;}
void router_wan_status(cJSON *s){}
static int run(const char *s){
    cJSON *o=cJSON_Parse(s);
    assert(o);
    bool reboot=true;
    int rc=router_action(o,&reboot);
    assert(reboot==(rc==ESP_OK));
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
    assert(!SAVE("\"mode\":\"wifi\",\"wifiSsid\":\"Testing\",\"wifiPassword\":\"%Header+123456\",\"guest\":true,\"guestPassword\":\"PrivateTestGuest\",\"guestMinutes\":60,\"tz\":\"MSK-3\",\"domains\":\"ads.example.org\""));
    router_load();
    assert(router_guest_active() && !persisted.guest && delay==3600000000ull);
    assert(SAVE("\"mode\":\"eth\"")==ESP_ERR_INVALID_ARG);
    router_load();
    assert(!router_guest_active() && router_wifi_primary());
    assert(!SAVE("\"wifiPassword\":\"\",\"guestPassword\":\"\""));
    assert(!strcmp(persisted.wifi_password,"%Header+123456") && !strcmp(persisted.guest_password,"PrivateTestGuest"));
    cJSON *root=router_status();char *text=cJSON_PrintUnformatted(root);
    assert(strstr(text,"Testing") && !strstr(text,"Header") && !strstr(text,"PrivateTestGuest"));
    assert(strstr(text,"ads.example.org") && strstr(text,"MSK-3"));
    cJSON_Delete(root); free(text);
    puts("Router profile integration: PASS");
}
