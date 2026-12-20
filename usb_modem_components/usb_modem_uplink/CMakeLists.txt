# Only modem and universal builds include this extra component directory.
idf_component_register(SRCS "usb_modem_uplink.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_netif espressif__iot_eth
                       PRIV_REQUIRES usb mbedtls espressif__iot_usbh_modem espressif__modem_at espressif__iot_usbh_rndis
                                     espressif__iot_usbh_ecm)
