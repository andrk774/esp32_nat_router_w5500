#include "sdkconfig.h"
#include "ota_trial.h"

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#include <stddef.h>
#include <stdatomic.h>
#include "esp_clk_tree.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/wdt_hal.h"
#include "wifi_config.h"
#if CONFIG_ROUTER_UNIVERSAL
#include "rb27.h"
#include "http_server.h"
#endif

#define TRIAL_TIMEOUT_S 90
#define SETTLE_MS 15000

static const char *TAG = "ota_trial";
enum trial_state {
    UNKNOWN, VALID, PENDING, CONFIRMED, ROLLED_BACK, ROLLING_BACK, NO_FALLBACK, INCOMPATIBLE
};
static _Atomic enum trial_state state;

const char *ota_trial_status(void)
{
    static const char *const names[] = {
        [UNKNOWN] = "unknown", [VALID] = "valid", [PENDING] = "pending",
        [CONFIRMED] = "confirmed", [ROLLED_BACK] = "rolled back",
        [ROLLING_BACK] = "rolling back", [NO_FALLBACK] = "no fallback",
        [INCOMPATIBLE] = "bootloader incompatible"
    };
    return names[state];
}

bool ota_trial_pending(void)
{
    enum trial_state s = state;
    return s == PENDING || s == ROLLING_BACK || s == NO_FALLBACK;
}

static bool selected_image(esp_ota_img_states_t *image)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    return running && boot && running->address == boot->address &&
           esp_ota_get_state_partition(running, image) == ESP_OK;
}

bool ota_trial_update_allowed(void)
{
    enum trial_state s = state;
    if (s != VALID && s != CONFIRMED && s != ROLLED_BACK) return false;
    // Recheck flash before overwriting any slot. An earlier upload may
    // already have selected the other image and be awaiting reboot.
    esp_ota_img_states_t image;
    if (!selected_image(&image) || image != ESP_OTA_IMG_VALID) return false;
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    return next && next->address != esp_ota_get_running_partition()->address;
}

// Use the RTC watchdog independently of the scheduler and the regular task
// watchdog. Resetting with PENDING_VERIFY still set triggers IDF rollback.
static bool arm_watchdog(void)
{
    uint32_t hz;
    if (esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_RTC_SLOW,
            ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &hz) != ESP_OK || !hz) {
        return false;
    }
    wdt_hal_context_t wdt = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&wdt);
    wdt_hal_config_stage(&wdt, WDT_STAGE0, hz * TRIAL_TIMEOUT_S, WDT_STAGE_ACTION_RESET_RTC);
    wdt_hal_enable(&wdt);
    wdt_hal_write_protect_enable(&wdt);
    return true;
}

static void stop_watchdog(void)
{
    wdt_hal_context_t wdt = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&wdt);
    wdt_hal_disable(&wdt);
    wdt_hal_write_protect_enable(&wdt);
}

static void keep_recovery_session(void)
{
    stop_watchdog();
    state = NO_FALLBACK;
    ESP_LOGE(TAG, "No bootable fallback. Keeping this session open for recovery");
}

static void reject_trial(void)
{
    state = ROLLING_BACK;
    ESP_LOGE(TAG, "Trial failed, reverting to previous firmware");
    // IDF verifies the fallback image before invalidating the running slot.
    esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
    if (err == ESP_ERR_OTA_ROLLBACK_FAILED) {
        keep_recovery_session();
        return;
    }
    // If writing otadata failed, leave the decision to the bootloader.
    ESP_LOGE(TAG, "Could not record rollback (%d), restarting", err);
    esp_restart();
}

void ota_trial_begin(void)
{
    state = UNKNOWN;
    esp_ota_img_states_t image;
    if (!selected_image(&image)) {
        ESP_LOGW(TAG, "Cannot verify running OTA slot, uploads disabled");
        return;
    }
    if (image == ESP_OTA_IMG_NEW) {
        // A rollback-enabled bootloader changes NEW to PENDING_VERIFY before
        // launching the image. The IDF version alone cannot prove support.
        state = INCOMPATIBLE;
        ESP_LOGE(TAG, "Missing OTA trial transition. Flash the matching bootloader over USB");
    } else if (image == ESP_OTA_IMG_VALID) {
        const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
        esp_ota_img_states_t previous;
        if (next && esp_ota_get_state_partition(next, &previous) == ESP_OK &&
                (previous == ESP_OTA_IMG_ABORTED || previous == ESP_OTA_IMG_INVALID)) {
            state = ROLLED_BACK;
            ESP_LOGW(TAG, "Previous OTA trial failed, running the fallback image");
        } else {
            state = VALID;
        }
    } else if (image == ESP_OTA_IMG_PENDING_VERIFY) {
        state = PENDING;
        if (!arm_watchdog()) {
            ESP_LOGE(TAG, "Cannot arm trial watchdog");
            reject_trial();
            return;
        }
        ESP_LOGI(TAG, "OTA trial started, watchdog timeout %d s", TRIAL_TIMEOUT_S);
    }
}

static bool lan_healthy(void)
{
    // Looking up the handle also exercises lwIP. This router creates the AP
    // netif even when the user has deliberately disabled the AP.
    esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!ap) return false;
    if (ap_disabled) return true;
    esp_netif_ip_info_t info;
    esp_netif_dhcp_status_t dhcp;
    return esp_netif_is_netif_up(ap) &&
           esp_netif_get_ip_info(ap, &info) == ESP_OK &&
           info.ip.addr != 0 && info.ip.addr == my_ap_ip &&
           esp_netif_dhcps_get_status(ap, &dhcp) == ESP_OK &&
           dhcp == ESP_NETIF_DHCP_STARTED;
}

void ota_trial_ready(bool healthy)
{
    if (state != PENDING) return;
    if (healthy) {
        vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));
#if CONFIG_ROUTER_UNIVERSAL
        // The power monitor starts with local services. Give it a bounded
        // settling period within the 90 s trial watchdog.
        for (unsigned i = 0; i < 10 && !rb30_ota_power_ok(); ++i)
            vTaskDelay(pdMS_TO_TICKS(1000));
#endif
        healthy = lan_healthy();
#if CONFIG_ROUTER_UNIVERSAL
        // A trial may boot with the web service disabled. Check its files too.
        if (!rb_web_assets_valid()) {
            ESP_LOGE(TAG, "Embedded UI verification failed");
            healthy = false;
        }
#endif
    }
    // IDF marks the selected slot, which must still be this trial image.
    esp_ota_img_states_t image;
    if (!selected_image(&image) || image != ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGE(TAG, "OTA metadata changed during validation, restarting");
        esp_restart();
    }
#if CONFIG_ROUTER_UNIVERSAL
    if (!rb30_ota_power_ok()) {
        // Validate the fallback without writing otadata. Leave PENDING_VERIFY
        // intact so only the bootloader records the rollback on restart.
        if (!esp_ota_check_rollback_is_possible()) {
            keep_recovery_session();
            return;
        }
        state = ROLLING_BACK;
        ESP_LOGE(TAG, "Unsafe power during OTA trial, restarting for rollback");
        esp_restart();
    }
#endif
    if (!healthy) {
        reject_trial();
        return;
    }
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err != ESP_OK) {
        // Erasing the trial metadata may have succeeded before writing it
        // failed. An invalidation here could then target the fallback slot.
        ESP_LOGE(TAG, "OTA confirmation failed (%d), restarting", err);
        esp_restart();
    }
    stop_watchdog();
    state = CONFIRMED;
    ESP_LOGI(TAG, "OTA trial passed, firmware confirmed");
}

#else
void ota_trial_begin(void) {}
void ota_trial_ready(bool healthy) { (void)healthy; }
bool ota_trial_pending(void) { return false; }
bool ota_trial_update_allowed(void) { return false; }
const char *ota_trial_status(void) { return "disabled"; }
#endif
