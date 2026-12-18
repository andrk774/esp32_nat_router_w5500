// Universal RouterBox OTA. Browser uploads and background GitHub updates share
// a single writer. Authenticate the staged bytes before touching either slot.
#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdatomic.h>
#include <stdlib.h>
#include <strings.h>
#include <time.h>
#include "esp_app_format.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "ota_trial.h"
#include "rb27.h"
#include "rb27_update.h"
#include "recovery.h"

#define TRUST_NS "rb27_trust"
#define META_MAX (96 * 1024)
#define CHUNK 4096
#define DOWNLOAD_US (300LL * 1000000)

enum trust { BLOCKED, UNSET, PINNED };
enum stage {
    IDLE, METADATA, DOWNLOAD, VERIFY, BACKUP, INSTALL, REBOOT,
    RELEASE_ERROR, TRANSFER_ERROR, MEMORY_ERROR, HASH_ERROR,
    SIGNATURE_ERROR, IMAGE_ERROR, BACKUP_ERROR, INSTALL_ERROR
};
static _Atomic enum stage stage;
static atomic_int progress;
static atomic_bool busy;
static _Atomic enum trust policy;
static uint8_t public_key[RB_KEY_SIZE];

bool rb27_update_busy(void)
{
    return busy;
}

static bool valid_key(const uint8_t *der)
{
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    bool ok = rb_p256(der) && !mbedtls_pk_parse_public_key(&pk, der, RB_KEY_SIZE) &&
              mbedtls_pk_can_do(&pk, MBEDTLS_PK_ECDSA);
    mbedtls_pk_free(&pk);
    return ok;
}

// Keep trust separate from the settings namespace. Neither a plain import,
// a full settings restore nor a settings trial can remove or replace the pin.
static enum trust read_key(uint8_t *key)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(TRUST_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return UNSET;
    if (err != ESP_OK) return BLOCKED;
    size_t n = RB_KEY_SIZE;
    err = nvs_get_blob(h, "p256", key, &n);
    nvs_close(h);
    if (err != ESP_OK) return BLOCKED;
    if (n == 1 && !key[0]) return UNSET; // physical reset
    return n == RB_KEY_SIZE && valid_key(key) ? PINNED : BLOCKED;
}

static esp_err_t store_key(const uint8_t *key, size_t size)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(TRUST_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "p256", key, size);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

void rb27_update_forget_key(void)
{
    const uint8_t reset = 0;
    store_key(&reset, sizeof(reset));
}

void rb27_update_init(void)
{
    policy = read_key(public_key);
}

static bool key_matches(void)
{
    uint8_t der[RB_KEY_SIZE];
    return policy != BLOCKED && read_key(der) == policy &&
           (policy != PINNED || !memcmp(public_key, der, RB_KEY_SIZE));
}

static bool verify_signature(const uint8_t *bytes, size_t *length)
{
    size_t image, sig;
    uint8_t digest[32];
    if (!rb_signed_size(bytes, *length, &image, &sig) ||
        mbedtls_sha256(bytes, image, digest, 0)) return false;
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    bool ok = !mbedtls_pk_parse_public_key(&pk, public_key, sizeof(public_key)) &&
              !mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, digest, sizeof(digest), bytes + image, sig);
    mbedtls_pk_free(&pk);
    if (ok) *length = image;
    return ok;
}

static bool image_matches(const uint8_t *bytes, size_t length, const char *tag)
{
    const size_t offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    esp_image_header_t hdr;
    esp_app_desc_t app;
    if (length < offset + sizeof(app)) return false;
    memcpy(&hdr, bytes, sizeof(hdr));
    memcpy(&app, bytes + offset, sizeof(app));
    const esp_app_desc_t *local = esp_app_get_description();
    if (hdr.magic != ESP_IMAGE_HEADER_MAGIC || hdr.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID ||
        app.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(app.project_name, local->project_name, sizeof(app.project_name)) ||
        !memchr(app.version, 0, sizeof(app.version))) return false;
    if (!rb28_image_allowed(bytes,length)) return false;
    if (tag && strcmp(tag + 1, app.version)) return false;
    if (!tag && policy == UNSET) return true; // legacy, deliberate local recovery
    rb_version_t remote, current;
    return rb_parse_version(app.version, &remote) && rb_parse_version(local->version, &current) &&
           rb_after(remote, current);
}

static enum stage install(const uint8_t *bytes, size_t size, const rb_asset_t *asset)
{
    stage = VERIFY;
    if (asset) {
        uint8_t digest[32];
        if (mbedtls_sha256(bytes, size, digest, 0) || memcmp(asset->digest, digest, sizeof(digest)))
            return HASH_ERROR;
    }
    // A recognizable signed envelope must never look verified when there
    // is no trust anchor. Only plain legacy images are valid in open mode.
    size_t image, sig;
    if (!key_matches() || (policy == PINNED && !verify_signature(bytes, &size)) ||
        (policy == UNSET && rb_signed_size(bytes, size, &image, &sig))) return SIGNATURE_ERROR;
    if (!image_matches(bytes, size, asset ? asset->tag : NULL)) return IMAGE_ERROR;
    const esp_partition_t *dest = esp_ota_get_next_update_partition(NULL);
    if (!dest || size > dest->size || !ota_trial_update_allowed()) return INSTALL_ERROR;
    stage = BACKUP;
    if (recovery_backup_before_ota() != ESP_OK) return BACKUP_ERROR;
    progress = 0;
    stage = INSTALL;
    esp_ota_handle_t writer;
    if (recovery_pending() || !ota_trial_update_allowed() ||
        esp_ota_begin(dest, OTA_WITH_SEQUENTIAL_WRITES, &writer) != ESP_OK) return INSTALL_ERROR;
    for (size_t pos = 0; pos < size; pos += CHUNK) {
        size_t n = size - pos > CHUNK ? CHUNK : size - pos;
        if (esp_ota_write(writer, bytes + pos, n) != ESP_OK) {
            esp_ota_abort(writer);
            return INSTALL_ERROR;
        }
        progress = (pos + n) * 100 / size;
    }
    if (esp_ota_end(writer) != ESP_OK || recovery_pending() || !ota_trial_update_allowed() ||
        esp_ota_set_boot_partition(dest) != ESP_OK) return INSTALL_ERROR;
    return REBOOT;
}

// HTTP actions run serially. Keep the lock until reboot after success, so
// settings edits cannot race the pre-update backup or a selected image.
static bool start(void)
{
    if (busy || recovery_pending() || !ota_trial_update_allowed() || !key_matches()) return false;
    progress = 0;
    busy = true;
    return true;
}

static void finish(enum stage result)
{
    stage = result;
    if (result == REBOOT) rb27_reboot_after_update();
    else busy = false;
}

esp_err_t rb27_update_upload(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    size_t size = req->content_len;
    if (!size || size > RB_IMAGE_MAX + (policy == PINNED ? RB_TRAILER_MAX : 0) || !start())
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"OTA unavailable or invalid file size\"}");
    uint8_t *bytes = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    enum stage result = MEMORY_ERROR;
    if (bytes) {
        stage = DOWNLOAD;
        size_t pos = 0;
        int64_t deadline = esp_timer_get_time() + DOWNLOAD_US;
        while (pos < size && esp_timer_get_time() < deadline) {
            int n = httpd_req_recv(req, (char *)bytes + pos, size - pos > CHUNK ? CHUNK : size - pos);
            if (n <= 0) break;
            pos += n;
        }
        result = pos == size ? install(bytes, size, NULL) : TRANSFER_ERROR;
        free(bytes);
    }
    finish(result);
    if (result == REBOOT)
        return httpd_resp_sendstr(req, "{\"ok\":true,\"msg\":\"Firmware updated. Rebooting...\"}");
    if (result == SIGNATURE_ERROR && policy == UNSET)
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"Pin a public key before uploading signed firmware\"}");
    if (result == SIGNATURE_ERROR)
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"A valid signed OTA image is required\"}");
    if (result == BACKUP_ERROR)
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"Settings backup failed. OTA canceled\"}");
    if (result == MEMORY_ERROR)
        return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"Insufficient PSRAM for OTA\"}");
    return httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"Upload, validation or install failed. Check target and version\"}");
}

// Follow at most one redirect, from a verified repository asset URL to a
// verified GitHub asset CDN. Metadata has no redirects. Never log signed URLs.
static esp_err_t capture_location(esp_http_client_event_t *event)
{
    if (event->event_id == HTTP_EVENT_ON_HEADER && event->user_data &&
        !strcasecmp(event->header_key, "Location") && rb_asset_redirect(event->header_value))
        strcpy(event->user_data, event->header_value);
    return ESP_OK;
}

static size_t fetch(const char *url, uint8_t *bytes, size_t cap, bool asset)
{
    char *location = asset ? malloc(RB_URL_MAX) : NULL;
    if (location) *location = 0;
    size_t used = 0;
    bool ok = false;
    int64_t deadline = esp_timer_get_time() + DOWNLOAD_US;
    for (int attempt = 0; attempt <= 1 && rb27_outbound_allowed(); ++attempt) {
        esp_http_client_config_t config = {
            .url = attempt ? location : url, .user_agent = "RouterBox-S3",
            .timeout_ms = 15000, .buffer_size_tx = RB_URL_MAX + 256,
            .buffer_size = CHUNK, .disable_auto_redirect = true,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .event_handler = capture_location, .user_data = attempt ? NULL : location
        };
        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (!client) break;
        int64_t len = esp_http_client_open(client, 0) == ESP_OK ? esp_http_client_fetch_headers(client) : -1;
        int code = esp_http_client_get_status_code(client);
        if (attempt == 0 && location && *location && len >= 0 &&
            (code == 301 || code == 302 || code == 303 || code == 307 || code == 308)) {
            esp_http_client_cleanup(client);
            continue;
        }
        if (code == 200 && len >= 0 && len <= (int64_t)cap && (!asset || !len || len == (int64_t)cap)) {
            while (used < cap && esp_timer_get_time() < deadline && rb27_outbound_allowed()) {
                int n = esp_http_client_read(client, (char *)bytes + used, cap - used > CHUNK ? CHUNK : cap - used);
                if (n <= 0) break;
                used += n;
                if (asset) progress = used * 100 / cap;
                if (len && used == len) break;
            }
            // A chunked payload exactly at the limit may still have a final
            // chunk header pending. Reject any extra byte, partial or timeout.
            char extra;
            ok = (!len || used == len) && (!asset || used == cap) &&
                 (len || used != cap || esp_http_client_read(client, &extra, 1) == 0) &&
                 esp_http_client_is_complete_data_received(client);
        }
        esp_http_client_cleanup(client);
        break;
    }
    free(location);
    return ok ? used : 0;
}

typedef struct { char tag[32]; bool stable; } request_t;
static enum stage download(const request_t *request)
{
    const char *tag=request->tag;
    stage = METADATA;
    char url[160];
    if (*tag) snprintf(url, sizeof(url), RB_API "/tags/%s", tag);
    else strcpy(url, RB_API "/latest");
    char *json = heap_caps_malloc(META_MAX + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!json) return MEMORY_ERROR;
    size_t n = fetch(url, (uint8_t *)json, META_MAX, false);
    json[n] = 0;
    cJSON *meta = n && !memchr(json, 0, n) ? cJSON_ParseWithOpts(json, NULL, true) : NULL;
    free(json);
    rb_asset_t asset;
    bool found = meta && (!request->stable ||
        (cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(meta,"prerelease")) && !strstr(tag,"-rc"))) &&
        rb_select_asset(meta, tag, esp_app_get_description()->version,
                                         policy == PINNED, &asset);
    cJSON_Delete(meta);
    if (!found) return RELEASE_ERROR;
    uint8_t *bytes = heap_caps_malloc(asset.length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bytes) return MEMORY_ERROR;
    stage = DOWNLOAD;
    size_t size = fetch(asset.url, bytes, asset.length, true);
    enum stage result = size == asset.length ? install(bytes, size, &asset) : TRANSFER_ERROR;
    free(bytes);
    return result;
}

static void update_task(void *arg)
{
    enum stage result = download(arg);
    free(arg);
    finish(result);
    vTaskDelete(NULL);
}

void rb27_update_status(cJSON *out)
{
    static const char *const names[] = {
        "idle", "metadata", "download", "verify", "backup", "install", "reboot",
        "releaseError", "transferError", "memoryError", "hashError",
        "signatureError", "imageError", "backupError", "installError"
    };
    cJSON_AddStringToObject(out, "stage", names[stage]);
    cJSON_AddStringToObject(out, "version", esp_app_get_description()->version);
    cJSON_AddNumberToObject(out, "progress", progress);
    cJSON_AddBoolToObject(out, "busy", busy);
    cJSON_AddBoolToObject(out, "backup", recovery_has_ota_backup());
    cJSON_AddStringToObject(out, "policy", policy == PINNED ? "signed" : policy == UNSET ? "open" : "blocked");
    if (policy == PINNED) {
        uint8_t digest[32];
        if (!mbedtls_sha256(public_key, sizeof(public_key), digest, 0)) {
            char fingerprint[65];
            for (size_t i = 0; i < sizeof(digest); ++i)
                snprintf(fingerprint + 2*i, 3, "%02x", digest[i]);
            cJSON_AddStringToObject(out, "fingerprint", fingerprint);
        }
    }
}

bool rb28_signed_only(void) { return policy!=UNSET; }

bool rb28_update_permitted(bool plain)
{
    return ota_trial_update_allowed() && key_matches() && (policy==PINNED || (plain && policy==UNSET));
}

esp_err_t rb27_update_action(const char *op, const cJSON *in, cJSON *out)
{
    if (busy || ota_trial_pending() || recovery_pending()) return ESP_ERR_INVALID_STATE;
    if (!strcmp(op, "restore")) {
        if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "confirmed"))) return ESP_ERR_INVALID_ARG;
        esp_err_t err = recovery_restore_ota_backup();
        if (err == ESP_OK) rb27_request_reboot();
        return err;
    }
    if (!strcmp(op, "enroll")) {
        uint8_t key[RB_KEY_SIZE];
        const char *hex = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in, "publicKey"));
        if (policy != UNSET || !key_matches() ||
            !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "confirmed")) ||
            !rb_hex(hex, key, sizeof(key)) || !valid_key(key)) return ESP_ERR_INVALID_ARG;
        esp_err_t err = store_key(key, sizeof(key));
        policy = read_key(public_key);
        if (err != ESP_OK || policy != PINNED || memcmp(key, public_key, sizeof(key))) return ESP_FAIL;
        return ESP_OK;
    }
    if (strcmp(op, "install")) return ESP_ERR_INVALID_ARG;
    const char *tag = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in, "tag"));
    if (!tag || (*tag && !rb_new_tag(tag, esp_app_get_description()->version)) ||
        (policy == UNSET && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "allowUnsigned"))))
        return ESP_ERR_INVALID_ARG;
    if (time(NULL) < 1704067200) {
        cJSON_AddStringToObject(out, "error", "Time synchronization required");
        return ESP_ERR_INVALID_STATE;
    }
    if (!rb27_outbound_allowed() || !start()) return ESP_ERR_INVALID_STATE;
    request_t *copy=malloc(sizeof(*copy));
    if (copy) {
        strcpy(copy->tag,tag); // rb_new_tag limits length to 29
        copy->stable=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"scheduled")) && !rb28_testing();
    }
    if (!copy || xTaskCreate(update_task, "rb_ota", 12288, copy, 3, NULL) != pdPASS) {
        free(copy);
        finish(MEMORY_ERROR);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
#endif
