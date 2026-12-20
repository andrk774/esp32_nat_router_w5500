// Capture the actual HTTP response body for qr_test.py to render and decode.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "wifi_qr.h"

esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type)
{
    req->type = type;
    return ESP_OK;
}

esp_err_t httpd_resp_send_chunk(httpd_req_t *req, const char *buf, ssize_t len)
{
    assert(!req->finished);
    assert(req->type && strcmp(req->type, "image/svg+xml") == 0);
    if (req->disconnected) {
        req->finished = true;
        return ESP_FAIL;
    }
    if (!len) req->finished = true;
    else if (fwrite(buf, 1, len, stdout) != (size_t)len) return ESP_FAIL;
    return ESP_OK;
}

int main(int argc, char **argv)
{
    httpd_req_t req = {0};
    if (argc == 1) {
        assert(wifi_qr_send(&req, "", "", false) == ESP_ERR_INVALID_ARG);
        assert(wifi_qr_send(&req, "123456789012345678901234567890123", "", false) == ESP_ERR_INVALID_ARG);
        req.disconnected = true;
        assert(wifi_qr_send(&req, "Guest", "", false) == ESP_FAIL && req.finished);
        return 0;
    }
    assert(argc == 4);
    if (!strcmp(argv[1],"@router")) return router_qr_send(&req,argv[2]);
    esp_err_t err = wifi_qr_send(&req, argv[1], argv[2], argv[3][0] == '1');
    return err == ESP_OK && req.finished ? 0 : 1;
}
