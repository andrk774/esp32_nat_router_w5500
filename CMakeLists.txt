# The following lines of boilerplate have to be in your project's CMakeLists
# in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "3.2.0-rc1")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Optional larger NAT table (-DROUTER_NAPT_MAX=n) for boards with PSRAM
if(DEFINED ROUTER_NAPT_MAX)
    idf_build_set_property(COMPILE_DEFINITIONS "IP_NAPT_MAX=${ROUTER_NAPT_MAX}" APPEND)
endif()
# Use a dedicated component set for both universal profiles. Other boards
# share a mutable dependencies.lock which is rewritten when targets change.
if("sdkconfig.defaults.universal" IN_LIST SDKCONFIG_DEFAULTS)
    set(router_lock "${CMAKE_CURRENT_SOURCE_DIR}/routerbox-s3.lock")
    set(resolved_lock "${CMAKE_BINARY_DIR}/routerbox-s3.lock")
    configure_file("${router_lock}" "${resolved_lock}" COPYONLY)
    idf_build_set_property(DEPENDENCIES_LOCK "${resolved_lock}")
endif()
project(esp32_nat_router)
if(DEFINED router_lock)
    file(SHA256 "${router_lock}" expected)
    file(SHA256 "${resolved_lock}" resolved)
    if(NOT expected STREQUAL resolved)
        message(FATAL_ERROR "Component resolution changed. Review routerbox-s3.lock before building.")
    endif()
endif()

if(NOT CONFIG_APP_REPRODUCIBLE_BUILD)
    # Force esp_app_desc.c to recompile on every build so that
    # __DATE__/__TIME__ in the app descriptor stay current.
    set(APP_DESC_OBJ "${CMAKE_BINARY_DIR}/esp-idf/esp_app_format/CMakeFiles/__idf_esp_app_format.dir/esp_app_desc.c.obj")
    add_custom_target(force_app_desc_rebuild ALL
        COMMAND ${CMAKE_COMMAND} -E remove -f "${APP_DESC_OBJ}"
        COMMENT "Ensuring app descriptor timestamp is current"
    )
    add_dependencies(${PROJECT_NAME}.elf force_app_desc_rebuild)
endif()
