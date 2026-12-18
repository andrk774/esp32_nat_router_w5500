// Private to usb_modem_uplink.c. A separate CDC port allows unsolicited
// +CUSD to arrive after OK. Never redirect a request to the PPP data port.
#pragma once
#include "modem29_parse.h"
#include <inttypes.h>

static usbh_cdc_port_handle_t s_at_port;
static unsigned s_session;
static atomic_uint s_home_tick;
static bool s_home_only, s_auto_apn, s_dial_sent;
static bool s_fallback, s_retried_apn;
static TickType_t s_attach_tick, s_fallback_tick;
static _Atomic(const char *) s_applied_apn;

void usb_modem_policy(bool home_only, bool automatic_apn)
{
    s_home_only = home_only;
    s_auto_apn = automatic_apn;
}

const char *usb_modem_auto_apn(void)
{
    return atomic_load(&s_applied_apn);
}

// Called from the IP output hook as well as the WAN monitor. A slow AT
// command cannot hold a packet lock or renew a stale home registration.
bool usb_modem_home(void)
{
    unsigned stamp = atomic_load(&s_home_tick);
    if (!stamp) return false;
    if ((unsigned)xTaskGetTickCount()-stamp < pdMS_TO_TICKS(15000)) return true;
    atomic_compare_exchange_strong(&s_home_tick, &stamp, 0);
    return false;
}
static uint8_t s_address;
static bool s_quectel, s_ec25_id;
static SemaphoreHandle_t s_serial;
static modem27_radio_t s_radio;
typedef esp_err_t (*modem_power_fn)(bool on);
static _Atomic(modem_power_fn) s_power;

typedef struct {
    char data[768];
    size_t len;
    bool overflow;
} at_reply_t;
static at_reply_t *s_collect; // valid only under s_serial

void usb_modem_power_hook(esp_err_t (*power)(bool on))
{
    atomic_store(&s_power, power);
}

static void modem27_rx(usbh_cdc_port_handle_t port, void *unused)
{
    (void)unused;
    uint8_t buf[256];
    size_t n = 0;
    if (usbh_cdc_get_rx_buffer_size(port, &n) != ESP_OK || n > sizeof(buf) || !n ||
        usbh_cdc_read_bytes(port, buf, &n, 0) != ESP_OK) return;
    xSemaphoreTake(s_serial, portMAX_DELAY);
    at_reply_t *r = s_collect;
    if (port == s_at_port && r) {
        if (n >= sizeof(r->data) - r->len || memchr(buf, 0, n)) r->overflow = true;
        else {
            memcpy(r->data + r->len, buf, n);
            r->len += n;
            r->data[r->len] = 0;
        }
    }
    xSemaphoreGive(s_serial);
}

static void modem27_attach(usbh_cdc_device_event_data_t *data, const usb_modem_id_t *id)
{
    if (id->at_itf_num < 0 || id->at_itf_num > 255 ||
        id->at_itf_num == id->modem_itf_num || s_has_at_port) return;
    usbh_cdc_port_config_t cfg = {
        .dev_addr = data->new_dev.dev_addr,
        .itf_num = id->at_itf_num,
        .flags = USBH_CDC_FLAGS_DISABLE_NOTIFICATION,
        .in_transfer_buffer_size = 256, .out_transfer_buffer_size = 320,
        .cbs.recv_data = modem27_rx
    };
    usbh_cdc_port_handle_t handle;
    if (usbh_cdc_port_open(&cfg, &handle) != ESP_OK) return;
    xSemaphoreTake(s_serial, portMAX_DELAY);
    s_at_port = handle;
    s_attach_tick = xTaskGetTickCount();
    s_address = cfg.dev_addr;
    uint16_t pid=data->new_dev.device_desc->idProduct;
    s_quectel = data->new_dev.device_desc->idVendor == 0x2c7c &&
                (pid==0x0125 || pid==0x0306);
    s_ec25_id=s_quectel && pid==0x0125;
    s_radio = (modem27_radio_t){.session = ++s_session, .registration=-1, .rssi=-999, .rsrp=-999, .rsrq_x2=-999, .sinr_x5=-999};
    s_has_at_port = true;
    xSemaphoreGive(s_serial);
}

static void modem27_detach(uint8_t address)
{
    // CDC closes the underlying port after this callback returns.
    xSemaphoreTake(s_serial, portMAX_DELAY);
    if (address == s_address || !s_at_port) {
        s_fallback = s_dial_sent = false;
        atomic_store(&s_applied_apn, NULL);
        atomic_store(&s_home_tick, 0);
        s_has_at_port = false;
        s_at_port = NULL;
        s_collect = NULL;
        ++s_session;
    }
    xSemaphoreGive(s_serial);
}

bool usb_modem_radio(modem27_radio_t *radio)
{
    if (!s_serial || !s_has_at_port) return false;
    xSemaphoreTake(s_serial, portMAX_DELAY);
    bool ok = s_at_port != NULL;
    if (ok) *radio = s_radio;
    xSemaphoreGive(s_serial);
    return ok;
}

static bool at_line(const char *r, const char *prefix)
{
    size_t n = strlen(prefix);
    while (*r) {
        if (!strncmp(r, prefix, n)) return strchr(r, '\n') != NULL;
        r = strchr(r, '\n');
        if (!r) return false;
        ++r;
    }
    return false;
}

// s_control serializes complete operations. s_serial only guards the brief
// nonblocking USB write, response copy and unplug. Recheck the session for
// every command so an unplug/replug cannot redirect a write to another SIM.
static esp_err_t modem27_query(unsigned session, const char *cmd, at_reply_t *r, bool ussd)
{
    size_t len = strlen(cmd);
    bool prompt = !strncmp(cmd, "AT+CMGS=", 8);
    bool submitting = len && cmd[len-1]==0x1a;
    if (!len || len > (submitting ? MODEM28_PDU-1 : 127)) return ESP_ERR_INVALID_ARG;
    *r = (at_reply_t){0};
    xSemaphoreTake(s_serial, portMAX_DELAY);
    esp_err_t status = ESP_ERR_INVALID_STATE;
    if (s_at_port && session == s_session) {
        s_collect = r;
        status = usbh_cdc_write_bytes(s_at_port, (const uint8_t *)cmd, len, 0);
    }
    TickType_t start = xTaskGetTickCount();
    while (status == ESP_OK) {
        xSemaphoreGive(s_serial);
        vTaskDelay(pdMS_TO_TICKS(20) + 1);
        xSemaphoreTake(s_serial, portMAX_DELAY);
        if (s_session != session || !s_at_port) status = ESP_ERR_INVALID_STATE;
        else if (r->overflow) status = ESP_ERR_INVALID_SIZE;
        else if (at_line(r->data, "ERROR\r") || at_line(r->data, "+CME ERROR:") ||
                 at_line(r->data, "+CMS ERROR:")) status = ESP_ERR_NOT_SUPPORTED;
        else if (prompt && (!strcmp(r->data, "> ") || strstr(r->data, "\r\n> "))) break;
        else if (!prompt && at_line(r->data, "OK\r\n") && (!ussd ||
                 (at_line(r->data, "+CUSD:") && r->len >= 2 && !strcmp(r->data+r->len-2, "\r\n")))) break;
        else if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(submitting ? 65000 : ussd ? 25000 : 1800)) status = ESP_ERR_TIMEOUT;
    }
    s_collect = NULL;
    xSemaphoreGive(s_serial);
    return status;
}

static bool modem27_ec25(unsigned session, at_reply_t *r)
{
    xSemaphoreTake(s_serial, portMAX_DELAY);
    bool known = s_ec25_id && s_session == session;
    xSemaphoreGive(s_serial);
    return known && modem27_query(session, "AT+CGMM\r", r, false) == ESP_OK &&
           (at_line(r->data, "EC25\r\n") || at_line(r->data, "Quectel EC25\r\n"));
}

static unsigned modem29_read_slot(unsigned session, at_reply_t *r)
{
    if (modem27_query(session,"AT+QDSIM=?\r",r,false)!=ESP_OK || !modem29_dual(r->data))
        return 0;
    return modem27_query(session,"AT+QDSIM?\r",r,false)==ESP_OK ? modem29_slot(r->data) : 0;
}

// Called only by the serialized PPP reader. Limit extra queries during
// alignment and roaming checks. An unplug drops every cached capability.
static void modem29_read(modem27_radio_t *info, at_reply_t *r)
{
    static unsigned checked;
    static TickType_t when;
    unsigned session=info->session;
    xSemaphoreTake(s_serial,portMAX_DELAY);
    bool supported=s_quectel && s_session==session;
    if (supported && checked==session && xTaskGetTickCount()-when<pdMS_TO_TICKS(30000)) {
        info->ca_count=s_radio.ca_count;
        memcpy(info->ca,s_radio.ca,sizeof(info->ca));
        info->temperature_valid=s_radio.temperature_valid;
        info->temperature=s_radio.temperature;
        info->slot=s_radio.slot;
        supported=false;
    }
    xSemaphoreGive(s_serial);
    if (!supported) return;
    checked=session;
    when=xTaskGetTickCount();
    info->slot=modem29_read_slot(session,r);
    if (modem27_query(session,"AT+QCAINFO\r",r,false)==ESP_OK) modem29_ca(r->data,info);
    if (modem27_query(session,"AT+QTEMP\r",r,false)==ESP_OK) modem29_temperature(r->data,info);
}

static void modem27_read(char *operator_name, size_t op_len, int *rssi_dbm, char *network, size_t net_len)
{
    modem27_radio_t info;
    if (!usb_modem_radio(&info)) return;
    unsigned session = info.session;
    at_reply_t r;
    int rssi;
    info = (modem27_radio_t){.session=session, .registration=-1, .rssi=-999,
        .rsrp=-999, .rsrq_x2=-999, .sinr_x5=-999, .sample=info.sample+1};
    if (modem27_query(session, "AT+CEREG?\r", &r, false)==ESP_OK)
        info.registration = modem28_registration(r.data, &info);
    xSemaphoreTake(s_serial, portMAX_DELAY);
    if (session == s_session)
        atomic_store(&s_home_tick,info.registration==1 ? (unsigned)xTaskGetTickCount() : 0);
    xSemaphoreGive(s_serial);
    esp_err_t pin = modem27_query(session, "AT+CPIN?\r", &r, false);
    if (pin==ESP_OK) {
        if (at_line(r.data, "+CPIN: READY\r")) info.sim = SIM_READY;
        else if (at_line(r.data, "+CPIN: SIM PIN\r")) info.sim = SIM_PIN_NEEDED;
        else if (at_line(r.data, "+CPIN: SIM PUK\r")) info.sim = SIM_PUK_NEEDED;
    } else if (pin==ESP_ERR_NOT_SUPPORTED && (at_line(r.data, "+CME ERROR: 10\r") ||
               at_line(r.data, "+CME ERROR: SIM not inserted\r"))) info.sim = SIM_MISSING;
    if (modem27_query(session, "AT+CSQ\r", &r, false) == ESP_OK) {
        const char *p = strstr(r.data, "+CSQ:");
        if (p && sscanf(p, "+CSQ: %3d", &rssi) == 1) {
            info.rssi = modem_csq_dbm(rssi);
            if (rssi_dbm) *rssi_dbm = info.rssi;
        }
        if (modem27_query(session, "AT+COPS?\r", &r, false) == ESP_OK)
            modem_parse_cops(r.data, info.carrier, sizeof(info.carrier), network, net_len);
        if (operator_name && op_len) snprintf(operator_name, op_len, "%s", info.carrier);
        info.ec25 = modem27_ec25(session, &r);
        if (info.ec25) {
            if (modem27_query(session, "AT+QCSQ\r", &r, false) == ESP_OK) modem27_qcsq(r.data, &info);
        }
        xSemaphoreTake(s_serial,portMAX_DELAY);
        bool quectel=s_quectel && session==s_session;
        xSemaphoreGive(s_serial);
        if (quectel && modem27_query(session,"AT+QENG=\"servingcell\"\r",&r,false)==ESP_OK)
            modem28_qeng(r.data,&info);
        if (info.ec25 && modem27_query(session,"AT+QCFG=\"band\"\r",&r,false)==ESP_OK)
            info.bands=modem27_band_mask(r.data);
        if (info.rsrp == -999 && modem27_query(session, "AT+CESQ\r", &r, false) == ESP_OK)
            modem27_cesq(r.data, &info);
        if (modem27_query(session, "AT+CPMS?\r", &r, false) == ESP_OK) {
            const char *p = strstr(r.data, "+CPMS:");
            info.sms = p && sscanf(p, "+CPMS: \"%*8[A-Za-z]\" , %4u , %4u", &info.used, &info.total) == 2 &&
                       info.total && info.used <= info.total;
        }
    }
    modem29_read(&info,&r);
    xSemaphoreTake(s_serial, portMAX_DELAY);
    if (session == s_session) s_radio = info;
    xSemaphoreGive(s_serial);
}

// Policy-enabled PPP uses the driver's nonblocking manual start, after
// the first radio read. A new USB session always redetects the network.
static void modem28_dial(void)
{
    if (!s_home_only && !s_auto_apn) return;
    xSemaphoreTake(s_serial, portMAX_DELAY);
    modem27_radio_t info = s_radio;
    unsigned session = s_session;
    bool attached = s_at_port != NULL, started = s_dial_sent;
    TickType_t age = xTaskGetTickCount() - s_attach_tick;
    xSemaphoreGive(s_serial);
    if (started || (s_home_only && (!attached || !usb_modem_home()))) return;
    // Let an idle modem finish registration first. If a modem lacks
    // extended AT reporting, APN auto alone retains the modem default.
    if (attached && info.registration>=0 && info.registration!=1 && info.registration!=5) return;
    const char *apn = attached && s_auto_apn && usb_modem_home() ? modem28_detect(&info) : NULL;
    // CEREG and COPS can lag the first AT response by several seconds.
    if (attached && s_auto_apn && !apn && age<pdMS_TO_TICKS(30000)) return;
    if (apn && !usb_modem_auto_apn()) {
        char cmd[80];
        at_reply_t r;
        snprintf(cmd, sizeof(cmd), "AT+CGDCONT=1,\"IP\",\"%s\"\r", apn);
        if (modem27_query(session, cmd, &r, false)==ESP_OK) {
            xSemaphoreTake(s_serial, portMAX_DELAY);
            if (session==s_session) atomic_store(&s_applied_apn, apn);
            xSemaphoreGive(s_serial);
        }
    }
    xSemaphoreTake(s_serial, portMAX_DELAY);
    if (session==s_session && (!s_home_only || usb_modem_home()) &&
        usbh_modem_ppp_start(0)==ESP_OK) {
        s_dial_sent = true;
        s_fallback = attached && s_auto_apn && !usb_modem_auto_apn();
        s_fallback_tick = xTaskGetTickCount();
    }
    xSemaphoreGive(s_serial);
}

// Once per boot, recover a default-profile dial that never obtained an
// address and whose home APN subsequently became known. Never interrupt
// a working session. The WAN monitor owns the actual USB restart.
bool usb_modem_retry_apn(bool connected)
{
    if (!s_auto_apn || !s_serial || xSemaphoreTake(s_serial,0)!=pdTRUE) return false;
    if (connected) s_fallback=false;
    bool retry = s_fallback && !s_retried_apn && usb_modem_home() &&
        xTaskGetTickCount()-s_fallback_tick>=pdMS_TO_TICKS(45000) && modem28_detect(&s_radio);
    if (retry) s_retried_apn=true;
    xSemaphoreGive(s_serial);
    return retry;
}

static esp_err_t modem28_pdu_mode(unsigned session, at_reply_t *r, bool *restore)
{
    *restore = false;
    esp_err_t err = modem27_query(session, "AT+CMGF?\r", r, false);
    if (err != ESP_OK || at_line(r->data, "+CMGF: 0\r")) return err;
    if (!at_line(r->data, "+CMGF: 1\r")) return ESP_ERR_NOT_SUPPORTED;
    err = modem27_query(session, "AT+CMGF=0\r", r, false);
    *restore = err==ESP_OK;
    return err;
}

esp_err_t usb_modem_send(unsigned session, const char *phone, const char *text)
{
    char pdu[MODEM28_PDU];
    int len = modem28_submit(phone, text, pdu);
    if (!len) return ESP_ERR_INVALID_ARG;
    if (!s_control || !s_serial) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_control, pdMS_TO_TICKS(3000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    at_reply_t r;
    bool restore;
    esp_err_t err = modem28_pdu_mode(session, &r, &restore);
    if (err == ESP_OK) {
        char cmd[24];
        snprintf(cmd, sizeof(cmd), "AT+CMGS=%d\r", len);
        err = modem27_query(session, cmd, &r, false);
        if (err==ESP_OK) {
            // One transfer and no retries. A missing reply after Ctrl-Z
            // is ambiguous and retransmission could charge twice.
            err = modem27_query(session, pdu, &r, false);
            if (err==ESP_OK) {
                const char *ack = strstr(r.data, "+CMGS:");
                unsigned reference;
                char end;
                if (!ack || (ack!=r.data && ack[-1]!='\n') ||
                    sscanf(ack, "+CMGS: %3u%c", &reference, &end)!=2 || reference>255 ||
                    (end!='\r' && end!=',')) err = ESP_ERR_INVALID_RESPONSE;
            }
        }
        if (err!=ESP_OK && err!=ESP_ERR_NOT_SUPPORTED && err!=ESP_ERR_INVALID_RESPONSE)
            modem27_query(session, "\033", &r, false); // cancel an unfinished prompt
    }
    if (restore) modem27_query(session, "AT+CMGF=1\r", &r, false);
    memset(pdu, 0, sizeof(pdu));
    memset(&r, 0, sizeof(r));
    xSemaphoreGive(s_control);
    return err;
}

esp_err_t usb_modem_sms(unsigned session, unsigned index, unsigned last, modem27_message_t *message)
{
    if (!s_control || !s_serial || !index || index > last || last > 9999 || last-index >= 8 || !message) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_control, pdMS_TO_TICKS(3000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    at_reply_t r;
    bool restore;
    esp_err_t err = modem28_pdu_mode(session, &r, &restore);
    if (err == ESP_OK) {
        TickType_t start = xTaskGetTickCount();
        // CPMS reports counts, not slot numbers. Limit each search to
        // eight slots, stop at the first received SMS or a transport fault.
        for (unsigned slot = index; slot <= last; ++slot) {
            char cmd[32];
            snprintf(cmd, sizeof(cmd), "AT+CMGR=%u\r", slot);
            err = modem27_query(session, cmd, &r, false);
            if (err == ESP_OK) {
                message->slot = slot;
                if (modem27_sms(r.data, message)) break;
                err = ESP_ERR_INVALID_RESPONSE;
            } else if (err == ESP_ERR_NOT_SUPPORTED && at_line(r.data, "+CMS ERROR:")) {
                message->slot = slot;
            } else break;
            if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(2500)) break;
        }
    }
    if (restore) modem27_query(session, "AT+CMGF=1\r", &r, false);
    memset(&r, 0, sizeof(r));
    xSemaphoreGive(s_control);
    return err;
}

esp_err_t usb_modem_balance(unsigned session, unsigned preset, modem27_message_t *message)
{
    static const char *const queries[] = {
        NULL, "AT+CUSD=1,\"*100#\",15\r", "AT+CUSD=1,\"*102#\",15\r", "AT+CUSD=1,\"*105#\",15\r",
        [11]="AT+CUSD=1,\"*100*1#\",15\r",
        [12]="AT+CUSD=1,\"*558#\",15\r",
        [13]="AT+CUSD=1,\"*155*0#\",15\r"
    };
    if (!s_control || !s_serial || !message || !preset ||
        preset >= sizeof(queries) / sizeof(*queries) || !queries[preset]) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_control, pdMS_TO_TICKS(3000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    at_reply_t r;
    esp_err_t err = modem27_query(session, queries[preset], &r, true);
    if (err == ESP_OK && !modem27_ussd(r.data, message->text, sizeof(message->text)))
        err = ESP_ERR_INVALID_RESPONSE;
    if (err == ESP_ERR_TIMEOUT || (at_line(r.data, "+CUSD: 1") || at_line(r.data, "+CUSD:1")))
        modem27_query(session, "AT+CUSD=2\r", &r, false);
    memset(&r, 0, sizeof(r));
    xSemaphoreGive(s_control);
    return err;
}

esp_err_t usb_modem_band(unsigned session, int band)
{
    if (!s_control || !s_serial || !modem27_valid_band(band)) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_control, pdMS_TO_TICKS(3000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    at_reply_t r;
    esp_err_t err = ESP_ERR_NOT_SUPPORTED;
    if (modem27_ec25(session, &r) && modem27_query(session, "AT+QCFG=\"band\"\r", &r, false) == ESP_OK &&
        modem27_band_mask(r.data)) {
        uint64_t mask = band ? UINT64_C(1) << (band - 1) : UINT64_C(0x7fffffffffffffff);
        char cmd[80];
        // Zero GW/TD-SCDMA masks preserve their settings. Final 0 defers
        // changes to the next modem boot instead of interrupting PPP.
        snprintf(cmd, sizeof(cmd), "AT+QCFG=\"band\",0,%" PRIX64 ",0,0\r", mask);
        err = modem27_query(session, cmd, &r, false);
        if (err == ESP_OK) {
            xSemaphoreTake(s_serial, portMAX_DELAY);
            if (session == s_session) s_radio.bands = mask;
            xSemaphoreGive(s_serial);
        }
    }
    xSemaphoreGive(s_control);
    return err;
}

static esp_err_t restart_port(bool cycle_supply);

esp_err_t usb_modem_switch(unsigned session, unsigned from, unsigned to)
{
    if (!s_control || !s_serial || from<1 || from>2 || to!=3-from) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_control,pdMS_TO_TICKS(3000))!=pdTRUE) return ESP_ERR_TIMEOUT;
    at_reply_t r;
    modem27_radio_t info;
    esp_err_t err=ESP_ERR_NOT_SUPPORTED;
    if (usb_modem_radio(&info) && info.session==session && info.slot==from &&
        modem29_read_slot(session,&r)==from) {
        // Invalidate roaming permission before issuing a SIM-changing command.
        atomic_store(&s_home_tick,0);
        err=modem27_query(session,to==1 ? "AT+QDSIM=0\r" : "AT+QDSIM=1\r",&r,false);
        // An ambiguous result may still have changed the SIM. Invalidate
        // pending replies and APN selection, never blindly retry the write.
        if (err==ESP_OK || err==ESP_ERR_TIMEOUT) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            if (err==ESP_OK && modem29_read_slot(session,&r)!=to) err=ESP_ERR_INVALID_RESPONSE;
            xSemaphoreTake(s_serial,portMAX_DELAY);
            bool same=session==s_session && s_at_port;
            if (same) {
                s_radio=(modem27_radio_t){.session=++s_session,.registration=-1,.rssi=-999,
                    .rsrp=-999,.rsrq_x2=-999,.sinr_x5=-999};
                s_fallback=s_dial_sent=false;
                atomic_store(&s_applied_apn,NULL);
            }
            xSemaphoreGive(s_serial);
            // Re-enumerate PPP without toggling an external supply. Some
            // modems re-enumerate themselves and need no further action.
            if (same) {
                esp_err_t restarted=restart_port(false);
                if (err==ESP_OK) err=restarted;
            }
        }
    }
    xSemaphoreGive(s_control);
    return err;
}
