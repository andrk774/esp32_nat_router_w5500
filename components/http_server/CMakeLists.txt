set(web_sources "http_server.c" "captive_dns.c")
if(CONFIG_ROUTER_UNIVERSAL)
    list(APPEND web_sources "wifi_qr.c" "qr/qrcodegen.c" "rb_pwa.c")
    set(web_manifest "${CMAKE_CURRENT_BINARY_DIR}/router-assets.sha256")
    file(WRITE "${web_manifest}" "")
    function(track_web_asset asset)
        get_filename_component(source "${asset}" ABSOLUTE)
        file(RELATIVE_PATH relative "${PROJECT_DIR}" "${source}")
        file(SHA256 "${source}" hash)
        file(APPEND "${web_manifest}" "${hash}  ${relative}\n")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    endfunction()
    track_web_asset("${CMAKE_CURRENT_LIST_FILE}")
    function(router_asset header name path)
        set(asset "${CMAKE_CURRENT_SOURCE_DIR}/${path}")
        track_web_asset("${asset}")
        file(READ "${asset}" bytes HEX)
        string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
        file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/${header}"
            "static const unsigned char ${name}[] = {${bytes}};\n")
    endfunction()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/router_html.h" "")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/rb_assets.h" "")
    router_asset(router_html.h router_html pages/router.html)
    set(tool_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../web/features")
    set(tool_file "${CMAKE_CURRENT_BINARY_DIR}/router-tools.js")
    file(WRITE "${tool_file}" "")
    foreach(module system modem network routes telegram hardware update access rules maintenance health radio family sensors)
        set(asset "${tool_dir}/${module}.js")
        track_web_asset("${asset}")
        file(READ "${asset}" script)
        file(APPEND "${tool_file}" "${script}\n")
    endforeach()
    file(READ "${tool_file}" bytes HEX)
    string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
    file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/router_html.h"
        "static const unsigned char router_tools[] = {${bytes}};\n")
    router_asset(rb_assets.h manifest pwa/router.webmanifest)
    router_asset(rb_assets.h service_worker pwa/router-sw.js)
    router_asset(rb_assets.h icon192 pwa/icon-192.png)
    router_asset(rb_assets.h icon512 pwa/icon-512.png)
endif()
idf_component_register(
    SRCS ${web_sources}
    PRIV_INCLUDE_DIRS "${CMAKE_CURRENT_BINARY_DIR}"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_https_server esp_http_server esp_wifi esp_netif esp_event nvs_flash driver
                  esp_timer json cmd_router acl pcap_capture
                  remote_console dhcpserver wpa_supplicant
                  app_update esp_app_format mbedtls
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-function -Os)
