// Reuse the in-memory NVS and power-cycle simulation from the trial suite.
static char path_a[128], path_b[128];
#define OTA_BACKUP_A path_a
#define OTA_BACKUP_B path_b
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type" // renamed main implicitly returns 0
#define main recovery_suite
#include "recovery_test.c"
#undef main
#pragma GCC diagnostic pop

int main(void)
{
    char dir[] = "/tmp/ota-test-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(snapshot, sizeof(snapshot), "%s/RBTRIAL.BIN", dir);
    snprintf(path_a, sizeof(path_a), "%s/RBOTA0.BIN", dir);
    snprintf(path_b, sizeof(path_b), "%s/RBOTA1.BIN", dir);
    boot();
    assert(!recovery_has_ota_backup() && recovery_allow_format());
    assert(recovery_restore_ota_backup() != ESP_OK);
    nvs_set_str(SETTINGS, "web_password", "test-only");
    nvs_set_blob(SETTINGS, "x27_test", "blob", 4);
    assert(recovery_backup_before_ota() == ESP_OK);
    assert(recovery_has_ota_backup() && !recovery_allow_format());
    assert(!recovery_pending() && !access(path_a, F_OK));
    nvs_set_str(SETTINGS, "web_password", "other");
    nvs_erase_key(SETTINGS, "x27_test");
    fail_key = OTA_MARKER;
    assert(recovery_backup_before_ota() != ESP_OK);
    boot();
    assert(recovery_restore_ota_backup() == ESP_OK);
    assert(recovery_pending() && recovery_backup_before_ota() != ESP_OK);
    boot();
    assert(!strcmp((char *)lookup(SETTINGS, "web_password")->data, "test-only"));
    assert(lookup(SETTINGS, "x27_test"));
    boot(); // No confirmation. Go back to the settings from after the OTA.
    assert(!strcmp((char *)lookup(SETTINGS, "web_password")->data, "other"));
    assert(!lookup(SETTINGS, "x27_test"));
    assert(recovery_restore_ota_backup() == ESP_OK);
    boot();
    assert(recovery_confirm() == ESP_OK && lookup(SETTINGS, "x27_test"));
    assert(recovery_backup_before_ota() == ESP_OK && access(path_a, F_OK));
    FILE *f = fopen(path_b, "wb");
    assert(f && fputs("[]", f) >= 0 && !fclose(f));
    assert(recovery_restore_ota_backup() != ESP_OK && !recovery_pending());
    assert(lookup(SETTINGS, "x27_test"));
    recovery_reset();
    assert(!recovery_has_ota_backup() && recovery_allow_format() && !rmdir(dir));
    puts("OTA backup, restore and failure tests passed");
}
