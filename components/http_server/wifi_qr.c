#include "wifi_qr.h"
#include <stdio.h>
#include <string.h>
#include "qr/qrcodegen.h"  // Project Nayuki QR-Code-generator v1.8.0 (MIT)

// Version 11-M holds 251 bytes, enough even if every SSID and key byte is escaped.
enum { MAX_VERSION = 11, QUIET_ZONE = 4, SSID_MAX = 32, PASSWORD_MAX = 63 };

// The destination has room for twice the input length plus the terminator.
static void escape_field(char *dst, const char *src)
{
    for (; *src; ++src) {
        if (strchr("\\;,:\"", *src)) *dst++ = '\\';
        *dst++ = *src;
    }
    *dst = '\0';
}

static esp_err_t send_svg(httpd_req_t *req, char *buf, size_t capacity, int len);

esp_err_t router_qr_send(httpd_req_t *req, const char *endpoint)
{
    char buf[qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_VERSION)];
    if (!req || !endpoint || !*endpoint || strlen(endpoint) >= sizeof(buf))
        return ESP_ERR_INVALID_ARG;
    return send_svg(req,buf,sizeof(buf),snprintf(buf,sizeof(buf),"%s",endpoint));
}

esp_err_t wifi_qr_send(httpd_req_t *req, const char *ssid, const char *password, bool hidden)
{
    if (!req || !ssid || !ssid[0] || strlen(ssid) > SSID_MAX ||
        !password || strlen(password) > PASSWORD_MAX) return ESP_ERR_INVALID_ARG;

    char buf[qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_VERSION)], name[2 * SSID_MAX + 1], key[2 * PASSWORD_MAX + 1];
    const char *visibility = hidden ? "H:true;" : "";
    escape_field(name, ssid);
    int len;
    // Match AP initialization for legacy settings with a short password.
    if (strlen(password) < 8) {
        len = snprintf(buf, sizeof(buf), "WIFI:T:nopass;S:%s;%s;", name, visibility);
    } else {
        escape_field(key, password);
        len = snprintf(buf, sizeof(buf), "WIFI:T:WPA;S:%s;P:%s;%s;", name, key, visibility);
    }
    return send_svg(req,buf,sizeof(buf),len);
}

static esp_err_t send_svg(httpd_req_t *req, char *buf, size_t capacity, int len)
{
    uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_VERSION)];
    if (len < 0 || (size_t)len >= capacity ||
        !qrcodegen_encodeBinary((uint8_t *)buf, len, qr, qrcodegen_Ecc_MEDIUM,
                                1, MAX_VERSION, qrcodegen_Mask_AUTO, true)) return ESP_FAIL;

    // Reuse the encoder's scratch buffer. Only numeric coordinates enter the SVG.
    const int size = qrcodegen_getSize(qr);
    const int side = size + 2 * QUIET_ZONE;
    len = snprintf(buf, capacity,
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
        "viewBox=\"0 0 %d %d\" shape-rendering=\"crispEdges\">"
        "<rect width=\"100%%\" height=\"100%%\" fill=\"white\"/><path d=\"",
        6 * side, 6 * side, side, side);
    if (len < 0 || (size_t)len >= capacity) return ESP_FAIL;
    esp_err_t err = httpd_resp_set_type(req, "image/svg+xml");
    if (err != ESP_OK) return err;
    err = httpd_resp_send_chunk(req, buf, len);
    if (err != ESP_OK) return err;

    // One closed rectangle per horizontal run. A row has at most 31 runs of
    // up to 15 characters each at version 11, fitting in the 467-byte buffer.
    for (int y = 0; y < size; ++y) {
        size_t used = 0;
        for (int x = 0; x < size;) {
            if (!qrcodegen_getModule(qr, x++, y)) continue;
            int start = x - 1;
            while (x < size && qrcodegen_getModule(qr, x, y)) ++x;
            len = snprintf(buf + used, capacity - used, "M%d %dh%dv1H%dz",
                           start + QUIET_ZONE, y + QUIET_ZONE, x - start, start + QUIET_ZONE);
            if (len < 0 || (size_t)len >= capacity - used) return ESP_FAIL;
            used += len;
        }
        if (used) {
            err = httpd_resp_send_chunk(req, buf, used);
            if (err != ESP_OK) return err;
        }
    }
    static const char end[] = "\"/></svg>";
    err = httpd_resp_send_chunk(req, end, sizeof(end) - 1);
    if (err != ESP_OK) return err;
    return httpd_resp_send_chunk(req, NULL, 0);
}
