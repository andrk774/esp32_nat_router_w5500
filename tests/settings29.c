// Use the real encrypted files and simulated NVS and reboot from recovery_test.
static char directory[110];
#define MANUAL_DIR directory
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main recovery_suite
#include "recovery_test.c"
#undef main
#pragma GCC diagnostic pop

static int prepare(unsigned slot, const char *selection, recovery_patch_t *p)
{
    cJSON *fields = cJSON_Parse(selection), *out = cJSON_CreateObject();
    assert(fields && out);
    int err = recovery_prepare(3, slot, fields, out, p);
    cJSON_Delete(fields);
    cJSON_Delete(out);
    return err;
}

int main(void)
{
    char dir[] = "/tmp/rb29-settings-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(snapshot, sizeof(snapshot), "%s/RBTRIAL.BIN", dir);
    strcpy(directory,dir);
    boot();
    nvs_set_i32(SETTINGS,"ap_channel",1);
    nvs_set_i32(SETTINGS,"ap_hidden",1);
    nvs_set_str(SETTINGS,"ap_passwd","older");
    nvs_set_blob(SETTINGS,"router_v1","old",3);
    nvs_set_str(SETTINGS,"unknown","hidden");
    assert(recovery_version(0,false)==ESP_OK);
    nvs_set_i32(SETTINGS,"ap_channel",11);
    nvs_erase_key(SETTINGS,"ap_hidden");
    nvs_set_i32(SETTINGS,"sta_ttl",64);
    nvs_set_str(SETTINGS,"ap_passwd","newer");
    nvs_set_blob(SETTINGS,"router_v1","new",3);
    nvs_erase_key(SETTINGS,"unknown");
    nvs_set_str(SETTINGS,"web_password","sensitive");
    assert(recovery_version(1,false)==ESP_OK);
    nvs_set_i32(SETTINGS,"ap_channel",6);
    cJSON *out=cJSON_CreateObject();
    recovery_patch_t p;
    assert(recovery_prepare(0,1,NULL,out,&p)==ESP_OK);
    char *report=cJSON_PrintUnformatted(out);
    assert(report && strstr(report,"ap_channel") && strstr(report,"\"before\":1,\"after\":11"));
    assert(!strstr(report,"passwd") && !strstr(report,"router_v1") && !strstr(report,"unknown") &&
           !strstr(report,"sensitive") && !strstr(report,"newer") && !strstr(report,"6e6577"));
    assert(cJSON_GetObjectItem(out,"hidden")->valueint==4);
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(out,"rows"))==3);
    free(report);
    cJSON_Delete(out);
    const char *bad[]={"[]","[\"ap_channel\",\"ap_channel\"]","[\"ap_passwd\"]","[\"web_password\"]",
                       "[\"router_v1\"]","[\"unknown\"]","[\"ap_channel\",1]","{\"ap_channel\":1}"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) assert(prepare(0,bad[i],&p)!=ESP_OK);
    const char *invalid[]={"{}","{\"ap_channel\":14}","{\"ap_channel\":5.5}","{\"sta_ttl\":-1}",
                           "{\"tx_power\":1}","{\"ap_hidden\":true}","{\"ap_hidden\":2}",
                           "{\"ap_hidden\":1,\"ap_hidden\":0}","{\"ap_disabled\":1}","{\"wd_s\":3}"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++) assert(prepare(3,invalid[i],&p)!=ESP_OK);
    assert(prepare(2,"[\"ap_channel\"]",&p)!=ESP_OK); // no copy
    assert(prepare(0,"[\"ap_channel\",\"ap_hidden\"]",&p)==ESP_OK);
    assert(!recovery_pending() && recovery_patch_valid(&p));
    int32_t channel;
    assert(nvs_get_i32(SETTINGS,"ap_channel",&channel)==ESP_OK && channel==6);
    fail_key="ap_hidden"; // second write fails, must undo the first one
    assert(recovery_apply_patch(&p)!=ESP_OK && !recovery_pending());
    assert(nvs_get_i32(SETTINGS,"ap_channel",&channel)==ESP_OK && channel==6);
    nvs_set_i32(SETTINGS,"ap_channel",2);
    assert(recovery_apply_patch(&p)!=ESP_OK && !recovery_pending());
    nvs_set_i32(SETTINGS,"ap_channel",6);
    assert(recovery_apply_patch(&p)==ESP_OK && recovery_pending());
    boot();
    status(true,180,false);
    assert(nvs_get_i32(SETTINGS,"ap_channel",&channel)==ESP_OK && channel==1);
    assert(lookup(SETTINGS,"ap_hidden") && lookup(SETTINGS,"sta_ttl"));
    assert(!strcmp((char *)lookup(SETTINGS,"ap_passwd")->data,"newer"));
    assert(!memcmp(lookup(SETTINGS,"router_v1")->data,"new",3));
    boot(); // unconfirmed
    assert(!lookup(SETTINGS,"ap_hidden"));
    assert(nvs_get_i32(SETTINGS,"ap_channel",&channel)==ESP_OK && channel==6);
    assert(prepare(3,"{\"ap_channel\":9,\"tx_power\":10}",&p)==ESP_OK);
    assert(recovery_apply_patch(&p)==ESP_OK);
    boot();
    assert(recovery_confirm()==ESP_OK);
    assert(nvs_get_i32(SETTINGS,"ap_channel",&channel)==ESP_OK && channel==9);
    assert(nvs_get_i32(SETTINGS,"tx_power",&channel)==ESP_OK && channel==10);
    nvs_set_str(SETTINGS,"ap_channel","sensitive");
    assert(recovery_version(2,false)==ESP_OK);
    nvs_set_i32(SETTINGS,"ap_channel",6);
    assert(prepare(2,"[\"ap_channel\"]",&p)!=ESP_OK); // reject wrong type
    char path[144];
    version_path(path,sizeof(path),2,1);
    FILE *f=fopen(path,"wb");
    assert(f && fputs("[]",f)>=0 && !fclose(f));
    assert(prepare(2,"[\"ap_hidden\"]",&p)!=ESP_OK);
    recovery_reset();
    assert(!rmdir(dir));
    puts("Redacted comparison, typed preview, stale edits, atomic restore and rollback passed");
}
