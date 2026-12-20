#pragma once
#include "esp_http_server.h"
#include <stdbool.h>
bool rb_pwa_valid(void);
esp_err_t rb_pwa_register(httpd_handle_t server);
