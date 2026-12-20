/* USB 4G/LTE modem uplink - see usb_modem_uplink.h */

#include "sdkconfig.h"

#if CONFIG_USB_MODEM_UPLINK

#include <stdatomic.h>
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "iot_usbh_cdc.h"
#include "iot_eth.h"
#include "iot_eth_netif_glue.h"
#include "usb_modem_uplink.h"
#include "iot_usbh_modem.h"
#include "iot_usbh_rndis.h"
#include "iot_usbh_ecm.h"
#include "modem_status.h"

static const char *TAG = "usb_modem";

typedef enum { MODE_UNSET, MODE_PPP, MODE_RNDIS, MODE_ECM } usb_mode_t;
#if CONFIG_ROUTER_UNIVERSAL
static usb_mode_t s_mode;
#elif CONFIG_UPLINK_USB_MODEM_PPP
static const usb_mode_t s_mode = MODE_PPP;
#elif CONFIG_USB_MODEM_NET_RNDIS
static const usb_mode_t s_mode = MODE_RNDIS;
#else
static const usb_mode_t s_mode = MODE_ECM;
#endif

#ifdef CONFIG_USB_MODEM_APN
static const char *s_apn = CONFIG_USB_MODEM_APN;
#else
static const char *s_apn = "";
#endif

static bool s_initialized;
static esp_netif_t *s_netif = NULL;
static iot_eth_handle_t s_eth_handle;
static SemaphoreHandle_t s_control;

void usb_modem_configure(const char *mode, const char *apn)
{
    if (s_initialized) return;
#if CONFIG_ROUTER_UNIVERSAL
    if (mode && !strcmp(mode, "ppp")) s_mode = MODE_PPP;
    else if (mode && !strcmp(mode, "rndis")) s_mode = MODE_RNDIS;
    else if (mode && !strcmp(mode, "ecm")) s_mode = MODE_ECM;
    else s_mode = MODE_UNSET;
#endif
    if (s_mode == MODE_PPP && apn) {
        static char runtime_apn[64];
        /* The driver inserts the APN into a quoted AT+CGDCONT command. */
        if (strlen(apn) >= sizeof(runtime_apn) || strpbrk(apn, "\"\\\r\n")) {
            s_apn = NULL;
            return;
        }
        strlcpy(runtime_apn, apn, sizeof(runtime_apn));
        s_apn = runtime_apn;
    }
}

static esp_err_t install_usb_host(void)
{
    usbh_cdc_driver_config_t cdc_cfg = {
        .task_stack_size = 4 * 1024,
        .task_priority = configMAX_PRIORITIES - 1,
        .task_coreid = 0,
        .skip_init_usb_host_driver = false,
    };
    return usbh_cdc_driver_install(&cdc_cfg);
}

/* Modems with known PPP / AT interface numbers. List taken from Espressif's
 * usb_cdc_4g_module example; an extra entry can be added from menuconfig
 * (USB_MODEM_CUSTOM_*) for modems that are not listed here. */
static const usb_modem_id_t s_modem_id_list[] = {
#if CONFIG_USB_MODEM_CUSTOM_VID
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, CONFIG_USB_MODEM_CUSTOM_VID, CONFIG_USB_MODEM_CUSTOM_PID},
     CONFIG_USB_MODEM_CUSTOM_MODEM_ITF, CONFIG_USB_MODEM_CUSTOM_AT_ITF, "Custom (menuconfig)"},
#endif
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x1782, 0x4d11}, 2, -1, "China Mobile ML302 / Fibocom MC610-EU"},
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x1E0E, 0x9011}, 5, -1, "SIMCom A7600C1 / A7670E"},
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x1E0E, 0x9205}, 2, -1, "SIMCom SIM7080G"},
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x2CB7, 0x0D01}, 2, 6,  "Fibocom LE270-CN"},
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x2C7C, 0x6001}, 4, -1, "Quectel EC600N-CN"},
#if CONFIG_ROUTER_UNIVERSAL
    {.match_id = {.match_flags = USB_DEVICE_ID_MATCH_VID_PID | USB_DEVICE_ID_MATCH_INT_NUMBER |
                                 USB_DEVICE_ID_MATCH_INT_CLASS,
                  .idVendor = 0x2C7C, .idProduct = 0x0306,
                  .bInterfaceClass = 0xff, .bInterfaceNumber = 3}, 3, 2, "Quectel EP06 / EG06"},
    /* EC25 composite layouts have a vendor-specific modem port #3, AT on
     * #2. Keep the single-port profile below for other configurations. */
    {.match_id = {.match_flags = USB_DEVICE_ID_MATCH_VID_PID | USB_DEVICE_ID_MATCH_INT_NUMBER |
                                 USB_DEVICE_ID_MATCH_INT_CLASS,
                  .idVendor = 0x2C7C, .idProduct = 0x0125,
                  .bInterfaceClass = 0xff, .bInterfaceNumber = 3}, 3, 2, "Quectel EC20 / EC25 (dual)"},
#endif
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x2C7C, 0x0125}, 2, -1, "Quectel EC20 / EC25"},
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x19D1, 0x1003}, 2, -1, "YUGE YM310 X09"},
    {.match_id = {USB_DEVICE_ID_MATCH_VID_PID, 0x19D1, 0x0001}, 2, -1, "Luat Air780E"},
    {.match_id = {0}}, /* end of list */
};

/* Avoid polling a shared PPP data port. Recheck the profile on every plug
 * because a replacement modem can expose different interfaces. */
static atomic_bool s_has_at_port;
#if CONFIG_ROUTER_UNIVERSAL
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include "modem27_at.h"
#endif

static void modem_port_event(usbh_cdc_device_event_t event, usbh_cdc_device_event_data_t *data,
                             void *arg)
{
    if (event == CDC_HOST_DEVICE_EVENT_DISCONNECTED) {
#if CONFIG_ROUTER_UNIVERSAL
        modem27_detach(data->dev_gone.dev_addr);
#else
        s_has_at_port = false;
#endif
    } else if (event == CDC_HOST_DEVICE_EVENT_CONNECTED) {
        for (const usb_modem_id_t *id = s_modem_id_list; id->match_id.match_flags; ++id) {
            if (usbh_match_device(data->new_dev.device_desc, &id->match_id) &&
                usbh_match_interface_in_configuration(data->new_dev.active_config_desc, &id->match_id, NULL)) {
#if CONFIG_ROUTER_UNIVERSAL
                modem27_attach(data, id);
#else
                s_has_at_port = id->at_itf_num >= 0;
#endif
                break;
            }
        }
    }
}

static esp_err_t create_ppp_modem(void)
{
    usbh_modem_config_t modem_cfg = {
        .modem_id_list = s_modem_id_list,
        .at_tx_buffer_size = 256,
        .at_rx_buffer_size = 256,
    };
    /* Empty APN = leave the modem's own PDP context alone (works for most
     * SIMs, the operator pushes the APN). Set one if the modem stays offline. */
    if (s_apn[0]) {
        modem_cfg.pdp.enable = true;
        modem_cfg.pdp.cid = 1;
        modem_cfg.pdp.type = "IP";
        modem_cfg.pdp.apn = s_apn;
    }
#if CONFIG_ROUTER_UNIVERSAL
    // An explicit network APN takes precedence over automatic selection.
    if (s_apn[0]) s_auto_apn = false;
    // Keep modem_at's dial-up parser isolated from unsolicited replies.
    static usb_modem_id_t dial_ids[sizeof(s_modem_id_list) / sizeof(*s_modem_id_list)];
    memcpy(dial_ids, s_modem_id_list, sizeof(dial_ids));
    for (usb_modem_id_t *id = dial_ids; id->match_id.match_flags; ++id) id->at_itf_num = -1;
    modem_cfg.modem_id_list = dial_ids;
    static StaticSemaphore_t serial_storage;
    s_serial = xSemaphoreCreateMutexStatic(&serial_storage);
#endif
    if (usbh_cdc_register_dev_event_cb(ESP_USB_DEVICE_MATCH_ID_ANY, modem_port_event, NULL) != ESP_OK) {
        ESP_LOGW(TAG, "modem telemetry unavailable");
    }
    ESP_RETURN_ON_ERROR(usbh_modem_install(&modem_cfg), TAG, "usbh_modem_install failed");
#if CONFIG_ROUTER_UNIVERSAL
    if (s_home_only || s_auto_apn)
        ESP_RETURN_ON_ERROR(usbh_modem_ppp_auto_connect(false), TAG, "PPP manual start unavailable");
#endif
    s_netif = usbh_modem_get_netif();
    ESP_RETURN_ON_FALSE(s_netif != NULL, ESP_FAIL, TAG, "modem netif is NULL");
    return ESP_OK;
}

static esp_err_t create_net_modem(void)
{
    /* Match any device; the driver itself only binds to interfaces of its
     * own class (RNDIS or CDC-ECM). */
    iot_eth_driver_t *drv = NULL;
    esp_err_t err;
    if (s_mode == MODE_RNDIS) {
        iot_usbh_rndis_config_t cfg = { .match_id_list = ESP_USB_DEVICE_MATCH_ID_ANY };
        err = iot_eth_new_usb_rndis(&cfg, &drv);
    } else {
        iot_usbh_ecm_config_t cfg = { .match_id_list = ESP_USB_DEVICE_MATCH_ID_ANY };
        err = iot_eth_new_usb_ecm(&cfg, &drv);
    }
    if (err != ESP_OK || drv == NULL) {
        ESP_LOGE(TAG, "failed to create USB %s driver: %s", usb_modem_uplink_name(), esp_err_to_name(err));
        return err != ESP_OK ? err : ESP_FAIL;
    }

    iot_eth_config_t eth_cfg = { .driver = drv, .stack_input = NULL };
    ESP_RETURN_ON_ERROR(iot_eth_install(&eth_cfg, &s_eth_handle), TAG, "iot_eth_install failed");

    /* Plain Ethernet-style netif with DHCP client: the modem acts as a
     * small router (typically 192.168.8.1 on Huawei HiLink). IP events are
     * the regular IP_EVENT_ETH_GOT_IP ones. */
    esp_netif_inherent_config_t base = ESP_NETIF_INHERENT_DEFAULT_ETH();
    base.if_key = "USB_MODEM";
    base.if_desc = "usb_modem";
    esp_netif_config_t netif_cfg = {
        .base = &base,
        .driver = NULL,
        .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH,
    };
    s_netif = esp_netif_new(&netif_cfg);
    ESP_RETURN_ON_FALSE(s_netif != NULL, ESP_FAIL, TAG, "esp_netif_new failed");

    iot_eth_netif_glue_handle_t glue = iot_eth_new_netif_glue(s_eth_handle);
    ESP_RETURN_ON_FALSE(glue != NULL, ESP_FAIL, TAG, "netif glue failed");
    ESP_RETURN_ON_ERROR(esp_netif_attach(s_netif, glue), TAG, "netif attach failed");
    return ESP_OK;
}

esp_err_t usb_modem_uplink_init(esp_netif_t **out_netif)
{
    ESP_RETURN_ON_FALSE(out_netif != NULL, ESP_ERR_INVALID_ARG, TAG, "out_netif is NULL");
    ESP_RETURN_ON_FALSE(!s_initialized, ESP_ERR_INVALID_STATE, TAG, "already initialized");
    ESP_RETURN_ON_FALSE(s_mode != MODE_UNSET && (s_mode != MODE_PPP || s_apn),
                        ESP_ERR_INVALID_ARG, TAG, "invalid modem settings");
#if CONFIG_ROUTER_UNIVERSAL
    // HiLink/RNDIS/ECM expose no trusted registration state.
    if (s_home_only && s_mode != MODE_PPP) return ESP_ERR_NOT_SUPPORTED;
#endif
    ESP_LOGI(TAG, "USB modem uplink: %s", usb_modem_uplink_name());
    if (s_mode != MODE_PPP) {
        ESP_RETURN_ON_ERROR(install_usb_host(), TAG, "USB host / CDC driver install failed");
        ESP_RETURN_ON_ERROR(create_net_modem(), TAG, "network-card modem init failed");
    }
    s_initialized = true;
    *out_netif = s_netif;
    return ESP_OK;
}

esp_err_t usb_modem_uplink_start(void)
{
    ESP_RETURN_ON_FALSE(s_initialized && !s_control, ESP_ERR_INVALID_STATE, TAG, "cannot start modem");
    /* PPP dials immediately upon installation. Start its host stack here too
     * so enumeration cannot finish while the router is setting up the AP. */
    if (s_mode == MODE_PPP) {
        ESP_RETURN_ON_ERROR(install_usb_host(), TAG, "USB host / CDC driver install failed");
        ESP_RETURN_ON_ERROR(create_ppp_modem(), TAG, "PPP modem init failed");
    } else {
        ESP_RETURN_ON_ERROR(iot_eth_start(s_eth_handle), TAG, "USB network card start failed");
    }
    static StaticSemaphore_t control_storage;
    s_control = xSemaphoreCreateMutexStatic(&control_storage);
    return ESP_OK;
}

esp_netif_t *usb_modem_uplink_netif(void)
{
    return s_netif;
}

const char *usb_modem_uplink_name(void)
{
    switch (s_mode) {
    case MODE_PPP: return "USB modem (PPP)";
    case MODE_RNDIS: return "USB modem (RNDIS)";
    case MODE_ECM: return "USB modem (ECM)";
    default: return "USB modem";
    }
}

void usb_modem_info(char *operator_name, size_t op_len, int *rssi_dbm, char *network, size_t net_len)
{
    if (operator_name && op_len) operator_name[0] = '\0';
    if (network && net_len) network[0] = '\0';
    if (rssi_dbm) *rssi_dbm = -999;
    if (s_mode != MODE_PPP || !s_control || xSemaphoreTake(s_control, 0) != pdTRUE) return;

#if CONFIG_ROUTER_UNIVERSAL
    modem27_read(operator_name, op_len, rssi_dbm, network, net_len);
    modem28_dial();
#else
    at_handle_t at = s_has_at_port && esp_netif_is_netif_up(s_netif) ? usbh_modem_get_atparser() : NULL;
    if (at) {
        esp_modem_at_csq_t csq = { .rssi = 99 };
        esp_err_t err = at_cmd_get_signal_quality(at, &csq);
        if (err == ESP_OK && rssi_dbm) *rssi_dbm = modem_csq_dbm(csq.rssi);
        char reply[128] = "";
        if (err != ESP_ERR_NOT_SUPPORTED && at_cmd_get_operator_name(at, reply, sizeof(reply)) == ESP_OK) {
            modem_parse_cops(reply, operator_name, op_len, network, net_len);
        }
    }
#endif
    xSemaphoreGive(s_control);
}

static esp_err_t restart_port(bool cycle_supply)
{
    (void)cycle_supply;
    /* Trigger the drivers' normal detach/attach handling. This also recovers
     * a failed initial PPP dial, while keeping the router's netif alive. */
    esp_err_t err = usb_host_lib_set_root_port_power(false);
    if (err == ESP_OK) {
#if CONFIG_ROUTER_UNIVERSAL
        modem_power_fn power = cycle_supply ? atomic_load(&s_power) : NULL;
        esp_err_t off_err = power ? power(false) : ESP_OK;
#endif
        vTaskDelay(pdMS_TO_TICKS(2000));
#if CONFIG_ROUTER_UNIVERSAL
        esp_err_t power_err = power ? power(true) : ESP_OK;
        if (power_err == ESP_OK) power_err = off_err;
#endif
        /* A slow disconnect can leave the controller in recovery briefly. */
        for (int i = 0; i < 5; ++i) {
            if (i) vTaskDelay(pdMS_TO_TICKS(200));
            err = usb_host_lib_set_root_port_power(true);
            if (err != ESP_ERR_INVALID_STATE) break;
        }
#if CONFIG_ROUTER_UNIVERSAL
        if (err == ESP_OK && power_err != ESP_OK) err = power_err;
#endif
    }
    return err;
}

#if CONFIG_ROUTER_UNIVERSAL
bool usb_modem_has_at(void) { return s_has_at_port; }

esp_err_t usb_modem_recover(unsigned session,unsigned sample)
{
    if (!s_control || !atomic_load(&s_power) || xSemaphoreTake(s_control,0)!=pdTRUE)
        return ESP_ERR_INVALID_STATE;
    modem27_radio_t info;
    esp_err_t result=ESP_ERR_INVALID_STATE;
    if (usb_modem_radio(&info) && info.session==session && info.sample==sample &&
        info.silent && !esp_netif_is_netif_up(s_netif)) result=restart_port(true);
    xSemaphoreGive(s_control);
    return result;
}
#endif

esp_err_t usb_modem_restart(bool cycle_supply)
{
    if (!s_control) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_control, pdMS_TO_TICKS(5000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    esp_err_t err=restart_port(cycle_supply);
    xSemaphoreGive(s_control);
    return err;
}

#endif /* CONFIG_USB_MODEM_UPLINK */
