/* USB 4G/LTE modem uplink (ESP32-S2/S3/P4 USB OTG host)
 *
 * Select a family in menuconfig or at boot on a universal router.
 *
 *   UPLINK_USB_MODEM_PPP - modems that expose AT-command / PPP serial
 *                          interfaces (Quectel EC20/EC25, SIMCom A76xx,
 *                          Air780E, Fibocom, ...). Driver: iot_usbh_modem.
 *   UPLINK_USB_MODEM_NET - modems that enumerate as a USB network card
 *                          (RNDIS or CDC-ECM, e.g. Huawei E3372h HiLink).
 *                          Driver: iot_usbh_rndis / iot_usbh_ecm.
 *
 * Both end up as a plain esp_netif, which the rest of the router treats
 * exactly like the Ethernet uplink (ethNetif).
 */
#pragma once

#include <stddef.h>
#include "esp_err.h"
#include "esp_netif.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Select "ppp", "rndis" or "ecm" before initialization. Standalone builds
 * retain their configured driver. A non-NULL APN is copied (maximum 63
 * bytes). An empty APN leaves the modem's own PDP context unchanged.
 */
void usb_modem_configure(const char *mode, const char *apn);

/**
 * Prepare the modem. RNDIS/ECM create their netif here. PPP defers USB host
 * installation and auto-dial until usb_modem_uplink_start().
 *
 * @param[out] out_netif uplink network interface (NULL for PPP: the PPP
 *             driver creates its netif when it is started)
 */
esp_err_t usb_modem_uplink_init(esp_netif_t **out_netif);

/**
 * Start the modem link (PPP dial-up / network card DHCP). Call after WiFi AP
 * has been configured, like esp_eth_start() on the Ethernet path.
 */
esp_err_t usb_modem_uplink_start(void);

/** Uplink netif. For PPP it only exists after usb_modem_uplink_start(). */
esp_netif_t *usb_modem_uplink_netif(void);

/** Human readable uplink name for status pages. */
const char *usb_modem_uplink_name(void);

/** Query a live PPP modem with a separate AT interface. May block for AT
 * command timeouts. Unavailable fields are empty strings and RSSI -999. */
void usb_modem_info(char *operator_name, size_t op_len, int *rssi_dbm, char *network, size_t net_len);

/** Cycle the USB host root port, disconnecting all devices on that bus.
 * Call from a worker task. ESP_OK means re-enumeration has been requested.
 * An external supply can keep the modem powered during this operation. */
esp_err_t usb_modem_restart(bool cycle_supply);

#ifdef __cplusplus
}
#endif

#if CONFIG_ROUTER_UNIVERSAL
#include "modem27.h"
#ifdef __cplusplus
extern "C" {
#endif
void usb_modem_power_hook(esp_err_t (*power)(bool on));
bool usb_modem_radio(modem27_radio_t *radio);
bool usb_modem_home(void);
bool usb_modem_has_at(void);
// Only the failed poll's original session may trigger automatic power cycling.
esp_err_t usb_modem_recover(unsigned session,unsigned sample);
// Called before USB initialization. Profiles are immutable until reboot.
// A NULL salt disables card detection and its extra AT queries.
void usb_modem_watch(const uint32_t *salt);
void usb_modem_profiles(const modem30_profile_t *profiles, unsigned fallback);
bool usb_modem_retry_apn(bool verified);
void usb_modem_policy(bool home_only, bool automatic_apn);
const char *usb_modem_auto_apn(void);
esp_err_t usb_modem_send(unsigned session, const char *phone, const char *text);
esp_err_t usb_modem_sms(unsigned session, unsigned index, unsigned last, modem27_message_t *message);
esp_err_t usb_modem_balance(unsigned session, unsigned preset, modem27_message_t *message);
esp_err_t usb_modem_band(unsigned session, int band);
esp_err_t usb_modem_switch(unsigned session, unsigned from, unsigned to);
#ifdef __cplusplus
}
#endif
#endif
