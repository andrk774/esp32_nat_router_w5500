#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "../usb_modem_components/usb_modem_uplink/modem_status.h"
#include "../usb_modem_components/usb_modem_uplink/modem27_parse.h"

// Simulate CDC transfers. A command can have several fragmented replies,
// time out, or lose the device before the first chunk arrives.
typedef int esp_err_t;
enum { ESP_OK, ESP_ERR_TIMEOUT, ESP_ERR_INVALID_SIZE, ESP_ERR_INVALID_RESPONSE,
       ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_ARG, ESP_ERR_NOT_SUPPORTED };
typedef unsigned TickType_t;
#define pdMS_TO_TICKS(n) (n)
#define portMAX_DELAY UINT32_MAX
#define pdTRUE 1
typedef int SemaphoreHandle_t;
typedef int *usbh_cdc_port_handle_t;
typedef struct {int modem_itf_num, at_itf_num;} usb_modem_id_t;
typedef struct {unsigned idVendor, idProduct;} device_t;
typedef struct {struct {unsigned dev_addr; device_t *device_desc;} new_dev;} usbh_cdc_device_event_data_t;
typedef struct {
    int dev_addr, itf_num, flags, in_transfer_buffer_size, out_transfer_buffer_size;
    struct {void (*recv_data)(usbh_cdc_port_handle_t, void *);} cbs;
} usbh_cdc_port_config_t;
#define USBH_CDC_FLAGS_DISABLE_NOTIFICATION 1
static atomic_bool s_has_at_port;
static int s_control = 1, serial_port;
static unsigned ticks;
static uint32_t xTaskGetTickCount(void) { return ticks; }
static bool xSemaphoreTake(int s, unsigned wait) { (void)wait; return s != 0; }
static void xSemaphoreGive(int s) { assert(s); }
static esp_err_t usbh_cdc_port_open(usbh_cdc_port_config_t *cfg, int **handle)
{
    assert(cfg->itf_num == 2 && cfg->cbs.recv_data);
    *handle = &serial_port;
    return ESP_OK;
}
typedef struct { const char *cmd; const char *reply; } transfer_t;
static const transfer_t *script;
static const char *chunk;
static size_t bytes;
static int usbh_cdc_write_bytes(int *port, const uint8_t *cmd, size_t n, unsigned wait)
{
    assert(!wait && port == &serial_port && script && script->cmd && !chunk);
    assert(n == strlen(script->cmd) && !memcmp(script->cmd, cmd, n));
    chunk = script++->reply;
    return ESP_OK;
}
static int usbh_cdc_get_rx_buffer_size(int *port, size_t *n)
{
    assert(port == &serial_port);
    *n = bytes;
    return ESP_OK;
}
static int usbh_cdc_read_bytes(int *port, uint8_t *buf, size_t *n, unsigned wait)
{
    assert(!wait && port == &serial_port && *n == bytes);
    memcpy(buf, chunk, bytes);
    return ESP_OK;
}
static void vTaskDelay(unsigned delta);
static unsigned dial_count;
static bool not_idle;
static esp_err_t usbh_modem_ppp_start(unsigned timeout)
{
    assert(!timeout);
    if (not_idle) return ESP_ERR_TIMEOUT;
    ++dial_count;
    return ESP_OK;
}
// Mock the IDF digest API and check its complete input for the CDC fixture.
static const uint32_t salt31[4]={21,34,55,89};
static int mbedtls_sha256(const uint8_t *input,size_t size,uint8_t digest[32],int short_digest)
{
    assert(!short_digest && size==35 && !memcmp(input,salt31,16));
    assert(!memcmp(input+16,"8900000000000000001",19));
    memset(digest,77,32);
    return 0;
}
static void mbedtls_platform_zeroize(void *p,size_t n) { memset(p,0,n); }
#include "../usb_modem_components/usb_modem_uplink/modem27_at.h"
static unsigned resets;
static esp_err_t restart_port(bool cycle_supply)
{
    assert(!cycle_supply);
    ++resets;
    return ESP_OK;
}
static void vTaskDelay(unsigned delta)
{
    ticks += delta;
    if (!chunk) return;
    if (!strcmp(chunk, "unplug")) {
        modem27_detach(1);
        chunk = NULL;
        return;
    }
    bytes = strlen(chunk);
    if (bytes > 11) bytes = 11;
    modem27_rx(&serial_port, NULL);
    chunk += bytes;
    if (!*chunk) chunk = NULL;
}

#define QCFG "AT+QCFG=\"band\"\r"
#define SMS_PDU "0000049121430008000000000000000C041F04400438043204350442"
#define GSM_PDU "00000491214300000000000000000005E8329BFD06"
static void test_io(void)
{
    s_serial = 1;
    device_t dev = {0x2c7c, 0x0125};
    usbh_cdc_device_event_data_t data = {{1, &dev}};
    modem27_radio_t radio;
    modem27_attach(&data, &(usb_modem_id_t){3, -1});
    assert(!usb_modem_radio(&radio));
    modem27_attach(&data, &(usb_modem_id_t){3, 3});
    assert(!usb_modem_radio(&radio));
    modem27_attach(&data, &(usb_modem_id_t){3, 2});
    assert(usb_modem_radio(&radio));
    unsigned session = radio.session;
    usb_modem_policy(true,true);
    modem28_dial();
    assert(!dial_count && !usb_modem_auto_apn());
    const transfer_t expected[] = {
        {"AT+CEREG?\r", "\r\n+CEREG: 0,1\r\nOK\r\n"},
        {"AT+CPIN?\r", "+CPIN: READY\r\nOK\r\n"},
        {"AT+CSQ\r", "\r\n+CSQ: 18,99\r\nOK\r\n"},
        {"AT+COPS?\r", "+COPS: 0,0,\"Sample\",7\r\nOK\r\n"},
        {"AT+CGMM\r", "AT+CGMM\r\r\nEC25\r\nOK\r\n"},
        {"AT+QCSQ\r", "+QCSQ: \"LTE\",-56,-85,133,-12\r\nOK\r\n"},
        {"AT+QENG=\"servingcell\"\r", "+QENG: \"servingcell\",\"CONNECT\",\"LTE\",\"FDD\",250,01,FA112,45,567,1,5,5\r\nOK\r\n"},
        {QCFG, "+QCFG: \"band\",0x3FF,0x800C5,0x0\r\nOK\r\n"},
        {"AT+CPMS?\r", "+CPMS: \"ME\",2,30,\"ME\",2,30\r\nOK\r\n"},
        {"AT+QDSIM=?\r", "+QDSIM: (0,1)\r\nOK\r\n"},
        {"AT+QDSIM?\r", "+QDSIM: 0\r\nOK\r\n"},
        {"AT+QCAINFO\r", "+QCAINFO: \"PCC\",567,100,\"LTE BAND 1\",1\r\nOK\r\n"},
        {"AT+QTEMP\r", "+QTEMP: \"xo_therm\",\"41\"\r\nOK\r\n"},
        {"AT+CRSM=176,28486,0,0,17\r", "ERROR\r\n"},
        {"AT+CGDCONT=1,\"IP\",\"internet.mts.ru\"\r", "OK\r\n"},
        {"AT+CMGF?\r", "+CMGF: 1\r\nOK\r\n"},
        {"AT+CMGF=0\r", "\r\nOK\r\n"},
        {"AT+CMGR=11\r", "+CMS ERROR: 321\r\n"},
        {"AT+CMGR=12\r", "+CMGR: 0,,28\r\n" SMS_PDU "\r\nOK\r\n"},
        {"AT+CMGF=1\r", "OK\r\n"},
        {"AT+CUSD=1,\"*100#\",15\r", "OK\r\n\r\n+CUSD: 0,\"Balance 3.50 RUB\",15\r\n"},
        {"AT+CUSD=1,\"*102#\",15\r", "\r\nOK\r\n"},
        {"AT+CUSD=2\r", "OK\r\n"},
        {"AT+CUSD=1,\"*155*0#\",15\r","OK\r\n+CUSD: 0,\"Remaining 1 GB\",15\r\n"},
        {"AT+CGMM\r", "EC20\r\nOK\r\n"},
        {"AT+CGMM\r", "EC25\r\nOK\r\n"},
        {QCFG, "+QCFG: \"band\",0,0x800C5,0\r\nOK\r\n"},
        {"AT+QCFG=\"band\",0,80000,0,0\r", "OK\r\n"},
        {"AT+CMGF?\r", "+CMGF: 1\r\nOK\r\n"},
        {"AT+CMGF=0\r", "OK\r\n"},
        {"AT+CMGS=17\r", "AT+CMGS=17\r\r\n> "},
        {"0001000B912143658709F1000804042F0021\032", "\r\n+CMGS: 42\r\nOK\r\n"},
        {"AT+CMGF=1\r", "OK\r\n"},
        {"AT+CMGF?\r", "+CMGF: 0\r\nOK\r\n"},
        {"AT+CMGS=17\r", "\r\n> "},
        {"0001000B912143658709F1000804042F0021\032", "\r\nOK\r\n"},
        {"AT+CMGF?\r", "+CMGF: 0\r\nOK\r\n"},
        {"AT+CMGS=17\r", NULL},
        {"\033", "\r\nOK\r\n"},
        {"AT+CGMM\r", "unplug"},
        {NULL,NULL}
    };
    script = expected;
    char op[32], network[16];
    int rssi = 0;
    modem27_read(op, sizeof(op), &rssi, network, sizeof(network));
    assert(usb_modem_radio(&radio));
    assert(radio.registration==1 && radio.sim==SIM_READY && radio.sector && radio.pci==45);
    assert(radio.band==1 && radio.slot==1 && radio.ca_count==1 && radio.ca[0]==1);
    assert(radio.temperature_valid && radio.temperature==41);
    assert(usb_modem_home());
    modem28_dial();
    modem28_dial();
    assert(dial_count==1 && !strcmp(usb_modem_auto_apn(),"internet.mts.ru"));
    ticks+=15001;
    assert(!usb_modem_home());
    assert(rssi == -77 && !strcmp(op, "Sample") && !strcmp(network, "LTE"));
    assert(radio.rsrp == -85 && radio.rsrq_x2 == -24 && radio.sinr_x5 == 33);
    assert(radio.sms && radio.used == 2 && radio.total == 30 && radio.bands == 0x800C5);
    modem27_message_t m = {0};
    assert(usb_modem_sms(session, 11, 19, &m) == ESP_ERR_INVALID_ARG);
    assert(usb_modem_sms(session, 11, 18, &m) == ESP_OK && m.slot == 12);
    assert(!strcmp(m.text, "Привет") && !strcmp(m.from, "+1234") && m.unread);
    assert(usb_modem_balance(session, 4, &m) == ESP_ERR_INVALID_ARG);
    assert(usb_modem_balance(session, 1, &m) == ESP_OK);
    assert(!strcmp(m.text, "Balance 3.50 RUB"));
    assert(usb_modem_balance(session, 2, &m) == ESP_ERR_TIMEOUT);
    assert(usb_modem_balance(session, 13, &m)==ESP_OK && !strcmp(m.text,"Remaining 1 GB"));
    assert(usb_modem_band(session, 99) == ESP_ERR_INVALID_ARG);
    assert(usb_modem_band(session, 20) == ESP_ERR_NOT_SUPPORTED);
    assert(usb_modem_band(session, 20) == ESP_OK);
    assert(usb_modem_send(session,"bad","test")==ESP_ERR_INVALID_ARG);
    assert(usb_modem_send(session,"+12345678901","Я!")==ESP_OK);
    assert(usb_modem_send(session,"+12345678901","Я!")==ESP_ERR_INVALID_RESPONSE);
    assert(usb_modem_send(session,"+12345678901","Я!")==ESP_ERR_TIMEOUT);
    assert(usb_modem_band(session, 1) != ESP_OK && !usb_modem_radio(&radio));
    modem27_attach(&data, &(usb_modem_id_t){3, 2});
    assert(usb_modem_balance(session, 1, &m) != ESP_OK);
    modem28_dial();
    assert(!usb_modem_auto_apn() && !usb_modem_home() && dial_count==1);
    assert(script->cmd == NULL);

    // Delayed registration and carrier discovery must not start a default
    // PPP session if the APN appears during the discovery window.
    usb_modem_policy(false,true);
    modem28_dial();
    ticks+=5000;
    s_radio.registration=1;
    atomic_store(&s_home_tick,ticks);
    modem28_dial();
    assert(dial_count==1);
    strcpy(s_radio.carrier,"MTS");
    const transfer_t late[]={{"AT+CGDCONT=1,\"IP\",\"internet.mts.ru\"\r","OK\r\n"},{NULL,NULL}};
    script=late;
    modem28_dial();
    assert(dial_count==2 && script->cmd==NULL);
    modem27_detach(1);
    modem27_attach(&data,&(usb_modem_id_t){3,2});
    ticks+=29999;
    modem28_dial();
    assert(dial_count==2);
    ++ticks;
    modem28_dial();
    assert(dial_count==3);
    ticks+=44999;
    s_radio.registration=1;
    strcpy(s_radio.carrier,"MTS");
    atomic_store(&s_home_tick,ticks);
    assert(!usb_modem_retry_apn(false));
    ++ticks;
    assert(usb_modem_retry_apn(false));
    assert(!usb_modem_retry_apn(false));

    // Reject a stale session, a different numbering scheme and a slot
    // changed on the modem. Exactly one write for the valid request.
    const transfer_t dual[]={
        {"AT+QDSIM=?\r", "+QDSIM: (1,2)\r\nOK\r\n"},
        {"AT+QDSIM=?\r", "+QDSIM: (0,1)\r\nOK\r\n"},
        {"AT+QDSIM?\r", "+QDSIM: 1\r\nOK\r\n"},
        {"AT+QDSIM=?\r", "+QDSIM: (0,1)\r\nOK\r\n"},
        {"AT+QDSIM?\r", "+QDSIM: 0\r\nOK\r\n"},
        {"AT+QDSIM=1\r", "OK\r\n"},
        {"AT+QDSIM=?\r", "+QDSIM: (0,1)\r\nOK\r\n"},
        {"AT+QDSIM?\r", "+QDSIM: 1\r\nOK\r\n"},
        {NULL,NULL}
    };
    script=dual;
    s_radio.slot=1;
    assert(usb_modem_switch(session,1,2)!=ESP_OK && script==dual);
    session=s_radio.session;
    assert(usb_modem_switch(session,1,2)!=ESP_OK);
    assert(usb_modem_switch(session,1,2)!=ESP_OK);
    assert(usb_modem_switch(session,1,2)==ESP_OK);
    assert(s_radio.session!=session && !usb_modem_home() && resets==1 && !script->cmd);
}

static void test_profiles(void)
{
    static const modem30_profile_t profiles[2]={{.mode=1,.apn="test.apn"},{.mode=2}};
    usb_modem_policy(true,false);
    usb_modem_profiles(profiles,1);
    device_t dev={0x2c7c,0x0125};
    usbh_cdc_device_event_data_t data={{1,&dev}};
    const usb_modem_id_t id={3,2};
    static const transfer_t apns[]={
        {"AT+CGDCONT=1,\"IP\",\"test.apn\"\r","OK\r\n"},
        {"AT+CGDCONT=1,\"IP\",\"m.tinkoff\"\r","OK\r\n"},
        {"AT+CGDCONT=1,\"IP\",\"internet.tele2.ru\"\r","OK\r\n"},
        {NULL,NULL}
    };
    static const transfer_t no_slot[]={
        {"AT+QDSIM=?\r","+QDSIM: (0,1)\r\nOK\r\n"},
        {"AT+QDSIM?\r","ERROR\r\n"},
        {"AT+QCAINFO\r","ERROR\r\n"},
        {"AT+QTEMP\r","ERROR\r\n"},
        {NULL,NULL}
    };
    static const transfer_t discovery[]={
        {"AT+QDSIM=?\r",NULL},
        {"AT+QCAINFO\r","ERROR\r\n"},
        {"AT+QTEMP\r","ERROR\r\n"},
        {"AT+QDSIM=?\r","+QDSIM: (0,\r\nOK\r\n"},
        {"AT+QDSIM=?\r","+QDSIM: (0,1)\r\nOK\r\n"},
        {"AT+QDSIM?\r","+QDSIM: 1\r\nOK\r\n"},
        {"AT+QDSIM=?\r","ERROR\r\n"},
        {"AT+QCAINFO\r","ERROR\r\n"},
        {"AT+QTEMP\r","ERROR\r\n"},
        {NULL,NULL}
    };
    script=discovery;
    modem27_detach(1);
    modem27_attach(&data,&id);
    s_radio.sim=SIM_READY;
    s_radio.registration=1;
    at_reply_t reply;
    unsigned before=dial_count;
    for (int i=0;i<2;i++) {
        modem29_read(&s_radio,&reply);
        assert(s_radio.slot_pending && !s_radio.slot);
        atomic_store(&s_home_tick,++ticks);
        modem28_dial();
        assert(dial_count==before);
        ticks+=5000;
    }
    modem29_read(&s_radio,&reply);
    assert(!s_radio.slot_pending && s_radio.slot==2);
    modem27_detach(1);
    modem27_attach(&data,&id);
    modem29_read(&s_radio,&reply);
    assert(!s_radio.slot_pending && !s_radio.slot && !script->cmd); // unsupported
    script=no_slot;
    modem27_detach(1);
    modem27_attach(&data,&id);
    s_radio.sim=SIM_READY;
    s_radio.registration=1;
    modem29_read(&s_radio,&reply);
    assert(s_radio.slot_pending && !s_radio.slot);
    atomic_store(&s_home_tick,++ticks);
    modem28_dial();
    assert(!script->cmd && dial_count==before); // never use another slot's manual APN
    script=apns;
    for(unsigned i=0;i<3;i++) {
        modem27_detach(1);
        modem27_attach(&data,&id);
        s_radio.registration=1; s_radio.sim=SIM_READY; s_radio.sample=1;
        s_radio.slot=i ? 2 : 1;
        strcpy(s_radio.carrier,"Tinkoff Mobile");
        strcpy(s_radio.plmn,"25020");
        modem28_dial(); // home guard still closed
        assert(script==apns+i);
        atomic_store(&s_home_tick,++ticks);
        not_idle=true;
        modem28_dial();
        not_idle=false;
        modem28_dial(); // no repeated CGDCONT while waiting for PPP to become idle
        assert(script==apns+i+1);
        ticks+=60000;
        assert(!usb_modem_retry_apn(false)); // stale CEREG
        atomic_store(&s_home_tick,ticks);
        if(!i) {
            assert(!usb_modem_auto_apn() && !usb_modem_retry_apn(false));
        } else if(i==1) {
            assert(usb_modem_retry_apn(false) && !usb_modem_retry_apn(false));
        } else {
            assert(!usb_modem_retry_apn(true));
            assert(usb_modem_radio(&s_radio) && s_radio.apn_state==APN30_VERIFIED);
            assert(!usb_modem_retry_apn(false));
        }
    }
}
static void test_card(void)
{
    static const transfer_t replies[]={
        {"AT+QCCID\r","+QCCID: 8900000000000000001\r\nOK\r\n"},
        {"AT+QCCID\r","+QCCID: 89\r\nOK\r\n"},
        {"AT+QCCID\r","unplug"},
        {NULL,NULL}
    };
    at_reply_t reply;
    script=replies;
    assert(!modem31_card(&s_radio,&reply,0) && script==replies);
    usb_modem_watch(salt31);
    s_radio.slot_pending=true;
    assert(!modem31_card(&s_radio,&reply,0) && script==replies);
    s_radio.slot_pending=false;
    uint64_t card=modem31_card(&s_radio,&reply,0);
    assert(card && !reply.data[0] && !reply.len);
    assert(modem31_card(&s_radio,&reply,card)==card && script==replies+1);
    ticks+=60000;
    assert(!modem31_card(&s_radio,&reply,card) && !reply.data[0]);
    ticks+=60000;
    assert(!modem31_card(&s_radio,&reply,0) && !script->cmd && !s_at_port);
    usb_modem_watch(NULL);
}

static void test_decode(void)
{
    char result[64];
    assert(modem27_ussd("+CUSD: 0,\"00310032002C00350020044004430431\",72\r\n", result, sizeof(result)));
    assert(!strcmp(result, "12,5 руб"));
    assert(!modem27_ussd("+CUSD: 0,\"0BAD0\",72", result, sizeof(result)));
    assert(!modem27_ussd("+CUSD: 2", result, sizeof(result)));
    assert(!modem27_ussd("+CUSD: 0,\"\xc0\x81\",15", result, sizeof(result)));
    assert(modem27_amount("Баланс -37,42 руб.", result, sizeof(result)) && !strcmp(result, "-37,42 RUB"));
    assert(!modem27_amount("Account +12345678910 RUB", result, sizeof(result)));
    assert(!modem27_amount("Password 100", result, sizeof(result)));
    assert(!modem27_amount("Balance 999.123 RUB", result, sizeof(result)));
    assert(!modem27_amount("100 руб", result, 4));
    modem27_message_t m = {0};
    assert(modem27_sms("+CMGR: 1,,20\r\n" GSM_PDU "\r\n", &m));
    assert(!m.unread && !strcmp(m.text, "hello"));
    assert(!modem27_sms("+CMGR: 3,,20\r\n" GSM_PDU "\r\n", &m));
    assert(!modem27_sms("+CMGR: 0,,20\r\nFF", &m));
    assert(!modem27_sms("+CMGR: 0,,20\r\n00FF11", &m));
    assert(!modem27_sms("+CMGR: 0,,20\r\n0000049121430008000000000000000100", &m));
    assert(!modem27_sms("+CMGR: 0,,20\r\n00400491214300080000000000000002FF00", &m));
    modem27_radio_t r = {.rsrp=-999, .rsrq_x2=-999};
    assert(!modem27_cesq("+CESQ: 99,99,255,255,255,255", &r));
    assert(modem27_cesq("+CESQ: 99,99,255,255,17,45", &r));
    assert(r.rsrp == -96 && r.rsrq_x2 == -23);
    assert(!modem27_qcsq("+QCSQ: \"LTE\",-70,255,255,255", &r));
    assert(!modem27_band_mask("+QCFG: \"band\",0,0xGG,0"));
    assert(!modem27_band_mask("+QCFG: \"band\",0,0xFFFFFFFFFFFFFFFF1,0"));
}

// Isolate a dedicated AT port from PPP link health. Even an error or
// partial unsolicited response proves the modem is still transmitting.
static void test_silence(void)
{
    device_t dev={0x2cb7,0x0d01};
    usbh_cdc_device_event_data_t data={{1,&dev}};
    static const transfer_t commands[]={
        {"AT+CEREG?\r",NULL},{"AT+CPIN?\r",NULL},{"AT+CSQ\r",NULL},
        {"AT+CEREG?\r",NULL},{"AT+CPIN?\r","ERROR\r\n"},{"AT+CSQ\r",NULL},
        {"AT+CEREG?\r",NULL},{"AT+CPIN?\r",NULL},{"AT+CSQ\r","RING\r\n"},
        {"AT+CEREG?\r","unplug"},{NULL,NULL}
    };
    modem27_detach(1);
    modem27_attach(&data,&(usb_modem_id_t){3,2});
    script=commands;
    modem27_radio_t radio;
    for (unsigned poll=1;poll<=3;poll++) {
        modem27_read(NULL,0,NULL,NULL,0);
        assert(usb_modem_radio(&radio) && radio.sample==poll && radio.silent==(poll==1));
    }
    modem27_read(NULL,0,NULL,NULL,0);
    assert(!usb_modem_radio(&radio) && !script->cmd);
}

static void test_recovery(void)
{
    modem27_recovery_t r = {0};
    assert(!modem27_restart(&r, 0, false, true, false));
    assert(!modem27_restart(&r, 119, false, true, false));
    assert(modem27_restart(&r, 120, false, true, false));
    assert(r.next == 300);
    assert(!modem27_restart(&r, 121, false, true, false));
    assert(!modem27_restart(&r, 299, false, true, false));
    assert(modem27_restart(&r, 300, false, true, false));
    assert(r.next == 660);
    assert(!modem27_restart(&r, 301, true, true, false));
    assert(!modem27_restart(&r, 450, false, true, false));
    assert(!modem27_restart(&r, 659, false, true, false));
    assert(modem27_restart(&r, 660, false, true, false));
    assert(!modem27_restart(&r, 661, true, true, false));
    assert(!modem27_restart(&r, 961, true, true, false));
    assert(!r.next && !r.attempts);
    assert(!modem27_restart(&r, 2000, false, false, false));
    assert(modem27_restart(&r, 2001, true, false, true));
    for (int n = 0; n < 50; n++) assert(modem27_restart(&r, 2100+n, false, true, true));
    assert(r.next == 2149 + 1800);
}

int main(void)
{
    test_io();
    test_profiles();
    test_card();
    test_decode();
    test_recovery();
    test_silence();
    puts("Modem 2.7 mocked CDC, parser and recovery tests passed");
}
