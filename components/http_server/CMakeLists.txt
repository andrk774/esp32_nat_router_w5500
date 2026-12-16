set(web_sources "http_server.c" "captive_dns.c")
if(CONFIG_ROUTER_UNIVERSAL)
    list(APPEND web_sources "wifi_qr.c" "qr/qrcodegen.c")
    set(page "${CMAKE_CURRENT_SOURCE_DIR}/pages/router.html")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${page}")
    file(READ "${page}" html HEX)
    string(REGEX REPLACE "(..)" "0x\\1," html "${html}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/router_html.h"
        "static const unsigned char router_html[] = {${html}};\n")
endif()
idf_component_register(
    SRCS ${web_sources}
    PRIV_INCLUDE_DIRS "${CMAKE_CURRENT_BINARY_DIR}"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_http_server esp_wifi esp_netif esp_event nvs_flash driver
                  esp_timer json cmd_router acl pcap_capture
                  remote_console dhcpserver wpa_supplicant
                  app_update esp_app_format mbedtls
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-function -Os)
