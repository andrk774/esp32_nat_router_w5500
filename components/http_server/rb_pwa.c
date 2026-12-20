#include "rb_pwa.h"
#include "rb_assets.h"
#include "asset_digest.h"

bool rb_pwa_valid(void)
{
    return RB_ASSET_VALID(manifest) && RB_ASSET_VALID(service_worker) &&
           RB_ASSET_VALID(icon192) && RB_ASSET_VALID(icon512);
}

typedef struct {
    const char *uri, *type;
    const unsigned char *data;
    size_t size;
} asset_t;

#define ASSET(uri, type, name) {uri, type, name, sizeof(name)}
static const asset_t assets[] = {
    ASSET("/router.webmanifest","application/manifest+json",manifest),
    ASSET("/router-sw.js","text/javascript; charset=utf-8",service_worker),
    ASSET("/icon-192.png","image/png",icon192),
    ASSET("/icon-512.png","image/png",icon512),
};

static esp_err_t serve(httpd_req_t *req)
{
    const asset_t *asset = req->user_ctx;
    httpd_resp_set_type(req,asset->type);
    httpd_resp_set_hdr(req,"Cache-Control","no-cache");
    return httpd_resp_send(req,(const char *)asset->data,asset->size);
}

esp_err_t rb_pwa_register(httpd_handle_t server)
{
    for (size_t i=0; i<sizeof(assets)/sizeof(assets[0]); ++i) {
        const httpd_uri_t route = {.uri=assets[i].uri, .method=HTTP_GET,
            .handler=serve, .user_ctx=(void *)&assets[i]};
        esp_err_t err = httpd_register_uri_handler(server,&route);
        if (err!=ESP_OK) return err;
    }
    return ESP_OK;
}
