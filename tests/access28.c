#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if CONFIG_ROUTER_UNIVERSAL
#include "esp_err.h"
static int64_t now, epoch=2000000000;
static bool restart, write_error;
int64_t esp_timer_get_time(void) { return now; }
void esp_fill_random(void *buf, size_t len)
{
    /* Deterministic test values only. */
    static unsigned seed;
    ++seed;
    for (unsigned i=0;i<len;i++) ((unsigned char *)buf)[i]=len==20 ?
        (unsigned char)('0'+(i+1)%10) : (unsigned char)(seed+i);
}
void rb27_request_reboot(void) { restart=true; }
bool is_web_password_set(void) { return true; }
bool verify_web_password(const char *pass) { return !strcmp(pass,"test-only-admin"); }

#define time(unused) epoch
#include "../main/rb27_access.c"
#undef time

typedef struct { size_t len; unsigned char data[4096]; } test_record_t;
static test_record_t records[4];
static test_record_t *find_key(const char *key)
{
    if (!strcmp(key,"roles")) return &records[0];
    if (!strcmp(key,"audit")) return &records[1];
    if (!strcmp(key,"pending")) return &records[3];
    assert(!strcmp(key,"tls"));
    return &records[2];
}
int nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *h)
{
    assert(!strcmp(ns,"rb_access"));
    *h=1;
    return ESP_OK;
}
int nvs_commit(nvs_handle_t h) { return ESP_OK; }
void nvs_close(nvs_handle_t h) {}
int nvs_erase_key(nvs_handle_t h, const char *key) { find_key(key)->len=0; return ESP_OK; }
int nvs_erase_all(nvs_handle_t h) { memset(records,0,sizeof(records)); return ESP_OK; }
static int store(nvs_handle_t h, const char *key, nvs_type_t type, const void *data, size_t len)
{
    assert(h==1 && type==NVS_TYPE_BLOB && len<=4096);
    if (write_error) return ESP_FAIL;
    test_record_t *r=find_key(key);
    memcpy(r->data,data,len);
    r->len=len;
    return ESP_OK;
}
static int load(nvs_handle_t h, const char *key, nvs_type_t type, void *data, size_t *len)
{
    test_record_t *r=find_key(key);
    if (!r->len) return ESP_ERR_NVS_NOT_FOUND;
    if (data) {
        assert(*len>=r->len);
        memcpy(data,r->data,r->len);
    }
    *len=r->len;
    return ESP_OK;
}
static bool allowed(bool extra, const char *json)
{
    cJSON *in=cJSON_Parse(json);
    bool result=rb_access_allowed(extra,in);
    cJSON_Delete(in);
    return result;
}
static void read_file(const char *path, char *out, size_t size)
{
    FILE *file=fopen(path,"rb");
    assert(file);
    size_t count=fread(out,1,size,file);
    assert(count && count<size);
    out[count]=0;
    fclose(file);
}

#include "access29.h"
static void integration(char **argv)
{
    rb27_access_init();
    assert(rb_access_ready() && !rb_access_required());
    cJSON *in=cJSON_CreateObject(), *out=cJSON_CreateObject();
    assert(!rb27_access_action("begin",in,out));
    assert(!strcmp(field(out,"secret"),"GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"));
    cJSON_AddStringToObject(in,"code","279037");
    assert(!rb27_access_action("totp",in,out));
    assert(rb_access_required() && rb_access_totp());
    assert(!rb_access_check(false,"test-only-admin","279037"));
    assert(!rb_access_check(false,"test-only-admin",NULL));
    epoch=20000000000;
    assert(!rb_access_check(false,"wrong","353130"));
    write_error=true;
    assert(!rb_access_check(false,"test-only-admin","353130"));
    write_error=false;
    assert(rb_access_check(false,"test-only-admin","353130"));
    rb27_access_init();
    assert(!rb_access_check(false,"test-only-admin","353130"));
    cJSON_AddStringToObject(in,"password","test-only-observer");
    assert(!rb27_access_action("observer",in,out));
    assert(rb_access_check(true,"test-only-observer",NULL));
    assert(!rb_access_check(false,"test-only-observer",NULL));
    assert(!rb_access_check(true,"test-only-admin",NULL));

    char cert[2048],key[1856],wrong[1856];
    read_file(argv[1],cert,sizeof(cert));
    read_file(argv[2],key,sizeof(key));
    read_file(argv[3],wrong,sizeof(wrong));
    assert(store_pair(cert,wrong)==ESP_ERR_INVALID_ARG);
    assert(store_pair("invalid",key)==ESP_ERR_INVALID_ARG);
    assert(!rb_access_tls() && rb27_access_action("token",in,out)!=ESP_OK);
    cJSON_AddStringToObject(in,"cert",cert);
    cJSON_AddStringToObject(in,"key",key);
    assert(!rb27_access_action("tls",in,out) && restart && !rb_access_tls());
    rb27_access_init();
    rb_tls_pair_t pair;
    assert(rb_access_tls() && !rb_access_pair(&pair) && !strcmp(pair.key,key));
    assert(!rb27_access_action("token",in,out));
    char auth[72];
    snprintf(auth,sizeof(auth),"Bearer %s",field(out,"token"));
    assert(rb_access_bearer(auth) && !rb_access_bearer("Bearer invalid"));
    service29();
    assert(rb27_access_action("tlsOff",in,out)!=ESP_OK);
    assert(allowed(true,"{\"module\":\"modem\",\"op\":\"balanceOnly\"}"));
    assert(!allowed(true,"{\"module\":\"modem\",\"op\":\"sms\"}"));
    assert(!allowed(true,"{\"module\":\"access\",\"op\":\"token\"}"));
    assert(!allowed(true,"{\"module\":\"system\",\"op\":\"save\"}"));
    assert(allowed(false,"{\"action\":\"policy\",\"mac\":\"02:00:00:00:00:00\",\"blocked\":true}"));
    assert(!allowed(false,"{\"action\":\"policy\",\"mac\":\"11\",\"blocked\":true,\"name\":\"no\"}"));
    assert(!allowed(false,"{\"action\":\"wizard\"}"));
    cJSON *status=cJSON_Parse("{\"settings\":{\"mode\":\"eth\",\"forbidden\":true},\"forbidden\":true,"
        "\"policies\":[{\"mac\":\"test\",\"forbidden\":true}]}");
    rb_access_limit_status(false,status);
    char *limited=cJSON_PrintUnformatted(status);
    assert(!strstr(limited,"forbidden") && strstr(limited,"eth") && strstr(limited,"test"));
    cJSON_free(limited);
    cJSON_Delete(status);
    status=cJSON_Parse("{\"modem\":{\"rsrp\":-91,\"forbidden\":true},\"hardware\":{\"mains\":true},\"access\":{}}");
    rb_access_limit_status(true,status);
    limited=cJSON_PrintUnformatted(status);
    assert(!strstr(limited,"forbidden") && !strstr(limited,"access") &&
           strstr(limited,"rsrp") && strstr(limited,"mains"));
    cJSON_free(limited);
    cJSON_Delete(status);
    status=cJSON_CreateObject();
    rb_access_login("192.0.2.5","admin",false);
    assert(!audit_error && !find_key("audit")->len);
    rb_access_audit("192.0.2.5","admin","system","save");
    rb27_access_init();
    rb27_access_status(status);
    char *text=cJSON_PrintUnformatted(status);
    assert(strstr(text,"system.save") && strstr(text,"denied") && !strstr(text,"KEY") &&
           !strstr(text,field(out,"secret")) && !strstr(text,field(out,"token")));
    cJSON_free(text);
    cJSON_Delete(status);
    assert(!rb27_access_action("revoke",in,out) && !rb_access_bearer(auth));
    assert(!rb27_access_action("tlsOff",in,out));
    find_key("roles")->len--;
    rb27_access_init();
    assert(!rb_access_ready());
    rb27_access_reset();
    rb27_access_init();
    assert(rb_access_ready() && !rb_access_required());
    cJSON_Delete(in);
    cJSON_Delete(out);
    puts("Access storage, replay, roles, TLS pair, scope and audit passed");
}
#else
#include <openssl/hmac.h>
static bool otp_hmac(const uint8_t *key,const uint8_t *counter,uint8_t *digest)
{
    unsigned len=0;
    return HMAC(EVP_sha1(),key,20,counter,8,digest,&len) && len==20;
}
#include "access28_core.h"
#endif

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const unsigned char key[]="12345678901234567890"; // RFC 6238 appendix B
    char base32[33];
    otp_base32(key,base32);
    assert(!strcmp(base32,"GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"));
    assert(otp_step(key,0,2000000000,"279037")==66666666);
    assert(otp_step(key,0,20000000000,"353130")==666666666);
    assert(otp_step(key,0,2000000030,"279037")==66666666);
    assert(!otp_step(key,0,2000000060,"279037"));
    assert(!otp_step(key,66666666,2000000000,"279037"));
    assert(!otp_step(key,0,59,"287082"));
    assert(!otp_step(key,0,2000000000,"2790370"));
    assert(!otp_step(key,0,2000000000,"??9037"));
    rb_attempts_t table={0};
    for (unsigned i=0;i<5;i++) assert(attempt_result(attempt_slot(&table,"a",i),i,false)==(i==4));
    assert(attempt_slot(&table,"a",60)->until==304);
    assert(!attempt_slot(&table,"b",60)->failures);
    assert(!attempt_slot(&table,"a",304)->failures);
    assert(!attempt_result(attempt_slot(&table,"a",306),306,false));
    assert(!attempt_result(attempt_slot(&table,"a",307),307,true));
    assert(!attempt_slot(&table,"a",308)->failures);
    puts("Access TOTP and address blocking passed");
#if CONFIG_ROUTER_UNIVERSAL
    assert(argc==4);
    rb27_access_init();
    access29();
    integration(argv);
#endif
}
