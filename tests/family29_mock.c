/* Host-only tests. No real radios, vouchers, cryptographic material or external delivery. */
#include <stdlib.h>
#define FAMILY29_MOCK 1
#define main policy28_main
#include "rules28_policy.c"
#undef main

typedef struct { int num; struct { uint8_t mac[6]; int8_t rssi; } sta[8]; } wifi_sta_list_t;
static wifi_sta_list_t stations;
static int esp_wifi_ap_get_sta_list(wifi_sta_list_t *s){*s=stations;return ESP_OK;}
static void mbedtls_platform_zeroize(void *s,size_t n){ memset(s,0,n); }
static int mbedtls_sha256(const unsigned char *s,size_t n,unsigned char *digest,int is224){
    assert(n==16 && !is224);
    for(int i=0;i<32;i++)digest[i]=s[i%n]^i;
    return 0;
}
static uint32_t esp_random(void){static unsigned state=370;state=state*1664525+1013904223;return state>>8;}
static void esp_fill_random(void *p,size_t n){for(size_t i=0;i<n;i++)((unsigned char *)p)[i]=esp_random();}
static bool write_failure,temporary,safe,mini;
static unsigned notices,external;
bool rb27_safe_mode(void){return safe;}
bool rb27_mini(void){return mini;}
bool rb28_temporary_wifi(void){return temporary;}
bool rb_trial_pending(void){return false;}
bool rb27_restart_pending(void){return false;}
void rb27_record_notice(const char *message){assert(strlen(message)<112);notices++;}
void rb_notice(const char *message){assert(message[0]);external++;}
static struct { int h; char key[20]; uint8_t value[2048]; size_t n; } db[16];
int nvs_open(const char *ns,int mode,int *h){*h=!strcmp(ns,PARAM_NAMESPACE)?1:2;return ESP_OK;}
int nvs_get_blob(int h,const char *k,void *p,size_t *n){
    for(int i=0;i<16;i++)if(h==db[i].h&&!strcmp(k,db[i].key)){
        if(p){assert(*n>=db[i].n);memcpy(p,db[i].value,db[i].n);}
        *n=db[i].n;return ESP_OK;
    }
    return ESP_ERR_NVS_NOT_FOUND;
}
int nvs_set_blob(int h,const char *k,const void *p,size_t n){
    if(write_failure)return ESP_FAIL;
    assert(n<=sizeof(db[0].value));
    for(int i=0;i<16;i++)if(!db[i].h||(h==db[i].h&&!strcmp(k,db[i].key))){
        db[i].h=h;strcpy(db[i].key,k);memcpy(db[i].value,p,n);db[i].n=n;return ESP_OK;
    }
    return ESP_FAIL;
}
int nvs_erase_all(int h){for(int i=0;i<16;i++)if(db[i].h==h)db[i].h=0;return ESP_OK;}
int nvs_commit(int h){return ESP_OK;}
void nvs_close(int h){}
int *xSemaphoreCreateMutexStatic(StaticSemaphore_t *m){return m;}
int xSemaphoreTake(SemaphoreHandle_t m,unsigned t){assert(m && !*m);*m=1;return pdTRUE;}
int xSemaphoreGive(SemaphoreHandle_t m){assert(m && *m);*m=0;return pdTRUE;}
bool rb27_load_record(const char *k,void *p,size_t n){size_t bytes=n;return !nvs_get_blob(1,k,p,&bytes)&&n==bytes;}
bool rb28_record_absent(const char *k){size_t n;return nvs_get_blob(1,k,NULL,&n)==ESP_ERR_NVS_NOT_FOUND;}
int rb27_save_record(const char *k,const void *p,size_t n){return nvs_set_blob(1,k,p,n);}

#include "rb27_family.c"
#include "family29_http.h"

static cJSON *out;
static int act(const char *op,const char *json){
    cJSON *in=cJSON_Parse(json);
    assert(in);
    cJSON_Delete(out);
    out=cJSON_CreateObject();
    int err=rb27_family_action(op,in,out);
    cJSON_Delete(in);
    return err;
}
static char *report(void){
    cJSON *o=cJSON_CreateObject();
    rb27_family_status(o);
    char *s=cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}
#define RULE "\"child\":true,\"name\":\"Family\",\"days\":1,\"start\":1380,\"end\":120," \
    "\"minutes\":1,\"daily\":1,\"categories\":5,\"arrivals\":true,\"notify\":false," \
    "\"from\":1380,\"until\":60,\"up\":8,\"down\":16,"
#define DEVICES "\"macs\":[\"02:11:22:33:44:55\",\"B8:27:EB:AB:CD:EF\"]}"
static uint8_t a[6]={2,17,34,51,68,85}, b[6]={184,39,235,171,205,239};
static uint8_t ap[] = {192,168,4,1};
static struct pbuf pkt={.tot_len=1500,.frame={[12]=8,[14]=0x45,[23]=17,[26]=8,[30]=8}};
static void tick(uint32_t date,int weekday,int minute){
    wall_clock=(policy_time_t){.date=date,.weekday=weekday,.minute=minute};
    rb29_family_tick(wall_clock,true);
}

static void home_test(void){
    uint8_t *f=pkt.frame;
    memcpy(&my_ap_ip,ap,4);
    memcpy(f+6,a,6);memcpy(f,b,6);
    rb27_family_init();
    assert(client_policy_allow(&pkt,false));
    assert(act("save","{\"id\":1," RULE "\"macs\":[]}")==ESP_ERR_INVALID_ARG);
    assert(act("save","{\"id\":1," RULE "\"macs\":[\"F3:00:00:00:00:00\"]}")==ESP_ERR_INVALID_ARG);
    assert(!act("save","{\"id\":1," RULE DEVICES));
    rb27_family_init();
    assert(act("save","{\"id\":2," RULE DEVICES)==ESP_ERR_INVALID_ARG);
    tick(0,0,0);
    assert(!client_policy_allow(&pkt,false));
    tick(20260504,0,1379);
    assert(!client_policy_allow(&pkt,false));
    tick(20260504,0,1380);
    slots[0].record.rule.blocked=1;
    memcpy(slots[0].record.rule.mac,a,6);refresh_slot_limit();
    assert(!client_policy_allow(&pkt,false)); // individual block must spend no group quota
    slots[0].record.rule.blocked=0;
    assert(client_policy_allow(&pkt,false));
    memcpy(f+6,b,6);
    assert(!client_policy_allow(&pkt,false)); // shared scheduled rate
    assert(client_policy_allow(&pkt,true));
    us+=60000000;
    assert(!client_policy_allow(&pkt,true)); // shared minute expired
    assert(!act("bonus","{\"id\":1}"));
    assert(client_policy_allow(&pkt,true));
    tick(20260504,0,1410);
    rb27_family_init();
    tick(20260504,0,1410);
    char *s=report();
    assert(strstr(s,"\"bonus\":30") && strstr(s,"\"used\":2"));
    free(s);
    tick(20260505,1,0);
    assert(client_policy_allow(&pkt,true)); // crossed midnight, Monday's interval
    tick(20260505,1,60);
    assert(client_policy_allow(&pkt,true) && client_policy_allow(&pkt,true)); // rate interval ended
    for(int i=3;i<699;i++)assert(client_policy_allow(&pkt,true));
    assert(!client_policy_allow(&pkt,false)); // shared MiB
    tick(20260505,1,120);
    assert(!client_policy_allow(&pkt,false));
    memcpy(f+30,ap,4); f[23]=6; f[37]=80;
    assert(client_policy_allow(&pkt,false)); // never lose the panel
    tick(20260511,0,1380);
    f[23]=17; f[37]=53; memcpy(f+26,ap,4); f[29]=25;
    assert(client_policy_allow(&pkt,false));
    uint32_t client;
    memcpy(&client,f+26,4);
    assert(rb29_family_dns(client)==5);
    memcpy(stations.sta[0].mac,b,6);
    stations.sta[0].rssi=-59;stations.num=1;
    us+=35000000;
    rb29_family_event(a,true);
    rb29_family_event(a,false);
    rb29_family_event(a,true);
    tick(20260511,0,1381);
    assert(notices==1 && !external);
    s=report();
    assert(strstr(s,"Raspberry Pi") && strstr(s,"-59"));free(s);
    temporary=true;us+=601000000;
    rb29_family_event(b,true);
    assert(notices==1);
    temporary=false;
    write_failure=true;
    assert(act("bonus","{\"id\":1}")!=ESP_OK);
    write_failure=false;
    s=report();assert(strstr(s,"\"bonus\":0"));free(s);
}

#include "family30.h"
#include "family31.h"

static void portal_test(void){
    assert(act("portal","{\"enabled\":true,\"logo\":\"<img>\"}")==ESP_ERR_INVALID_ARG);
    char logo[401],json[500];
    memset(logo,'f',400);logo[400]=0;
    snprintf(json,sizeof(json),"{\"enabled\":true,\"logo\":\"%s\"}",logo);
    assert(!act("portal",json));
    rb27_family_init();
    assert(!rb29_portal_enabled()); // one-shot guest only
    assert(!act("issue","{\"minutes\":15}"));
    char code[17];
    strcpy(code,cJSON_GetStringValue(cJSON_GetObjectItem(out,"code")));
    assert(!act("issue","{\"minutes\":5}"));
    char code2[17];
    strcpy(code2,cJSON_GetStringValue(cJSON_GetObjectItem(out,"code")));
    assert(strcmp(code,code2));
    assert(!act("issue","{\"minutes\":20}"));
    assert(!act("revoke","{\"id\":3}"));
    char *s=report();
    assert(!strstr(s,code) && !strstr(s,code2) && !strstr(s,"\"id\":3"));free(s);
    assert(!rb29_redeem(code,0));
    guest=true;
    rb27_family_init();
    assert(rb29_portal_enabled());
    assert(act("issue","{\"minutes\":30}")!=ESP_OK);
    rb29_family_event(a,true);
    uint8_t *f=pkt.frame;
    memcpy(f+6,a,6);memcpy(f,a,6);
    f[23]=6;f[37]=80;
    assert(client_policy_allow(&pkt,false));
    uint32_t peer;memcpy(&peer,f+26,4);
    assert(rb29_family_dns(peer)<0);
    f[30]=8;
    assert(!client_policy_allow(&pkt,false));
    assert(!rb29_redeem(code,0));
    write_failure=true;
    assert(!rb29_redeem(code,peer)); // no access on flash failure
    write_failure=false;
    us+=61000000;
    visit_portal(code,peer);
    assert(client_policy_allow(&pkt,false) && rb29_family_dns(peer)==0);
    memcpy(f+6,b,6);
    assert(!client_policy_allow(&pkt,false)); // not transferable
    rb29_family_event(a,false);
    rb29_family_event(b,true);
    f[30]=ap[0];
    assert(client_policy_allow(&pkt,false));
    assert(rb29_family_dns(peer)==RB29_CAPTIVE);
    assert(!rb29_redeem(code,peer));
    assert(rb29_redeem(code2,peer));
    f[30]=8;
    assert(client_policy_allow(&pkt,false));
    rb29_family_event(b,false);
    rb29_family_event(a,true);
    memcpy(f+6,a,6);
    f[30]=ap[0];f[23]=17;f[37]=53;
    assert(client_policy_allow(&pkt,false) && rb29_family_dns(peer)==0);
    f[30]=8;f[23]=6;f[37]=80;
    assert(client_policy_allow(&pkt,false));
    us+=900000000;
    assert(!client_policy_allow(&pkt,false));
    assert(!rb29_redeem(code,peer)); // one use
    rb27_family_init();
    rb29_family_event(a,true);
    f[30]=ap[0];
    assert(client_policy_allow(&pkt,false));
    assert(!rb29_redeem(code,peer));
    guest=false;
    safe=true;
    rb27_family_init();
    assert(!rb29_portal_enabled());
    assert(client_policy_allow(&pkt,false));
    rb29_vouchers_reset();
}

static void captive_answer(void){
    uint8_t packet[DNS_UDP_MAX]={0,1,1,0,0,1,0,0,0,0,0,0,
        4,'t','e','s','t',0,0,1,0,1};
    char name[254];
    size_t n=dns_query(packet,22,name);
    assert(n==22);
    assert(rb29_local_answer(packet,n,my_ap_ip,ap[3],0)==n+16);
    assert(!memcmp(packet+n+12,ap,4) && !dns_read16(packet+n+8));
    packet[7]=0;packet[n-3]=28;
    assert(rb29_local_answer(packet,n,my_ap_ip,ap[3],0)==n && !packet[7]);
}

int main(void){
    home_test();
    captive_answer();
    family30();
    family31();
    portal_test();
    batch30();
    caps31();
    cJSON_Delete(out);
    puts("Family profiles and one-use voucher tests passed");
}
