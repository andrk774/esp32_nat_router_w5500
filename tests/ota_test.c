// Exercise the real OTA trial code with simulated flash, local AP and watchdog.
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "ota_trial.h"

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#include "esp_clk_tree.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/wdt_hal.h"
#include "wifi_config.h"

static const esp_partition_t slots[] = {{0x20000}, {0x420000}};
static const esp_partition_t *boot, *next;
static esp_ota_img_states_t images[2];
static esp_err_t state_error, confirm_error, rollback_error, clock_error;
static bool watchdog, corrupt_fallback;
static unsigned confirms, rollbacks, waits;
#if CONFIG_ROUTER_UNIVERSAL
static unsigned power_waits, ready_after;
static bool assets_valid;
bool rb_web_assets_valid(void) { return assets_valid; }
bool rb30_ota_power_ok(void) { return power_waits >= ready_after; }
#endif
static jmp_buf reboot;
static esp_netif_t lan;
static esp_netif_dhcp_status_t dhcp;
static uint32_t actual_ip;
uint32_t my_ap_ip;
bool ap_disabled;

const esp_partition_t *esp_ota_get_running_partition(void) { return &slots[0]; }
const esp_partition_t *esp_ota_get_boot_partition(void) { return boot; }
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *from)
{
    assert(!from || from == &slots[0]);
    return next;
}
esp_err_t esp_ota_get_state_partition(const esp_partition_t *p, esp_ota_img_states_t *state)
{
    assert(p == &slots[0] || p == &slots[1]);
    *state = images[p - slots];
    return state_error;
}
esp_err_t esp_ota_mark_app_valid_cancel_rollback(void)
{
    assert(watchdog && waits == 1 && !confirms && !rollbacks);
    ++confirms;
    if (!confirm_error) images[0] = ESP_OTA_IMG_VALID;
    return confirm_error;
}
_Noreturn void esp_restart(void) { longjmp(reboot, 1); }
bool esp_ota_check_rollback_is_possible(void)
{
    return next == &slots[1] && images[1] == ESP_OTA_IMG_VALID && !corrupt_fallback;
}
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot(void)
{
    assert(!confirms && !rollbacks);
    ++rollbacks;
    if (rollback_error) return rollback_error;
    if (!esp_ota_check_rollback_is_possible()) return ESP_ERR_OTA_ROLLBACK_FAILED;
    images[0] = ESP_OTA_IMG_INVALID;
    esp_restart();
}

esp_err_t esp_clk_tree_src_get_freq_hz(int clock, int precision, uint32_t *freq)
{
    assert(clock == SOC_MOD_CLK_RTC_SLOW && precision == ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED);
    *freq = 32768;
    return clock_error;
}
void wdt_hal_write_protect_disable(wdt_hal_context_t *wdt) { wdt->unlocked = true; }
void wdt_hal_write_protect_enable(wdt_hal_context_t *wdt) { wdt->unlocked = false; }
void wdt_hal_config_stage(wdt_hal_context_t *wdt, int stage, uint32_t ticks, int action)
{
    assert(wdt->unlocked && stage == WDT_STAGE0 && action == WDT_STAGE_ACTION_RESET_RTC);
    assert(ticks == 90 * 32768);
}
void wdt_hal_enable(wdt_hal_context_t *wdt) { assert(wdt->unlocked); watchdog = true; }
void wdt_hal_disable(wdt_hal_context_t *wdt) { assert(wdt->unlocked); watchdog = false; }
void vTaskDelay(unsigned ticks)
{
    assert(ota_trial_pending() && watchdog && !ota_trial_update_allowed());
#if CONFIG_ROUTER_UNIVERSAL
    if (ticks == pdMS_TO_TICKS(1000)) {
        assert(++power_waits <= 10);
        return;
    }
#endif
    assert(ticks == pdMS_TO_TICKS(15000));
    ++waits;
}

esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key)
{
    assert(!strcmp(key, "WIFI_AP_DEF"));
    return &lan;
}
bool esp_netif_is_netif_up(esp_netif_t *ap) { return ap->up; }
esp_err_t esp_netif_get_ip_info(esp_netif_t *ap, esp_netif_ip_info_t *info)
{
    assert(ap == &lan);
    info->ip.addr = actual_ip;
    return ESP_OK;
}
esp_err_t esp_netif_dhcps_get_status(esp_netif_t *ap, esp_netif_dhcp_status_t *status)
{
    assert(ap == &lan);
    *status = dhcp;
    return ESP_OK;
}

static void reset(esp_ota_img_states_t current)
{
    boot = &slots[0];
    next = &slots[1];
    images[0] = current;
    images[1] = ESP_OTA_IMG_VALID;
    state_error = confirm_error = rollback_error = clock_error = ESP_OK;
    confirms = rollbacks = waits = 0;
#if CONFIG_ROUTER_UNIVERSAL
    power_waits = ready_after = 0;
    assets_valid = true;
#endif
    watchdog = ap_disabled = corrupt_fallback = false;
    lan.up = true;
    actual_ip = my_ap_ip = 0x0104a8c0;
    dhcp = ESP_NETIF_DHCP_STARTED;
}

static void test_ordinary_boot(void)
{
    reset(ESP_OTA_IMG_VALID);
    ota_trial_begin();
    ota_trial_ready(false);
    assert(!waits && !watchdog && !rollbacks && !confirms);
    assert(!strcmp(ota_trial_status(), "valid") && ota_trial_update_allowed());
    state_error = ESP_FAIL;
    assert(!ota_trial_update_allowed());
    state_error = ESP_OK;
    boot = next; // already staged another image for reboot
    assert(!ota_trial_update_allowed());
    boot = next = &slots[0];
    assert(!ota_trial_update_allowed());
    next = NULL;
    assert(!ota_trial_update_allowed());

    reset(ESP_OTA_IMG_VALID);
    images[1] = ESP_OTA_IMG_ABORTED;
    ota_trial_begin();
    assert(!strcmp(ota_trial_status(), "rolled back") && ota_trial_update_allowed());
    images[1] = ESP_OTA_IMG_INVALID;
    ota_trial_begin();
    assert(!strcmp(ota_trial_status(), "rolled back") && ota_trial_update_allowed());
}

static void test_incompatible(void)
{
    reset(ESP_OTA_IMG_NEW);
    ota_trial_begin();
    ota_trial_ready(true);
    assert(!strcmp(ota_trial_status(), "bootloader incompatible"));
    assert(!ota_trial_update_allowed() && !watchdog && !confirms && !rollbacks);

    reset(ESP_OTA_IMG_PENDING_VERIFY);
    state_error = ESP_FAIL;
    ota_trial_begin();
    ota_trial_ready(true);
    assert(!strcmp(ota_trial_status(), "unknown") && !ota_trial_update_allowed());
    assert(!watchdog && !confirms && !rollbacks);
    state_error = ESP_OK;
    boot = next;
    ota_trial_begin();
    ota_trial_ready(true);
    assert(!watchdog && !confirms && !rollbacks && !ota_trial_update_allowed());
}

static void test_confirmation(void)
{
    for (int disabled = 0; disabled <= 1; ++disabled) {
        reset(ESP_OTA_IMG_PENDING_VERIFY);
        ap_disabled = disabled;
        lan.up = !disabled;
        ota_trial_begin();
        assert(watchdog && ota_trial_pending() && !ota_trial_update_allowed());
        assert(!strcmp(ota_trial_status(), "pending") && !confirms);
        ota_trial_ready(true);
        ota_trial_ready(false);
        assert(!watchdog && !ota_trial_pending() && ota_trial_update_allowed());
        assert(!strcmp(ota_trial_status(), "confirmed"));
        assert(confirms == 1 && !rollbacks);
    }
}

static void expect_restart(bool healthy)
{
    if (!setjmp(reboot)) {
        ota_trial_begin();
        ota_trial_ready(healthy);
        assert(0 && "failed trial must reboot");
    }
    assert(!ota_trial_update_allowed());
}

static void test_failure(void)
{
#if CONFIG_ROUTER_UNIVERSAL
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    assets_valid = false;
    ap_disabled = true;
    expect_restart(true);
    assert(rollbacks == 1 && waits == 1 && confirms == 0);
#endif
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    expect_restart(false);
    assert(rollbacks == 1 && !waits);
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    lan.up = false;
    expect_restart(true);
    assert(rollbacks == 1);
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    actual_ip = 0;
    expect_restart(true);
    assert(rollbacks == 1);
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    dhcp = ESP_NETIF_DHCP_STOPPED;
    expect_restart(true);
    assert(rollbacks == 1);

    reset(ESP_OTA_IMG_PENDING_VERIFY);
    rollback_error = ESP_FAIL;
    expect_restart(false);
    assert(rollbacks == 1);
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    clock_error = ESP_FAIL;
    expect_restart(true);
    assert(rollbacks == 1 && !waits);

    // A failed confirmation can leave the fallback as the active slot.
    // Never mark anything invalid in that case.
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    confirm_error = ESP_FAIL;
    expect_restart(true);
    assert(!rollbacks && confirms == 1);
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    ota_trial_begin();
    boot = next;
    if (!setjmp(reboot)) {
        ota_trial_ready(false);
        assert(0 && "changed boot partition must cause a restart");
    }
    assert(!rollbacks && !confirms);

    reset(ESP_OTA_IMG_PENDING_VERIFY);
    next = NULL;
    ota_trial_begin();
    ota_trial_ready(false);
    assert(!strcmp(ota_trial_status(), "no fallback"));
    assert(!watchdog && !confirms && !ota_trial_update_allowed());
}

static void test_trial_power_cycle(void)
{
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    ota_trial_begin();
    assert(watchdog && !ota_trial_update_allowed() && !confirms);
    // Power loss before confirmation. IDF marks the trial ABORTED, and
    // restarts from the old valid image (running partition always slots[0]).
    assert(images[0] == ESP_OTA_IMG_PENDING_VERIFY && images[1] == ESP_OTA_IMG_VALID);
    reset(ESP_OTA_IMG_VALID);
    images[1] = ESP_OTA_IMG_ABORTED;
    ota_trial_begin();
    ota_trial_ready(true);
    assert(!strcmp(ota_trial_status(),"rolled back") && !watchdog && !confirms);
    assert(ota_trial_update_allowed());

#if CONFIG_ROUTER_UNIVERSAL
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    ready_after = 20;
    expect_restart(true);
    assert(!confirms && !rollbacks && images[0] == ESP_OTA_IMG_PENDING_VERIFY);
    for (int corrupt = 0; corrupt <= 1; ++corrupt) {
        reset(ESP_OTA_IMG_PENDING_VERIFY);
        if (corrupt) corrupt_fallback = true;
        else next = NULL;
        ready_after = 20;
        if (setjmp(reboot)) assert(0 && "must keep recovery session open without a usable fallback");
        ota_trial_begin();
        ota_trial_ready(true);
        assert(!strcmp(ota_trial_status(), "no fallback") && ota_trial_pending());
        assert(!watchdog && !confirms && !rollbacks && !ota_trial_update_allowed());
        assert(images[0] == ESP_OTA_IMG_PENDING_VERIFY);
    }
    reset(ESP_OTA_IMG_PENDING_VERIFY);
    ready_after = 3;
    ota_trial_begin();
    ota_trial_ready(true);
    assert(power_waits == 3 && confirms == 1 && images[0] == ESP_OTA_IMG_VALID);
    // A reset after confirmation must not initiate another trial.
    ota_trial_begin();
    assert(!strcmp(ota_trial_status(),"valid") && ota_trial_update_allowed());
#endif
}
#endif

int main(void)
{
#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    test_ordinary_boot();
    test_incompatible();
    test_confirmation();
    test_failure();
    test_trial_power_cycle();
    puts("OTA trial tests passed");
#else
    ota_trial_begin();
    ota_trial_ready(false);
    assert(!ota_trial_pending() && !ota_trial_update_allowed());
    assert(!strcmp(ota_trial_status(), "disabled"));
    puts("OTA disabled test passed");
#endif
}
