// Real JSON actions, simulated clock, task scheduling and USB modem.
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NOT_FINISHED 5
#define ESP_ERR_NO_MEM 6
#define ESP_ERR_TIMEOUT 7
static void (*worker)(void *);
#define xTaskCreate(fn,name,size,arg,priority,ptr) ((worker=(fn)),1)
#define vTaskDelete(ptr) ((void)0)
#include "rb27_modem.c"

static int64_t now=1000000;
static bool home=true, attached=true, trial, saved, spend;
static unsigned sends;
static bool unreadable;
bool rb28_record_absent(const char *key)
{
    assert(!strcmp(key,"x27_radio"));
    return !saved && !unreadable;
}
static uint8_t record[8];
static modem27_radio_t mock={.session=18,.registration=1,.sim=SIM_READY,
    .carrier="25001",.rssi=-71,.rsrp=-94,.rsrq_x2=-20,.sector=true,.cell=true,.cell_id=0x123,
    .pci=12,.earfcn=700};
router_profile_t router_profile={.mode=WAN_PPP};
int64_t esp_timer_get_time(void) { return now; }
uint32_t esp_random(void) { return 321; }
bool rb_trial_pending(void) { return trial; }
bool rb27_safe_mode(void) { return false; }
bool rb31_radio_remaining(const modem27_radio_t *radio,int64_t requested,unsigned *slot,bool *night,uint64_t *bytes)
{ (void)radio; (void)requested; (void)slot; (void)night; (void)bytes; return false; }
bool rb30_spend_blocked(void) { return spend; }
bool rb30_mobile_link_blocked(void) { return rb27_roaming_blocked() || spend; }
bool rb27_mobile_blocked(void) { return rb27_roaming_blocked() || spend; }
bool rb27_modem_power_available(void) { return false; }
esp_err_t rb27_modem_power(bool on) { (void)on; return ESP_OK; }
void usb_modem_power_hook(esp_err_t (*power)(bool)) { (void)power; }
void usb_modem_policy(bool guard, bool automatic) { assert(guard==(saved||unreadable) && automatic==saved); }
static int validation=-1;
bool usb_modem_retry_apn(bool connected) { validation=connected; return false; }
bool usb_modem_home(void) { return attached && home; }
const char *usb_modem_auto_apn(void) { return NULL; }
bool usb_modem_radio(modem27_radio_t *out) { if(attached) *out=mock; return attached; }
int usb_modem_send(unsigned session, const char *phone, const char *text)
{
    assert(session==18 && !strcmp(phone,"+12345678901") && !strcmp(text,"private"));
    ++sends;
    return ESP_OK;
}
int usb_modem_sms(unsigned a, unsigned b, unsigned c, modem27_message_t *m)
{ (void)a; (void)b; (void)c; (void)m; return ESP_FAIL; }
int usb_modem_balance(unsigned a, unsigned b, modem27_message_t *m)
{ assert(a==18 && b==1); strcpy(m->text,"Secret text 12.40 RUB"); return ESP_OK; }
int usb_modem_band(unsigned a, int b) { (void)a; (void)b; return ESP_FAIL; }
bool rb27_load_record(const char *key,void *data,size_t size)
{
    if(!strcmp(key,"x27_ussd")) { *(uint8_t *)data=1; return true; }
    if(!saved) return false;
    assert(size<=sizeof(record)); memcpy(data,record,size); return true;
}
int rb27_save_record(const char *key,const void *data,size_t size)
{
    assert(!strcmp(key,"x27_radio") && size<=sizeof(record));
    saved=true;
    memcpy(record,data,size);
    return ESP_OK;
}
static cJSON *out;
static int action(const char *op,const char *json)
{
    cJSON *in=cJSON_Parse(json);
    assert(in);
    cJSON_Delete(out);
    out=cJSON_CreateObject();
    int err=rb27_modem_action(op,in,out);
    cJSON_Delete(in);
    return err;
}
#define ITEM(name) cJSON_GetObjectItem(out,name)
static void status(const char *code)
{
    cJSON_Delete(out);
    out=cJSON_CreateObject();
    rb27_modem_status(out);
    char *json=cJSON_PrintUnformatted(out);
    assert(!strstr(json,"private") && !strstr(json,"12345678901") && !strstr(json,"Secret"));
    free(json);
    assert(!strcmp(cJSON_GetStringValue(ITEM("diagnosis")),code));
}
// Standby PPP has bound probes even when Ethernet remains selected.
#define LWIP_IPV6 1
#define ERR_RTE -4
typedef int err_t;
typedef int ip4_addr_t, ip6_addr_t;
struct pbuf;
struct netif;
typedef int (*netif_output_fn)(struct netif *,struct pbuf *,const ip4_addr_t *);
typedef int (*netif_output_ip6_fn)(struct netif *,struct pbuf *,const ip6_addr_t *);
struct netif { netif_output_fn output; netif_output_ip6_fn output_ip6; };
#include "rb27_modem_ppp.h"
static unsigned writes;
static int transmit(struct netif *n,struct pbuf *p,const int *ip)
{
    (void)n; (void)p; (void)ip;
    ++writes;
    return 0;
}
static void check_standby(void)
{
    struct netif n={transmit,transmit};
    router_profile.mode=WAN_ETH;
    router_profile.backup=WAN_PPP;
    assert(rb28_guard_ppp(&n)==ESP_OK);
    assert(rb28_guard_ppp(&n)==ESP_OK);
    assert(n.output(&n,NULL,NULL)==0 && n.output_ip6(&n,NULL,NULL)==0);
    home=false;
    assert(n.output(&n,NULL,NULL)==ERR_RTE && n.output_ip6(&n,NULL,NULL)==ERR_RTE);
    assert(writes==2);
    home=true;
    assert(n.output_ip6(&n,NULL,NULL)==0 && writes==3);
    spend=true;
    assert(n.output(&n,NULL,NULL)==ERR_RTE && n.output_ip6(&n,NULL,NULL)==ERR_RTE);
    assert(writes==3);
    status("spend");
    spend=false;
    router_profile.mode=WAN_PPP;
    router_profile.backup=WAN_NONE;
}
int main(void)
{
    home=false;
    unreadable=true;
    rb27_modem_policy_init();
    assert(rb27_roaming_blocked());
    unreadable=false;
    rb27_modem_policy_init();
    assert(!rb27_roaming_blocked());
    home=true;
    rb27_modem_init();
    rb27_modem_link(false,-1,-1);
    status("ppp");
    assert(!strcmp(cJSON_GetStringValue(ITEM("suggested")),"internet.mts.ru"));
    assert(ITEM("pci")->valueint==12 && ITEM("cellId")->valueint==0x123 && ITEM("earfcn")->valueint==700);
    mock.sim=SIM_PIN_NEEDED;
    status("pin");
    mock.sim=SIM_READY;
    mock.registration=3;
    status("denied");
    mock.registration=1;
    rb27_modem_link(true,1,0);
    status("dns");
    rb27_modem_link(true,1,1);
    status("ok");
    // Working non-LTE packet service can coexist with no EPS registration.
    mock.registration=0;
    status("ok");
    mock.registration=1;
    assert(action("policy","{\"homeOnly\":1,\"autoApn\":true}")==ESP_ERR_INVALID_ARG);
    assert(action("policy","{\"homeOnly\":true,\"autoApn\":true}")==ESP_OK);
    rb27_modem_policy_init();
    assert(!rb27_roaming_blocked());
    check_standby();
    rb27_modem_link(true,-1,-1);
    assert(!rb27_modem_restart_due(1,true,false,false) && validation==-1);
    assert(!rb27_modem_restart_due(91,true,false,false) && validation==0);
    validation=-1;
    rb27_modem_link(true,1,0);
    trial=true;
    assert(!rb27_modem_restart_due(92,true,false,false) && validation==-1);
    trial=false;
    assert(!rb27_modem_restart_due(93,true,false,false) && validation==0);
    rb27_modem_link(true,1,1);
    assert(!rb27_modem_restart_due(94,true,false,false) && validation==1);
    home=false;
    mock.registration=5;
    assert(rb27_roaming_blocked());
    status("roaming");
    attached=false;
    status("unverified");
    router_profile.mode=WAN_ETH;
    status("disabled");
    assert(!rb27_roaming_blocked());
    router_profile.mode=WAN_PPP;
    home=attached=true;
    mock.registration=1;
    policy.home_only=0;
    assert(!rb27_modem_poll_due(1)); // PPP is up and only Auto APN is enabled
    policy.home_only=1;
    assert(action("align","{\"enabled\":true}")==ESP_OK);
    assert(rb27_modem_poll_due(1));
    assert(!rb27_modem_poll_due(2));
    assert(rb27_modem_poll_due(3));
    assert(action("align","{\"enabled\":false}")==ESP_OK);
    assert(!rb27_modem_poll_due(5));
    assert(rb27_modem_poll_due(8));
    assert(action("send","{\"session\":18,\"phone\":\"+12345678901\",\"text\":\"private\"}")==ESP_ERR_INVALID_ARG);
    assert(action("send","{\"session\":19,\"confirm\":true,\"phone\":\"+12345678901\",\"text\":\"private\"}")!=ESP_OK);
    assert(action("send","{\"session\":18,\"confirm\":true,\"phone\":\"+1234\",\"text\":\"private\"}")!=ESP_OK);
    assert(!worker);
    const char *msg="{\"session\":18,\"confirm\":true,\"phone\":\"+12345678901\",\"text\":\"private\"}";
    assert(action("send",msg)==ESP_OK && ITEM("ticket")->valueint==321);
    assert(action("send",msg)!=ESP_OK);
    status("ok");
    worker(NULL);
    status("ok");
    assert(sends==1 && action("result","{\"ticket\":321}")==ESP_OK && cJSON_IsTrue(ITEM("success")));
    assert(!ITEM("text") && !ITEM("from"));
    assert(action("send",msg)!=ESP_OK); // duplicate cooldown
    assert(action("balanceOnly","{}")==ESP_OK && cJSON_IsTrue(ITEM("pending")));
    worker(NULL);
    assert(action("balanceOnly","{}")==ESP_OK && !strcmp(cJSON_GetStringValue(ITEM("amount")),"12.40 RUB"));
    assert(!ITEM("text"));
    now+=61000000;
    assert(action("send",msg)==ESP_OK);
    trial=true;
    worker(NULL);
    assert(sends==1);
    cJSON_Delete(out);
    puts("Modem 2.8 JSON actions, confirmations, privacy and diagnostics passed");
}
