idf_component_register(SRCS "pro.c" "../../common/router.c" "../../common/rules.c"
    INCLUDE_DIRS "../../common"
    PRIV_REQUIRES esp_wifi esp_netif esp_eth nvs_flash lwip)
