idf_component_register(SRCS "mini.c" "../../common/router.c" "../../common/rules.c"
    INCLUDE_DIRS "../../common"
    PRIV_REQUIRES esp_wifi esp_netif esp_timer nvs_flash lwip)
