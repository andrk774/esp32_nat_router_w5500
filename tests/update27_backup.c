// Reuse the in-memory NVS and power-cycle simulation from the trial suite.
static char path_a[128], path_b[128], directory[110];
#define MANUAL_DIR directory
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
    strcpy(directory,dir);
    boot();
    assert(!recovery_has_ota_backup() && recovery_allow_format());
    assert(recovery_restore_ota_backup() != ESP_OK);
    nvs_set_str(SETTINGS, "web_password", "test-only");
    nvs_set_blob(SETTINGS, "x27_test", "blob", 4);
    for (unsigned i=0;i<3;++i) {
        assert(!recovery_has_version(i));
        assert(recovery_version(i,false)==ESP_OK && recovery_has_version(i));
    }
    assert(recovery_version(3,false)!=ESP_OK);
    nvs_set_str(SETTINGS,"web_password","revision");
    unsigned items=0;
    assert(recovery_rehearse(0,&items)==ESP_OK && items==2);
    assert(!strcmp((char*)lookup(SETTINGS,"web_password")->data,"revision"));
    assert(!recovery_pending() && recovery_rehearse(3,&items)!=ESP_OK);
    fail_key="copy1";
    assert(recovery_version(0,false)!=ESP_OK);
    assert(recovery_version(0,true)==ESP_OK);
    boot();
    assert(recovery_confirm()==ESP_OK);
    assert(!strcmp((char *)lookup(SETTINGS,"web_password")->data,"test-only"));
    assert(recovery_backup_before_ota() == ESP_OK);
    FILE *stored=fopen(path_a,"rb");
    unsigned char cipher[1024];
    assert(stored);
    size_t n=fread(cipher,1,sizeof(cipher),stored);
    fclose(stored);
    assert(n>SEALED_EXTRA && !memcmp(cipher,FILE_MAGIC,8));
    for (size_t i=0;i+9<=n;i++) assert(memcmp(cipher+i,"test-only",9));
    // A recomputed CRC cannot authenticate a changed ciphertext.
    char temp[144];
    version_path(temp,sizeof(temp),2,1);
    stored=fopen(temp,"rb");
    n=fread(cipher,1,sizeof(cipher),stored);
    fclose(stored);
    cipher[n-2]^=1;
    stored=fopen(temp,"wb");
    assert(fwrite(cipher,1,n,stored)==n && !fclose(stored));
    assert(write_marker("copy3",(UINT64_C(1)<<32)|esp_crc32_le(0,cipher,n))==ESP_OK);
    assert(recovery_rehearse(2,&items)!=ESP_OK && !recovery_pending());
    assert(recovery_version(2,true)!=ESP_OK && !recovery_pending());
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
    // A 2.7 plaintext restore point can differ from the current settings.
    char *legacy=recovery_export(true);
    assert(legacy);
    f=fopen(path_b,"wb");
    assert(f && fputs(legacy,f)>=0 && !fclose(f));
    uint64_t old=(UINT64_C(2)<<32)|esp_crc32_le(0,(const uint8_t*)legacy,strlen(legacy));
    free(legacy);
    assert(write_marker(OTA_MARKER,old)==ESP_OK);
    nvs_set_str(SETTINGS,"web_password","after-upgrade");
    ota=true;
    assert(recovery_migrate_ota()!=ESP_OK);
    ota=false;
    fail_key=OTA_MARKER;
    assert(recovery_migrate_ota()!=ESP_OK);
    uint64_t marker=0;
    assert(read_marker(OTA_MARKER,&marker)==ESP_OK && marker==old && !access(path_b,F_OK));
    assert(recovery_migrate_ota()==ESP_OK && access(path_b,F_OK));
    assert(recovery_migrate_ota()==ESP_OK);
    assert(read_marker(OTA_MARKER,&marker)==ESP_OK && (marker>>32)==1);
    cJSON *copy=read_snapshot(path_a,(uint32_t)marker,false);
    assert(copy);
    cJSON_Delete(copy);
    assert(!strcmp((char *)lookup(SETTINGS,"web_password")->data,"after-upgrade"));
    assert(recovery_restore_ota_backup()==ESP_OK);
    boot();
    assert(recovery_confirm()==ESP_OK);
    assert(!strcmp((char *)lookup(SETTINGS,"web_password")->data,"test-only"));
    recovery_reset();
    assert(!recovery_has_ota_backup() && recovery_allow_format() && !rmdir(dir));
    puts("OTA backup, restore and failure tests passed");
}
