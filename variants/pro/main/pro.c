#include "esp_eth.h"
#include "esp_event.h"
#include "router.h"

#if !CONFIG_IDF_TARGET_ESP32P4 || !CONFIG_ESP_HOSTED_ENABLED || !CONFIG_ESP_HOSTED_CP_TARGET_ESP32C6 || !CONFIG_ESP_HOSTED_SDIO_HOST_INTERFACE
#error RouterBox Pro requires ESP32-P4 and ESP-Hosted over SDIO to an ESP32-C6
#endif

static void on_cable_down(void *ctx, esp_event_base_t base, int32_t id, void *data)
{
    router_link_down();
}

void app_main(void)
{
    if (!router_prepare(false)) {
        return;
    }
    // ESP32-P4-Function-EV-Board with IP101 and external 50 MHz RMII clock.
    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = ESP_ETH_PHY_ADDR_AUTO;
    phy_cfg.reset_gpio_num = 51;
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac_cfg, &mac_cfg);
    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_cfg);
    ESP_ERROR_CHECK(mac && phy ? ESP_OK : ESP_ERR_NO_MEM);
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t driver = NULL;
    ESP_ERROR_CHECK(esp_eth_driver_install(&config, &driver));

    esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *wan = esp_netif_new(&netif_cfg);
    esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(driver);
    ESP_ERROR_CHECK(wan && glue ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_netif_attach(wan, glue));
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ETHERNET_EVENT_DISCONNECTED, on_cable_down, NULL));
    router_start(wan, IP_EVENT_ETH_GOT_IP, IP_EVENT_ETH_LOST_IP);
    ESP_ERROR_CHECK(esp_eth_start(driver));
}
