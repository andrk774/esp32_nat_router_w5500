#include <stdatomic.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "nvs.h"
#include "recovery.h"
#include "router_config.h"
#include "router_runtime.h"
#include "ota_trial.h"
#include "rb27.h"
#include "rb31_diag.h"
#include "rb32_guard.h"
#include "rb30_resources.h"
#include "rb30_integrity.h"
#include "rb27_rules.h"
#include "rb27_modem.h"

static RTC_NOINIT_ATTR struct {uint32_t marker, failures;} crashes;
static bool safe, restart_after_write;
static esp_timer_handle_t reboot_timer, healthy_timer;
static atomic_int preferred=ATOMIC_VAR_INIT(-1);
static void restart(void *arg) { esp_restart(); }
static void mark_healthy(void *arg) { crashes.failures=0; }

bool rb27_safe_mode(void) { return safe; }
void rb27_request_reboot(void) { restart_after_write=true; }
bool rb27_restart_pending(void) { return reboot_timer && esp_timer_is_active(reboot_timer); }
void rb27_reboot(void)
{
    if (reboot_timer && !rb_trial_pending()) {
        if (rb32_ap_failed()) rb32_emergency(true);
        esp_timer_start_once(reboot_timer,2000000);
    }
}
void rb27_reboot_after_update(void)
{
    if (reboot_timer) esp_timer_start_once(reboot_timer,2000000);
}
void rb27_boot(void)
{
    esp_reset_reason_t r=esp_reset_reason();
    const uint32_t marker=0x52423237;
    bool crash=r==ESP_RST_PANIC || r==ESP_RST_INT_WDT || r==ESP_RST_TASK_WDT || r==ESP_RST_WDT;
    crashes.failures=boot_failures(crashes.marker==marker ? crashes.failures : 0, crash);
    crashes.marker=marker;
    safe=crashes.failures>=3;
    const esp_timer_create_args_t delayed={.name="rb_restart",.callback=restart};
    const esp_timer_create_args_t clean={.name="rb_healthy",.callback=mark_healthy};
    ESP_ERROR_CHECK(esp_timer_create(&delayed,&reboot_timer));
    if (esp_timer_create(&clean,&healthy_timer)==ESP_OK)
        esp_timer_start_once(healthy_timer,90000000);
    rb27_system_init();
    rb31_init();
    rb32_guard_init();
    rb27_modem_policy_init();
    rb27_radio_init();
    rb30_power_init();
    rb27_maintenance_init();
}

bool rb28_record_absent(const char *key)
{
    nvs_handle_t h;
    if (!key || strncmp(key,"x27_",4)) return false;
    esp_err_t err=nvs_open(PARAM_NAMESPACE,NVS_READONLY,&h);
    if (err!=ESP_OK) return err==ESP_ERR_NVS_NOT_FOUND;
    size_t n=0;
    err=nvs_get_blob(h,key,NULL,&n);
    nvs_close(h);
    return err==ESP_ERR_NVS_NOT_FOUND;
}

bool rb27_load_record(const char *key, void *data, size_t size)
{
    nvs_handle_t h;
    if (!data || !key || !size || strncmp(key,"x27_",4) ||
        nvs_open(PARAM_NAMESPACE,NVS_READONLY,&h)!=ESP_OK) return false;
    size_t n=0;
    bool success=nvs_get_blob(h,key,NULL,&n)==ESP_OK && n==size &&
        nvs_get_blob(h,key,data,&n)==ESP_OK && n==size;
    nvs_close(h);
    return success;
}

esp_err_t rb27_save_record(const char *key, const void *data, size_t size)
{
    if (!key || strncmp(key,"x27_",4) || !data || !size || strlen(key)>15)
        return ESP_ERR_INVALID_ARG;
    if (rb_trial_pending()) return ESP_ERR_INVALID_STATE;
    esp_err_t err=recovery_begin();
    if (err!=ESP_OK) return err;
    nvs_handle_t h;
    err=nvs_open(PARAM_NAMESPACE,NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_blob(h,key,data,size);
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    err=recovery_finish(err);
    if (err==ESP_OK) rb27_request_reboot();
    return err;
}

void rb27_toggle_wan(void)
{
    if (!router_profile.backup || rb_trial_pending() || safe || rb27_mobile_blocked()) return;
    atomic_store(&preferred,rb27_mobile_only()?0:1);
}
void rb27_clear_preference(void) { atomic_store(&preferred,-1); }
int rb27_preference(void) { return atomic_load(&preferred); }

typedef struct {
    const char *name;
    void (*status)(cJSON *);
    esp_err_t (*action)(const char *,const cJSON *,cJSON *);
} module_t;
#define ENTRY(name) {#name,rb27_##name##_status,rb27_##name##_action},
static const module_t modules[]={ RB27_MODULES(ENTRY) };
#undef ENTRY
// Network and Telegram initialize at their respective service startup.
void rb27_init(void)
{
    rb27_health_init();
    rb27_update_init();
    rb27_access_init();
    if (!safe && !rb27_mini()) {
        rb27_hardware_init();
        rb27_modem_init();
        rb27_routes_init();
    }
}

static bool available(const char *name)
{
    return !strcmp(name,"health") || !strcmp(name,"access") || !strcmp(name,"maintenance") || !strcmp(name,"system") || !strcmp(name,"update") || (!safe && !rb27_mini());
}

cJSON *rb27_status(bool service)
{
    cJSON *root=cJSON_CreateObject();
    if (!root) return NULL;
    for (size_t i=0;i<sizeof(modules)/sizeof(*modules);i++) {
        const module_t *m=&modules[i];
        if (!available(m->name)) continue;
        // Keep family, sensors and radio even on restricted polls: all three
        // contribute to rb30_integrity before access filtering.
        if (service && strcmp(m->name,"hardware") && strcmp(m->name,"modem") &&
            strcmp(m->name,"health") && strcmp(m->name,"update") &&
            strcmp(m->name,"family") && strcmp(m->name,"sensors") && strcmp(m->name,"radio")) continue;
        if (rb30_light() && !rb30_keep_panel(m->name)) continue;
        cJSON *obj=cJSON_AddObjectToObject(root,m->name);
        if (!obj) continue;
        if (service && m->status==rb27_health_status) rb31_health_status(obj,true);
        else m->status(obj);
        if (!service && m->status==rb27_health_status) {
            int8_t power;
            if (esp_wifi_get_max_tx_power(&power)==ESP_OK)
                cJSON_AddNumberToObject(obj,"wifiTxQdbm",power);
        }
    }
    rb30_integrity(root);
    return root;
}

esp_err_t rb27_action(const cJSON *in, cJSON *out, bool *reboot)
{
    *reboot=false;
    restart_after_write=false;
    if (router_guest_active() || rb_trial_pending() || esp_timer_is_active(reboot_timer))
        return ESP_ERR_INVALID_STATE;
    const char *module=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"module"));
    const char *op=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"op"));
    if (!module || !op || !available(module)) return ESP_ERR_INVALID_ARG;
    for (size_t i=0;i<sizeof(modules)/sizeof(*modules);i++) {
        if (strcmp(modules[i].name,module)) continue;
        esp_err_t err=modules[i].action(op,in,out);
        *reboot=restart_after_write;
        return err;
    }
    return ESP_ERR_INVALID_ARG;
}
