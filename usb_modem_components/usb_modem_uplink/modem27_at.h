// Private to usb_modem_uplink.c. A separate CDC port allows unsolicited
// +CUSD to arrive after OK. Never redirect a request to the PPP data port.
#pragma once
#include "modem27_parse.h"
#include <inttypes.h>

static usbh_cdc_port_handle_t s_at_port;
static unsigned s_session;
static uint8_t s_address;
static bool s_quectel;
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
        .in_transfer_buffer_size = 256, .out_transfer_buffer_size = 128,
        .cbs.recv_data = modem27_rx
    };
    usbh_cdc_port_handle_t handle;
    if (usbh_cdc_port_open(&cfg, &handle) != ESP_OK) return;
    xSemaphoreTake(s_serial, portMAX_DELAY);
    s_at_port = handle;
    s_address = cfg.dev_addr;
    s_quectel = data->new_dev.device_desc->idVendor == 0x2c7c &&
                data->new_dev.device_desc->idProduct == 0x0125;
    s_radio = (modem27_radio_t){.session = ++s_session, .rsrp=-999, .rsrq_x2=-999, .sinr_x5=-999};
    s_has_at_port = true;
    xSemaphoreGive(s_serial);
}

static void modem27_detach(uint8_t address)
{
    // CDC closes the underlying port after this callback returns.
    xSemaphoreTake(s_serial, portMAX_DELAY);
    if (address == s_address) {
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
    if (!len || len > 127) return ESP_ERR_INVALID_ARG;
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
        else if (at_line(r->data, "OK\r\n") && (!ussd ||
                 (at_line(r->data, "+CUSD:") && r->len >= 2 && !strcmp(r->data+r->len-2, "\r\n")))) break;
        else if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(ussd ? 25000 : 1800)) status = ESP_ERR_TIMEOUT;
    }
    s_collect = NULL;
    xSemaphoreGive(s_serial);
    return status;
}

static bool modem27_ec25(unsigned session, at_reply_t *r)
{
    xSemaphoreTake(s_serial, portMAX_DELAY);
    bool known = s_quectel && s_session == session;
    xSemaphoreGive(s_serial);
    return known && modem27_query(session, "AT+CGMM\r", r, false) == ESP_OK &&
           (at_line(r->data, "EC25\r\n") || at_line(r->data, "Quectel EC25\r\n"));
}

static void modem27_read(char *operator_name, size_t op_len, int *rssi_dbm, char *network, size_t net_len)
{
    modem27_radio_t info;
    if (!usb_modem_radio(&info)) return;
    unsigned session = info.session;
    at_reply_t r;
    int rssi;
    info.rsrp = info.rsrq_x2 = info.sinr_x5 = -999;
    info.bands = 0;
    info.sms = info.ec25 = false;
    if (modem27_query(session, "AT+CSQ\r", &r, false) == ESP_OK) {
        const char *p = strstr(r.data, "+CSQ:");
        if (p && rssi_dbm && sscanf(p, "+CSQ: %3d", &rssi) == 1)
            *rssi_dbm = modem_csq_dbm(rssi);
        if (modem27_query(session, "AT+COPS?\r", &r, false) == ESP_OK)
            modem_parse_cops(r.data, operator_name, op_len, network, net_len);
        info.ec25 = modem27_ec25(session, &r);
        if (info.ec25) {
            if (modem27_query(session, "AT+QCSQ\r", &r, false) == ESP_OK) modem27_qcsq(r.data, &info);
            if (modem27_query(session, "AT+QCFG=\"band\"\r", &r, false) == ESP_OK)
                info.bands = modem27_band_mask(r.data);
        }
        if (info.rsrp == -999 && modem27_query(session, "AT+CESQ\r", &r, false) == ESP_OK)
            modem27_cesq(r.data, &info);
        if (modem27_query(session, "AT+CPMS?\r", &r, false) == ESP_OK) {
            const char *p = strstr(r.data, "+CPMS:");
            info.sms = p && sscanf(p, "+CPMS: \"%*8[A-Za-z]\" , %4u , %4u", &info.used, &info.total) == 2 &&
                       info.total && info.used <= info.total;
        }
    }
    xSemaphoreTake(s_serial, portMAX_DELAY);
    if (session == s_session) s_radio = info;
    xSemaphoreGive(s_serial);
}

esp_err_t usb_modem_sms(unsigned session, unsigned index, unsigned last, modem27_message_t *message)
{
    if (!s_control || !s_serial || !index || index > last || last > 9999 || last-index >= 8 || !message) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_control, pdMS_TO_TICKS(3000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    at_reply_t r;
    esp_err_t err = modem27_query(session, "AT+CMGF?\r", &r, false);
    bool restore = false;
    if (err == ESP_OK) {
        if (at_line(r.data, "+CMGF: 1\r")) {
            err = modem27_query(session, "AT+CMGF=0\r", &r, false);
            restore = err == ESP_OK;
        } else if (!at_line(r.data, "+CMGF: 0\r")) err = ESP_ERR_NOT_SUPPORTED;
    }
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
        NULL, "AT+CUSD=1,\"*100#\",15\r", "AT+CUSD=1,\"*102#\",15\r", "AT+CUSD=1,\"*105#\",15\r"
    };
    if (!s_control || !s_serial || !message || !preset ||
        preset >= sizeof(queries) / sizeof(*queries)) return ESP_ERR_INVALID_ARG;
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
