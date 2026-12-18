idf_component_get_property(lwip_lib lwip COMPONENT_LIB)
# The input hook belongs only to the lwIP IPv4 translation unit.
set_property(SOURCE "$ENV{IDF_PATH}/components/lwip/lwip/src/core/ipv4/ip4.c"
    TARGET_DIRECTORY ${lwip_lib} APPEND PROPERTY COMPILE_DEFINITIONS
    ESP_IDF_LWIP_HOOK_FILENAME="${CMAKE_CURRENT_LIST_DIR}/router_hooks.h")
