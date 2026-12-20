// Real radio actions with a simulated clock, USB modem, worker and NVS.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdint.h>
#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NOT_FINISHED 5
#define ESP_ERR_NO_MEM 6
#define ESP_ERR_TIMEOUT 7
static void (*worker)(void *);
#define xTaskCreate(fn,name,size,arg,priority,ptr) ((worker=(fn)),1)
#define vTaskDelete(ptr) ((void)0)
static time_t epoch=1735732800;
#define time(arg) epoch
#include "rb27_modem.c"
#include "rb27_radio.c"

static int64_t uptime=500;
static bool trial, storage_full, home=true;
static unsigned sms_count, sim_count, band_count;
static modem27_radio_t mock={.session=11,.registration=1,.sim=SIM_READY,.slot=1,.ec25=true,
    .plmn="25001",.rsrp=-85,.cell=true,.cell_id=123,.band=3,.bands=127,.sample=1};
router_profile_t router_profile={.mode=WAN_PPP};
int64_t esp_timer_get_time(void) { return uptime*1000000; }
uint32_t esp_random(void) { return 40; }
bool rb_trial_pending(void) { return trial; }
bool rb27_safe_mode(void) { return false; }
bool rb27_mini(void) { return false; }
bool rb27_mobile_blocked(void) { return !home || rb30_spend_blocked(); }
bool rb30_mobile_link_blocked(void) { return !home || rb30_spend_denied(); }
rb28_settings_t rb28_settings;
static const modem30_profile_t *slot_profiles;
static unsigned fallback;
static const uint32_t *watch_salt;
void usb_modem_watch(const uint32_t *salt) { watch_salt=salt; }
void usb_modem_profiles(const modem30_profile_t *profiles, unsigned slot)
{ slot_profiles=profiles; fallback=slot; }
bool rb27_restart_pending(void) { return false; }
bool rb28_mutation_paused(void) { return false; }
unsigned rb28_billing_day(void) { return 1; }
bool rb27_modem_power_available(void) { return false; }
int rb27_modem_power(bool on) { (void)on; return ESP_OK; }
void usb_modem_power_hook(int (*power)(bool)) { (void)power; }
void usb_modem_policy(bool a, bool b) { (void)a; (void)b; }
static bool retry_apn;
bool usb_modem_retry_apn(bool connected) { return !connected && retry_apn; }
bool usb_modem_home(void) { return home; }
const char *usb_modem_auto_apn(void) { return NULL; }
bool usb_modem_radio(modem27_radio_t *out) { *out=mock; return true; }
int usb_modem_send(unsigned s, const char *phone, const char *text)
{
    assert(s==11 && !strcmp(phone,"+12345678901") && strstr(text,"RouterBox"));
    ++sms_count;
    return ESP_OK;
}
int usb_modem_sms(unsigned s, unsigned b, unsigned c, modem27_message_t *m)
{
    assert(s==11 && b==c);
    strcpy(m->text,"С 1 июня изменятся условия тарифа.");
    return ESP_OK;
}
int usb_modem_balance(unsigned s, unsigned b, modem27_message_t *m)
{
    assert(s==11 && (b==1 || b==13));
    strcpy(m->text,"Баланс 12.40 RUB. Осталось 1,25 ГБ");
    return ESP_OK;
}
int usb_modem_band(unsigned s, int b)
{
    assert(s==11 && b==3);
    ++band_count;
    return ESP_OK;
}
int usb_modem_switch(unsigned s, unsigned from, unsigned to)
{
    assert(s==11 && from==1 && to==2);
    ++sim_count; mock.slot=2;
    return ESP_OK;
}
static char config_bytes[256], stats_bytes[1024];
static size_t config_len, stats_len;
bool rb28_record_absent(const char *key) { (void)key; return !config_len; }
bool rb27_load_record(const char *key,void *data,size_t size)
{
    if(strcmp(key,"x27_plans") || size!=config_len) return false;
    memcpy(data,config_bytes,size); return true;
}
int rb27_save_record(const char *key,const void *data,size_t size)
{
    assert(!strcmp(key,"x27_plans") && size<=sizeof(config_bytes));
    memcpy(config_bytes,data,config_len=size);
    return ESP_OK;
}
int nvs_open(const char *ns, int mode, nvs_handle_t *out)
{ assert(!strcmp(ns,"rb_stats")); *out=mode; return ESP_OK; }
int nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *sz)
{
    assert(h && !strcmp(key,"sim29"));
    if(!stats_len) return ESP_ERR_NVS_NOT_FOUND;
    assert(*sz>=stats_len);
    memcpy(out,stats_bytes,*sz=stats_len);
    return ESP_OK;
}
int nvs_set_blob(nvs_handle_t h,const char *key,const void *data,size_t size)
{
    assert(h==NVS_READWRITE && !strcmp(key,"sim29") && size<=sizeof(stats_bytes));
    if(storage_full) return ESP_FAIL;
    memcpy(stats_bytes,data,stats_len=size);
    return ESP_OK;
}
int nvs_commit(nvs_handle_t h) { assert(h); return ESP_OK; }
void nvs_close(nvs_handle_t h) { assert(h); }
static cJSON *out;
#define FIELD(obj,key) cJSON_GetObjectItemCaseSensitive(obj,key)
#define ITEM(name) FIELD(out,name)
#define ROW(name,i) cJSON_GetArrayItem(ITEM(name),i)
#define PLAN(i,key) FIELD(ROW("plans",i),key)->valuedouble
static void reset_output(void) { cJSON_Delete(out); out=cJSON_CreateObject(); }
static int action(const char *op,const char *json)
{
    cJSON *in=cJSON_Parse(json); assert(in);
    reset_output();
    int err= op[0]=='@' ? rb27_modem_action(op+1,in,out) : rb27_radio_action(op,in,out);
    cJSON_Delete(in); return err;
}
static void report(void)
{
    assert(action("report","{}")==ESP_OK);
    char *json=cJSON_PrintUnformatted(out);
    assert(!strstr(json,"12345678901") && !strstr(json,"Баланс"));
    free(json);
}
static void run_worker(void)
{
    assert(worker);
    void (*fn)(void *)=worker; worker=NULL; fn(NULL);
}
static void tick(uint64_t bytes,bool offline)
{
    ++mock.sample; uptime+=60; epoch+=60;
    rb29_radio_tick(bytes,offline);
}

static void parser(void)
{
    modem27_radio_t r={0};
    assert(modem29_slot("+QDSIM: 0\r\nOK\r\n")==1);
    assert(modem29_slot("+QDSIM: 1\r\n")==2);
    assert(!modem29_slot("+QDSIM: 2\r\n"));
    assert(!modem29_slot("+QDSIM: 0\r\n+QDSIM: 1\r\n"));
    assert(!modem29_slot("+QDSIM: 01\r\n"));
    assert(modem29_dual("+QDSIM: (0,1)\r\n"));
    assert(!modem29_dual("+QDSIM: (1,2)\r\n"));
    assert(modem29_temperature("+QTEMP: \"xo\",35\r\n+QTEMP: \"modem\",54\r\n",&r));
    assert(r.temperature==54);
    assert(!modem29_temperature("+QTEMP: 255\r\n",&r));
    assert(modem29_ca("+QCAINFO: \"PCC\",1500,100,\"LTE BAND 3\",1\r\n"
      "+QCAINFO: \"SCC\",3000,100,\"LTE BAND 7\",2,45\r\n",&r));
    assert(r.ca_count==2 && r.ca[0]==3 && r.ca[1]==7);
    assert(modem29_ca("+QCAINFO: \"PCC\",1500,100,\"LTE BAND 3\",1\r\n"
      "+QCAINFO: \"SCC\",3000,100,\"LTE BAND 7\",1,45\r\n",&r));
    assert(r.ca_count==1);
    assert(modem28_qeng("+QENG: \"servingcell\",\"CONNECT\",\"LTE\",\"FDD\",250,01,ABC,4,1350,3,5\r\n",&r));
    assert(r.band==3);
    uint64_t bytes;
    assert(modem29_data("Остаток 0 Мб",&bytes) && !bytes);
    assert(modem29_data("Remaining 512 MB",&bytes) && bytes==512*1048576);
    assert(!modem29_data("1 GB + 4 GB",&bytes));
    assert(!modem29_data("1.2.3 GB",&bytes));
    assert(!modem29_data("50 RUB",&bytes));
    assert(!modem29_tariff("Ваш тариф Мой 4G"));
    assert(modem29_tariff("Your plan price will change on July 1"));
    assert(action("@balance","{\"preset\":1}")==ESP_OK); run_worker();
    assert(action("@result","{\"ticket\":41}")==ESP_OK);
    assert(ITEM("dataBytes")->valuedouble==1342177280);
    assert(action("@package","{\"preset\":13,\"session\":11}")!=ESP_OK);
    assert(action("@package","{\"preset\":999,\"session\":11,\"confirm\":true}")!=ESP_OK);
    assert(action("@package","{\"preset\":13,\"session\":11,\"confirm\":true}")==ESP_OK);
    run_worker();
    assert(action("@result","{\"ticket\":41}")==ESP_OK && ITEM("dataBytes")->valuedouble==1342177280);
    mock.sms=true; mock.total=1;
    assert(action("@sms","{\"slot\":1}")==ESP_OK); run_worker();
    assert(action("@result","{\"ticket\":41}")==ESP_OK && cJSON_IsTrue(ITEM("tariffChange")));
}
static void history(void)
{
    rb27_modem_link(true,1,1);
    for(int i=0;i<4;i++) tick(0,false);
    assert(action("pick","{\"confirm\":true,\"session\":11,\"band\":3}")!=ESP_OK);
    mock.cell_id=124; mock.band=7; mock.rsrp=-105;
    for(int i=0;i<4;i++) tick(0,false);
    rb27_modem_link(false,-1,-1); tick(0,true);
    rb27_modem_link(true,1,1); tick(0,false);
    assert(action("pick","{\"confirm\":true,\"session\":10,\"band\":3}")!=ESP_OK);
    assert(action("pick","{\"confirm\":true,\"session\":11,\"band\":7}")!=ESP_OK);
    assert(action("pick","{\"confirm\":true,\"session\":11,\"band\":3}")==ESP_OK);
    run_worker(); assert(band_count==1);
    strcpy(mock.plmn,"25002"); tick(0,false);
    report();
    assert(cJSON_GetArraySize(ITEM("carriers"))==2);
    assert(cJSON_GetArraySize(ITEM("cells"))==3);
    assert(cJSON_GetArraySize(ITEM("losses"))>=1);
    assert(FIELD(ROW("cells",2),"hour")->valueint==12);
}
#define PLANS "\"slot\":1,\"start\":23,\"end\":7,\"rollover\":true,\"autoSim\":true,\"alerts\":true,\"phone\":\"+12345678901\",\"plans\":[{\"day\":1024,\"night\":512,\"rate\":7550},{\"day\":2048,\"night\":512,\"rate\":2500}]"
#define MIB UINT64_C(1048576)
static void billing(void)
{
    assert(action("save","{" PLANS "}")!=ESP_OK);
    assert(action("save","{\"confirm\":true," PLANS "}")==ESP_OK);
    rb27_radio_init();
    tick(512*MIB,false);
    assert(action("credit","{\"slot\":1,\"kopecks\":-1}")!=ESP_OK);
    assert(action("credit","{\"slot\":1,\"kopecks\":50000}")==ESP_OK);
    report();
    assert(PLAN(0,"dayUsed")==512*MIB && PLAN(0,"cost")==3775 && PLAN(0,"credit")==50000);
    epoch=1738364400; // Jan 31 23:00 UTC
    tick(256*MIB,false);
    report(); assert(PLAN(0,"nightUsed")==256*MIB);
    epoch=1738411200; // Feb 1 noon
    tick(MIB,false);
    report();
    assert(PLAN(0,"dayCarry")==512*MIB && PLAN(0,"nightCarry")==256*MIB);
    assert(PLAN(0,"credit")==0 && cJSON_GetArraySize(ITEM("credits"))==1);
    assert(action("select","{\"slot\":2,\"session\":11}")!=ESP_OK);
    assert(action("select","{\"slot\":2,\"session\":12,\"confirm\":true}")!=ESP_OK);
    home=false;
    tick(1535*MIB,false); assert(!worker);
    home=true; trial=true;
    tick(0,false); assert(!worker);
    trial=false;
    tick(0,false); run_worker();
    assert(sim_count==1);
    tick(62*MIB,false); rb29_radio_checkpoint();
    rb27_radio_init(); report();
    assert(PLAN(1,"total")==62*MIB && PLAN(0,"total")==2304*MIB);
    assert(!worker);
}
static void alerts(void)
{
    for(int i=0;i<3;i++) tick(0,true);
    assert(!worker);
    tick(0,true); run_worker();
    assert(sms_count==1);
    for(int i=0;i<10;i++) tick(0,true);
    assert(!worker);
    rb27_radio_init();
    for(int i=0;i<10;i++) tick(0,true);
    assert(!worker);
    tick(0,false);
    epoch+=86401; storage_full=true;
    for(int i=0;i<6;i++) {
        tick(0,true);
        if(worker) run_worker();
    }
    assert(sms_count==1);
    rb29_radio_reset(); rb29_radio_checkpoint();
}
static void cold_start(void)
{
    // A few packets can precede the first AT poll. Wait for the slot
    // number and clock before debiting a day or night package.
    stats_len=0; storage_full=false; epoch=0;
    rb27_radio_init();
    mock.slot=0; mock.sample=0;
    rb29_radio_tick(30*MIB,false);
    mock.slot=2; tick(20*MIB,false);
    report();
    assert(!PLAN(0,"total") && PLAN(1,"total")==50*MIB && !PLAN(1,"dayUsed"));
    for(int i=0;i<4;i++) tick(0,true);
    run_worker();
    assert(sms_count==2);
    rb27_radio_init();
    for(int i=0;i<5;i++) tick(0,true);
    assert(!worker);
    epoch=1735732800;
    tick(0,true);
    report();
    assert(PLAN(1,"dayUsed")==50*MIB && !worker);
    // A queued switch must not act on a replacement modem.
    assert(action("select","{\"slot\":1,\"session\":11,\"confirm\":true}")==ESP_OK);
    mock.session++;
    run_worker();
    assert(sim_count==1);
}
static void corrupt_stats(void)
{
    accounts_t record={.version=2};
    record.sim[0].used[0]=1500*MIB; // exceeds recorded lifetime total
    memcpy(stats_bytes,&record,stats_len=sizeof(record));
    rb27_radio_init();
    reset_output();
    rb27_radio_status(out);
    assert(cJSON_IsTrue(ITEM("storageError")));
    mock.slot=1;
    for(int i=0;i<6;i++) tick(512*MIB,true);
    assert(!worker);
    rb29_radio_checkpoint();
    assert(!memcmp(stats_bytes,&record,sizeof(record)));
}
#define COMMON30 "\"slot\":2,\"start\":23,\"end\":7,\"rollover\":false,\"autoSim\":false,\"alerts\":false,\"confirm\":true"
#define SET30(budget,apn,percent) "{" COMMON30 ",\"budget\":" budget ",\"plans\":[{\"day\":1024,\"night\":128,\"rate\":10000,\"reserve\":" percent ",\"apnMode\":1,\"apn\":\"" apn "\"},{\"day\":512,\"night\":0,\"rate\":5000,\"reserve\":0,\"apnMode\":2,\"apn\":\"\"}]}"
static void policies30(void)
{
    stats_len=0; storage_full=false; epoch=1735732800;
    // 2.9 records keep both rates and no new opt-in settings.
    assert(action("save","{\"confirm\":true," PLANS "}")==ESP_OK);
    config_len=48; config_bytes[0]=1;
    rb27_radio_init(); report();
    assert(!ITEM("budget")->valueint && !PLAN(1,"apnMode") && PLAN(0,"rate")==7550);
    assert(action("save",SET30("0","test","25"))!=ESP_OK); // list empty
    rb28_settings.mac_count=1;
    assert(action("save",SET30("10000","x\\rAT","25"))!=ESP_OK);
    assert(action("save",SET30("10000","a..b","25"))!=ESP_OK);
    assert(action("save",SET30("-1","test","25"))!=ESP_OK);
    assert(action("save",SET30("10.5","test","25"))!=ESP_OK);
    assert(action("save",SET30("10000","test","257"))!=ESP_OK);
    assert(action("save",SET30("10000","slot-one.apn","25"))==ESP_OK);
    rb27_radio_init(); report();
    assert(fallback==2 && slot_profiles[0].mode==1 && slot_profiles[1].mode==2);
    assert(!strcmp(slot_profiles[0].apn,"slot-one.apn") && PLAN(0,"reserve")==25);
    assert(ITEM("budget")->valueint==10000 && rb30_reserve_enabled());
    assert(rb27_mobile_blocked() && !rb30_mobile_link_blocked());
    retry_apn=true;
    rb27_modem_link(false,-1,-1);
    assert(rb27_modem_restart_due(50,false,false,false)); // pre-SNTP APN retry
    assert(!rb27_modem_restart_due(51,false,false,true)); // no manual bypass
    home=false;
    assert(!rb27_modem_restart_due(52,false,false,false));
    home=true;
    retry_apn=false;
    // Initial capability timeout must not debit the fallback SIM.
    mock.slot=0; mock.slot_pending=true;
    tick(MIB,false); report();
    assert(!PLAN(0,"total") && !PLAN(1,"total"));
    assert(rb27_mobile_blocked() && !rb30_mobile_link_blocked());
    mock.slot_pending=false; mock.slot=1; tick(767*MIB-1,false);
    report();
    assert(PLAN(0,"total")==768*MIB-1 && !PLAN(1,"total"));
    assert(!atomic_load(&rb30_reserving) && !rb30_spend_blocked());
    tick(1,false);
    assert(atomic_load(&rb30_reserving) && !rb30_spend_blocked());
    mock.slot=2; tick(512*MIB-1,false);
    assert(!atomic_load(&rb30_reserving) && !rb30_spend_blocked());
    tick(1,false);
    assert(rb30_spend_blocked() && rb30_spend_denied());
    assert(action("credit","{\"slot\":1,\"kopecks\":1000}")==ESP_OK && rb30_spend_blocked());
    rb27_radio_init();
    assert(rb30_spend_blocked() && rb30_mobile_link_blocked()); // previous cutoff survives cold start
    retry_apn=true;
    assert(!rb27_modem_restart_due(53,false,false,false));
    retry_apn=false;
    epoch=1735732800-86400; tick(0,false);
    assert(rb30_spend_blocked());
    epoch=1738411200; tick(0,false);
    assert(!rb30_spend_blocked() && !atomic_load(&rb30_reserving));
    epoch=0; tick(0,false);
    assert(rb30_spend_blocked() && rb30_spend_denied()); // clock lost after sync
    rb29_radio_checkpoint();
    rb27_radio_init();
    assert(rb30_spend_blocked() && !rb30_spend_denied()); // pure cold-start clock wait
    invalid_record=true; tick(0,false);
    assert(rb30_mobile_link_blocked());
    invalid_record=false;
    assert(action("save",SET30("10000","","25"))==ESP_OK);
    rb27_radio_init();
    assert(!strcmp(slot_profiles[0].apn,"slot-one.apn"));
    report();
    char *json=cJSON_PrintUnformatted(out);
    assert(!strstr(json,"slot-one.apn"));
    free(json);
    // An unknown slot is provisionally priced at the higher rate. Crossing
    // the cap is durable even when the slot never resolves before a reboot.
    stats_len=0; epoch=1735732800;
    rb27_radio_init();
    mock.slot=0; mock.slot_pending=true;
    tick(1024*MIB,false);
    assert(rb30_mobile_link_blocked());
    rb27_radio_init();
    assert(rb30_mobile_link_blocked() && accounts.unassigned==1024*MIB);
    mock.slot_pending=false; mock.slot=1;
    tick(0,false);
    rb27_radio_init();
    assert(rb30_mobile_link_blocked() && !accounts.unassigned);
    assert(accounts.sim[0].total==1024*MIB);
    // A genuine 2.9 statistics blob is upgraded without resetting usage.
    stats_len=offsetof(accounts_t,unassigned);
    ((uint8_t *)stats_bytes)[0]=1;
    rb27_radio_init();
    assert(!invalid_record && accounts.sim[0].total==1024*MIB);
    config_len=stats_len=0;
}
#include "radio31.h"
int main(void)
{
    rb27_modem_init(); rb27_radio_init();
    policies30(); mock.slot=1; epoch=1735732800; rb27_radio_init();
    parser(); history(); billing(); alerts(); cold_start(); corrupt_stats();
    // An unused standby plan must still remember its first billing cycle.
    stats_len=0;storage_full=false;epoch=1735732800;
    rb27_radio_init();
    options.automatic=false;
    options.phone[0]=0;
    options.rollover=true;
    assert(!accounts.cycle && !dirty);
    tick(0,false);
    rb29_radio_checkpoint();
    epoch=1738411200;
    rb27_radio_init();
    tick(0,false);
    report();
    assert(PLAN(0,"dayCarry")==1024*MIB && PLAN(0,"nightCarry")==512*MIB);
    radio31();
    cJSON_Delete(out);
    puts("Radio, LTE history, dual SIM, billing, SMS and USSD tests passed");
}
