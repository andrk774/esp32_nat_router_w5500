#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

esp_err_t router_qr_send(httpd_req_t *req, const char *endpoint);

// Stream a Wi-Fi QR SVG. The caller checks access and sets cache policy.
esp_err_t wifi_qr_send(httpd_req_t *req, const char *ssid, const char *password, bool hidden);
