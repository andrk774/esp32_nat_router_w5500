#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include "cJSON.h"
#include <stdlib.h>
#include <time.h>
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "router_globals.h"
#include "router_settings.h"
#include "router_runtime.h"
#include "client_policy.h"
#include "ota_trial.h"

#define PROFILE_KEY "router_v1"
router_profile_t router_profile = {
    .version = 1, .mode = WAN_ETH, .guest_minutes = 60, .guest_ssid = "Router Guest"
};
bool router_services_ok = true;

bool router_usb_primary(void) { return router_profile.mode >= WAN_PPP; }
bool router_wifi_primary(void) { return router_profile.mode == WAN_WIFI; }
bool router_guest_active(void) { return router_profile.guest; }
const char *router_guest_password(void) { return router_profile.guest_password; }

static esp_err_t store_profile(const router_profile_t *p)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, PROFILE_KEY, p, sizeof(*p));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static bool valid_profile(const router_profile_t *p)
{
    if (p->version != 1 || !wan_config_valid(p->mode,p->backup) ||
        p->guest_minutes < 5 || p->guest_minutes > 1440) return false;
#define TERMINATED(field) memchr(p->field, 0, sizeof(p->field))
    if (!TERMINATED(wifi_ssid) || !TERMINATED(wifi_password) || !TERMINATED(apn) ||
        !TERMINATED(guest_ssid) || !TERMINATED(guest_password) || !TERMINATED(tz) ||
        !TERMINATED(domains)) return false;
#undef TERMINATED
    if (p->mode == WAN_WIFI && (!p->wifi_ssid[0] ||
        (!p->wifi_open && strlen(p->wifi_password) < 8))) return false;
    if (p->guest && (!p->guest_ssid[0] || strlen(p->guest_password) < 8 ||
                     !strcmp(p->guest_ssid,ap_ssid))) return false;
    if (strspn(p->apn, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") != strlen(p->apn))
        return false;
    for (const char *c = p->tz; *c; ++c) if (*c < ' ' || *c > '~') return false;
    return dns_filter_validate(p->domains);
}

static void guest_expired(void *arg)
{
    esp_restart();
}

static bool start_guest_timer(uint16_t minutes)
{
    esp_timer_handle_t timer;
    const esp_timer_create_args_t args = {.name="guest_expiry", .callback=guest_expired};
    if (esp_timer_create(&args,&timer)!=ESP_OK) return false;
    if (esp_timer_start_once(timer,(uint64_t)minutes*60000000)==ESP_OK) return true;
    esp_timer_delete(timer);
    return false;
}

void router_load(void)
{
    router_profile_t *p = malloc(sizeof(*p));
    size_t n = sizeof(*p);
    nvs_handle_t h;
    if (p && nvs_open(PARAM_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        esp_err_t err = nvs_get_blob(h, PROFILE_KEY, p, &n);
        nvs_close(h);
        if (err == ESP_OK && n == sizeof(*p) && valid_profile(p)) router_profile = *p;
    }
    free(p);
    p = &router_profile;
    if (p->guest) {
        // Consume the one-shot flag before starting the guest. Every reboot
        // returns to the normal AP, even with no clock or Internet access.
        p->guest = 0;
        if (store_profile(p) == ESP_OK && start_guest_timer(p->guest_minutes)) {
            p->guest = 1;
            ap_disabled = false;
            ap_nat_enabled = true;
            ap_known_only = false;
            ap_ssid_hidden = false;
        }
    }
    if (*p->tz) {
        setenv("TZ",p->tz,1);
        tzset();
    } else if (getenv("TZ")) {
        strlcpy(p->tz,getenv("TZ"),sizeof(p->tz));
    }
    client_stats_enabled = true;
    client_policy_init();
}

static bool field(const cJSON *body, const char *key, char *dst, size_t size, bool keep_empty)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body,key);
    if (!v) return true;
    if (!cJSON_IsString(v) || strlen(v->valuestring) >= size) return false;
    if (!keep_empty || v->valuestring[0]) strlcpy(dst,v->valuestring,size);
    return true;
}

static bool flag(const cJSON *body, const char *key, uint8_t *value)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body,key);
    if (!v) return true;
    if (!cJSON_IsBool(v)) return false;
    *value = cJSON_IsTrue(v);
    return true;
}

static esp_err_t save_settings(const cJSON *body, router_profile_t *p)
{
    *p = router_profile;
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body,"mode");
    if (v) p->mode = wan_parse(cJSON_GetStringValue(v));
    v = cJSON_GetObjectItemCaseSensitive(body,"backup");
    if (v) p->backup = wan_parse(cJSON_GetStringValue(v));
    v = cJSON_GetObjectItemCaseSensitive(body,"guestMinutes");
    if (v) {
        if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valueint<5 || v->valueint>1440)
            return ESP_ERR_INVALID_ARG;
        p->guest_minutes = v->valueint;
    }
#define FIELD(key,member,keep) field(body,key,p->member,sizeof(p->member),keep)
    if (!FIELD("apn",apn,false) || !FIELD("wifiSsid",wifi_ssid,false) ||
        !FIELD("wifiPassword",wifi_password,true) || !FIELD("guestSsid",guest_ssid,false) ||
        !FIELD("guestPassword",guest_password,true) || !FIELD("domains",domains,false) ||
        !FIELD("tz",tz,false) || !flag(body,"guest",&p->guest) ||
        !flag(body,"wifiOpen",&p->wifi_open) || !flag(body,"watchdog",&p->watchdog) ||
        !flag(body,"adblock",&p->adblock)) return ESP_ERR_INVALID_ARG;
#undef FIELD
    if (p->wifi_open) memset(p->wifi_password,0,sizeof(p->wifi_password));
    if (!valid_profile(p)) return ESP_ERR_INVALID_ARG;
    return store_profile(p);
}

esp_err_t router_action(const cJSON *body, bool *reboot)
{
    *reboot = false;
    const char *action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body,"action"));
    if (!action || router_guest_active()) return ESP_ERR_INVALID_ARG;
    if (!strcmp(action,"diagnose")) return router_request(false);
    if (!strcmp(action,"restartModem")) return router_request(true);
    if (!strcmp(action,"policy")) return client_policy_set(body);
    if (strcmp(action,"save")) return ESP_ERR_INVALID_ARG;
    if (ota_trial_pending()) return ESP_ERR_INVALID_STATE;
    router_profile_t *next = malloc(sizeof(*next));
    if (!next) return ESP_ERR_NO_MEM;
    esp_err_t err = save_settings(body,next);
    free(next);
    *reboot = err == ESP_OK;
    return err;
}

static void add_clients(cJSON *root)
{
    connected_client_t list[AP_MAX_CONNECTIONS] = {0};
    client_stats_entry_t stats[CLIENT_STATS_MAX];
    int count = get_connected_clients(list,AP_MAX_CONNECTIONS);
    int nstats = client_stats_get_all(stats,CLIENT_STATS_MAX);
    cJSON *items = cJSON_AddArrayToObject(root,"clients");
    for (int i=0;i<count;i++) {
        cJSON *cl = cJSON_CreateObject();
        if (!cl) break;
        cJSON_AddItemToArray(items,cl);
        const uint8_t *m = list[i].mac;
        char mac[18], ip[16] = "";
        snprintf(mac,sizeof(mac),"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);
        if (list[i].has_ip) inet_ntop(AF_INET,&list[i].ip,ip,sizeof(ip));
        cJSON_AddStringToObject(cl,"name",list[i].name);
        cJSON_AddStringToObject(cl,"mac",mac);
        cJSON_AddStringToObject(cl,"ip",ip);
        uint64_t rx=0,tx=0;
        for (int j=0;j<nstats;j++) if (!memcmp(m,stats[j].mac,6)) {
            rx=stats[j].bytes_sent;
            tx=stats[j].bytes_received;
            break;
        }
        cJSON_AddNumberToObject(cl,"rx",rx);
        cJSON_AddNumberToObject(cl,"tx",tx);
    }
}

cJSON *router_status(void)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;
    char ip[16];
    inet_ntop(AF_INET,&my_ap_ip,ip,sizeof(ip));
    cJSON_AddStringToObject(root,"apIp",ip);
    cJSON_AddStringToObject(root,"ssid",router_guest_active()?router_profile.guest_ssid:ap_ssid);
    cJSON_AddStringToObject(root,"version",esp_app_get_description()->version);
    cJSON_AddStringToObject(root,"ota",ota_trial_status());
    cJSON_AddNumberToObject(root,"uptime",esp_timer_get_time()/1000000);
    cJSON_AddNumberToObject(root,"blockedDns",dns_filter_blocked());
    cJSON_AddBoolToObject(root,"clock",time(NULL) >= 1704067200);
    const router_profile_t *p = &router_profile;
    cJSON *cfg = cJSON_AddObjectToObject(root,"settings");
    cJSON_AddStringToObject(cfg,"mode",wan_name(p->mode));
    cJSON_AddStringToObject(cfg,"backup",wan_name(p->backup));
    cJSON_AddStringToObject(cfg,"apn",p->apn);
    cJSON_AddBoolToObject(cfg,"watchdog",p->watchdog);
    cJSON_AddStringToObject(cfg,"wifiSsid",p->wifi_ssid);
    cJSON_AddBoolToObject(cfg,"wifiOpen",p->wifi_open);
    cJSON_AddStringToObject(cfg,"guestSsid",p->guest_ssid);
    cJSON_AddBoolToObject(cfg,"guest",p->guest);
    cJSON_AddNumberToObject(cfg,"guestMinutes",p->guest_minutes);
    cJSON_AddBoolToObject(cfg,"adblock",p->adblock);
    cJSON_AddStringToObject(cfg,"domains",p->domains);
    cJSON_AddStringToObject(cfg,"tz",p->tz);
    add_clients(root);
    cJSON_AddItemToObject(root,"policies",client_policy_list());
    router_wan_status(root);
    return root;
}
#endif
