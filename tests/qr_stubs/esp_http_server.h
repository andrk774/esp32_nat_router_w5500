#pragma once
#include <stdbool.h>
#include <sys/types.h>
#include "esp_err.h"

typedef struct {
    const char *type;
    bool disconnected;
    bool finished;
} httpd_req_t;

esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type);
esp_err_t httpd_resp_send_chunk(httpd_req_t *req, const char *buf, ssize_t len);
