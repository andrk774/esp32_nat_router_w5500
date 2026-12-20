// Run with update27_signed.sh. Production mbedTLS verifier, OTA installer,
// release metadata processing and action handling, using mock flash and HTTPS.
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rb27.h"
#include "ota_trial.h"
#include "recovery.h"
#include "../main/rb27_update.h"
#include "../main/rb28_maintenance.h"
bool rb28_image_allowed(const uint8_t *data,size_t n) { return rb28_layout_ok(data,n,0,1); }

#define ESP_ERR_NO_MEM 4
#define ESP_ERR_INVALID_STATE 5
#define CONFIG_IDF_FIRMWARE_CHIP_ID 9
#define ESP_IMAGE_HEADER_MAGIC 0xe9
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432
#define OTA_WITH_SEQUENTIAL_WRITES 0
#define NVS_READONLY 0
#define NVS_READWRITE 1
#define HTTP_EVENT_ON_HEADER 1
#define esp_crt_bundle_attach NULL
#define pdPASS 1
#define heap_caps_malloc(n, caps) malloc(n)
#define vTaskDelete(x) ((void)0)
#define xTaskCreate(fn, name, stack, arg, pri, handle) (fn(arg),pdPASS)
#define esp_timer_get_time() now_us
#define pdMS_TO_TICKS(ms) (ms)
#define vTaskDelay(ticks) (now_us += (ticks) * 1000LL)
#define httpd_resp_set_type(req,type) ((void)0)
#define httpd_resp_sendstr(req,str) (upload_msg=(str), strstr(upload_msg,"\"ok\":true") ? ESP_OK : ESP_FAIL)
#define esp_http_client_open(c,n) ESP_OK
#define esp_http_client_get_status_code(c) status
#define esp_http_client_cleanup(c) ((void)0)
#define esp_http_client_is_complete_data_received(c) (received == response_len)
typedef unsigned nvs_handle_t, esp_ota_handle_t;
typedef struct { uint8_t magic, pad[11]; uint16_t chip_id; uint8_t tail[10]; } esp_image_header_t;
typedef struct { uint8_t pad[8]; } esp_image_segment_header_t;
typedef struct { uint32_t magic_word, pad[3]; char version[32], project_name[32]; } esp_app_desc_t;
typedef struct { unsigned size; } esp_partition_t;
typedef struct { int event_id; void *user_data; char *header_key, *header_value; } esp_http_client_event_t;
typedef struct {
    const char *url, *user_agent;
    int timeout_ms, buffer_size_tx, buffer_size, disable_auto_redirect;
    void *crt_bundle_attach, *user_data;
    esp_err_t (*event_handler)(esp_http_client_event_t *);
} esp_http_client_config_t;
typedef esp_http_client_config_t *esp_http_client_handle_t;
typedef struct httpd_req { size_t content_len, pos; } httpd_req_t;

static uint8_t der[RB_KEY_SIZE], nvs[RB_KEY_SIZE], data[9000];
static size_t key_len, data_len, received, response_len, written;
static const uint8_t *response;
static const char *upload_msg;
static char metadata[1024];
static int status, backups, selected, reboots;
static bool fail_backup, trial;
static int64_t now_us, offline_until;
static size_t range_start;
static int requests, ranges, aborts, finalized, metadata_requests;
static bool power_ok = true;
enum link_fault { CLEAN, INTERRUPT, TWICE, OFFLINE, META_LOST, BAD_START, BAD_END, BAD_TOTAL, SHORT_LENGTH,
                  FULL_RESPONSE, ABSENT_RANGE, DUP_RANGE, ENCODED, CHANGED, EXHAUST, LATE, BAD_REDIRECT };
static enum link_fault fault;
enum point { NONE, UPLOAD, ASSET, BACKED_UP, OPENED, FIRST_WRITE, LAST_WRITE, ENDED, SELECTED };
static enum point low_at, cut_at;
static jmp_buf power_cycle;
static void checkpoint(enum point point)
{
    if (point == low_at) power_ok = false;
    if (point == cut_at) longjmp(power_cycle, 1);
}
bool rb30_ota_power_ok(void) { return power_ok; }
static esp_app_desc_t local = { .version = "2.7.0", .project_name = "esp32_nat_router" };
static esp_partition_t next = {RB_IMAGE_MAX};
static int nvs_open(const char *s, int mode, unsigned *h)
{
    *h = 1;
    return !mode && !key_len ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
static int nvs_set_blob(unsigned h, const char *k, const uint8_t *p, size_t n)
{
    memcpy(nvs,p,n);
    key_len = n;
    return ESP_OK;
}
static int nvs_get_blob(unsigned h, const char *k, uint8_t *p, size_t *n)
{
    memcpy(p,nvs,key_len);
    *n = key_len;
    return ESP_OK;
}
static int nvs_commit(unsigned h) { return ESP_OK; }
static void nvs_close(unsigned h) {}
bool ota_trial_pending(void) { return trial; }
bool ota_trial_update_allowed(void) { return !trial; }
bool recovery_pending(void) { return false; }
bool recovery_has_ota_backup(void) { return backups > 0; }
esp_err_t recovery_restore_ota_backup(void) { return ESP_FAIL; }
esp_err_t recovery_backup_before_ota(void)
{
    if (fail_backup) return ESP_FAIL;
    backups++;
    checkpoint(BACKED_UP);
    return ESP_OK;
}
void rb27_request_reboot(void) { assert(false); }
bool rb28_testing(void) { return false; }
bool rb27_outbound_allowed(void) { return now_us >= offline_until; }
void rb27_reboot_after_update(void) { reboots++; }
static const esp_app_desc_t *esp_app_get_description(void) { return &local; }
static const esp_partition_t *esp_ota_get_next_update_partition(void *from) { return &next; }
static int esp_ota_begin(const esp_partition_t *to, int mode, unsigned *h)
{
    assert(power_ok && backups > selected && to == &next);
    written = 0;
    *h = 1;
    checkpoint(OPENED);
    return ESP_OK;
}
static int esp_ota_write(unsigned h, const uint8_t *p, size_t n)
{
    assert(power_ok && !memcmp(data + written, p, n));
    written += n;
    checkpoint(written == 8192 ? LAST_WRITE : FIRST_WRITE);
    return ESP_OK;
}
static int esp_ota_end(unsigned h)
{
    assert(power_ok && written == 8192);
    finalized++;
    checkpoint(ENDED);
    return ESP_OK;
}
static void esp_ota_abort(unsigned h) { aborts++; }
static int esp_ota_set_boot_partition(const esp_partition_t *to)
{
    assert(power_ok && to == &next && finalized > selected);
    selected++;
    checkpoint(SELECTED);
    return ESP_OK;
}
static int httpd_req_recv(httpd_req_t *req, char *buf, size_t n)
{
    memcpy(buf, data + req->pos, n);
    req->pos += n;
    checkpoint(UPLOAD);
    return n;
}
static esp_http_client_handle_t esp_http_client_init(esp_http_client_config_t *client)
{
    assert(rb27_outbound_allowed() && client->disable_auto_redirect);
    range_start = 0;
    return client;
}
int esp_http_client_set_header(esp_http_client_handle_t c, const char *key, const char *value)
{
    if (!strcmp(key, "Range")) {
        if (!strcmp(value, "bytes=4096-")) range_start = 4096;
        else if (!strcmp(value, "bytes=8192-")) range_start = 8192;
        else assert(!"unexpected Range");
    }
    return ESP_OK;
}
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c)
{
    received = 0;
    status = 200;
    if (!strcmp(c->url, RB_API "/latest") || !strcmp(c->url,RB_API "/tags/v2.7.1")) {
        metadata_requests++;
        assert(!range_start);
        response = (const uint8_t *)metadata;
        response_len = strlen(metadata);
    } else if (!strcmp(c->url, RB_ASSETS "/v2.7.1/esp32-s3-router-2.7.1.signed.bin") ||
               !strcmp(c->url, RB_ASSETS "/v2.7.1/esp32-s3-router-2.7.1.bin")) {
        status = 302;
        esp_http_client_event_t evt = {1,c->user_data,"Location","https://release-assets.githubusercontent.com/app"};
        if (fault == BAD_REDIRECT && requests) evt.header_value = "http://objects.githubusercontent.com/app";
        c->event_handler(&evt);
        return 0;
    } else {
        assert(!strcmp(c->url, "https://release-assets.githubusercontent.com/app"));
        requests++;
        assert(requests <= 5);
        response = data + range_start;
        response_len = data_len - range_start;
        if (range_start) {
            ranges++;
            status = fault == FULL_RESPONSE ? 200 : 206;
            if (fault == SHORT_LENGTH) return response_len - 1;
            if (fault == ENCODED) {
                esp_http_client_event_t evt = {1,c->user_data,"Content-Encoding","gzip"};
                c->event_handler(&evt);
            }
            if (fault != ABSENT_RANGE) {
                char range[64];
                snprintf(range, sizeof(range), "bytes %zu-%zu/%zu",
                    range_start + (fault == BAD_START), data_len - 1 - (fault == BAD_END),
                    data_len + (fault == BAD_TOTAL));
                esp_http_client_event_t evt = {1,c->user_data,"Content-Range",range};
                c->event_handler(&evt);
                if (fault == DUP_RANGE) c->event_handler(&evt);
            }
        }
    }
    return response_len;
}
static int esp_http_client_read(esp_http_client_handle_t c, char *p, size_t n)
{
    bool asset = response != (const uint8_t *)metadata;
    if (!asset && fault == META_LOST && metadata_requests == 1) {
        if (received) return -1;
        n = 13;
    }
    if (asset && fault && ((requests == 1 && received == 4096) ||
        (fault == TWICE && requests == 2 && received == 4096) ||
        (fault == EXHAUST && requests > 1))) {
        if (fault == OFFLINE) offline_until = now_us + 4000000;
        if (fault == LATE) now_us += 301000000;
        return -1;
    }
    if (n > response_len - received) n = response_len - received;
    memcpy(p, response + received, n);
    if (asset && range_start && !received && fault == CHANGED) *p ^= 1;
    received += n;
    if (asset) checkpoint(ASSET);
    return n;
}

#include "../main/rb27_update.c"

static int upload(size_t n)
{
    httpd_req_t req = { .content_len = n };
    return rb27_update_upload(&req);
}

static void reset_device(void)
{
    busy = false;
    fault = CLEAN;
    low_at = cut_at = NONE;
    power_ok = true;
    requests = ranges = backups = selected = reboots = finalized = aborts = 0;
    metadata_requests = 0;
    now_us = offline_until = written = 0;
    rb27_update_init();
    assert(policy == PINNED);
}

static void test_resume(cJSON *in)
{
    for (enum link_fault f = INTERRUPT; f <= BAD_REDIRECT; ++f) {
        reset_device();
        fault = f;
        assert(rb27_update_action("install",in,NULL) == ESP_OK);
        if (f == INTERRUPT || f == TWICE || f == OFFLINE || f == META_LOST) {
            assert(stage == REBOOT && selected == 1 && reboots == 1 && written == 8192);
            assert(requests == (f == TWICE ? 3 : 2) && ranges == requests - 1);
            assert(metadata_requests == (f == META_LOST ? 2 : 1));
            cJSON *report = cJSON_CreateObject();
            rb27_update_status(report);
            assert(cJSON_GetNumberValue(cJSON_GetObjectItem(report,"retries")) == (f == INTERRUPT ? 1 : 2));
            cJSON_Delete(report);
            assert(now_us >= 1000000 && now_us < 300000000);
        } else {
            assert(stage == (f == CHANGED ? HASH_ERROR : TRANSFER_ERROR));
            assert(!busy && !backups && !selected && !written && !reboots);
            if (f == EXHAUST) assert(requests == 5 && ranges == 4);
            else if (f == LATE || f == BAD_REDIRECT) assert(requests == 1);
            else assert(requests == 2 && ranges == 1);
        }
    }
}

static void test_power(cJSON *in)
{
    reset_device();
    power_ok = false;
    assert(upload(data_len) != ESP_OK && !busy);
    assert(strstr(upload_msg, "power"));
    assert(rb27_update_action("install",in,NULL) == ESP_ERR_INVALID_STATE);
    assert(!requests && !backups && !selected);
    power_ok = true;
    assert(upload(0) != ESP_OK && !strstr(upload_msg, "power"));
    for (enum point p = UPLOAD; p <= ENDED; ++p) {
        reset_device();
        low_at = p;
        if (p == ASSET) assert(rb27_update_action("install",in,NULL) == ESP_OK);
        else assert(upload(data_len) != ESP_OK);
        assert(!power_ok && !busy && !selected && !reboots);
        assert(aborts == (p >= OPENED && p <= LAST_WRITE));
        assert(finalized == (p == ENDED));
        assert(backups == (p >= BACKED_UP));
        cJSON *report = cJSON_CreateObject();
        rb27_update_status(report);
        assert(cJSON_IsFalse(cJSON_GetObjectItem(report,"powerOk")));
        assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(report,"stage")), "powerError"));
        cJSON_Delete(report);
    }
}

// Simulate abrupt reset at each persistent boundary, bypassing normal cleanup.
// Boot selection changes only once and only after the entire image validates.
static void test_power_cuts(void)
{
    for (enum point p = BACKED_UP; p <= SELECTED; ++p) {
        reset_device();
        cut_at = p;
        if (!setjmp(power_cycle)) {
            install(data, data_len, NULL);
            assert(!"power cut was missed");
        }
        assert(backups == 1 && !reboots && !aborts);
        assert(written == (p < FIRST_WRITE ? 0 : p == FIRST_WRITE ? 4096 : 8192));
        assert(selected == (p == SELECTED) && finalized == (p >= ENDED));
        cut_at = NONE;
        rb27_update_init();
        assert(policy == PINNED && recovery_has_ota_backup());
        if (!selected) assert(upload(data_len) == ESP_OK && selected == 1);
    }
}

static void hex(char *out, const uint8_t *bytes, size_t n)
{
    for (size_t i=0; i<n; ++i) snprintf(out+2*i,3,"%02x",bytes[i]);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *f = fopen(argv[1],"rb");
    assert(f && fread(der,1,sizeof(der),f)==sizeof(der) && !fclose(f));
    f = fopen(argv[2],"rb");
    assert(f);
    data_len = fread(data,1,sizeof(data),f);
    assert(data_len > 8192 && !fclose(f));
    rb27_update_init();
    assert(policy == UNSET);
    assert(upload(data_len) != ESP_OK && stage == SIGNATURE_ERROR);
    cJSON *in = cJSON_Parse("{\"tag\":\"\",\"confirmed\":true}");
    assert(rb27_update_action("install",in,NULL) != ESP_OK); // unsigned needs consent
    char pin[2*RB_KEY_SIZE+1];
    hex(pin,der,sizeof(der));
    cJSON_AddStringToObject(in,"publicKey",pin);
    assert(rb27_update_action("enroll",in,NULL) == ESP_OK && policy == PINNED);
    assert(rb27_update_action("enroll",in,NULL) != ESP_OK);
    assert(upload(8192) != ESP_OK && stage == SIGNATURE_ERROR);
    data[500] ^= 1;
    assert(upload(data_len) != ESP_OK && stage == SIGNATURE_ERROR);
    data[500] ^= 1;
    data[8200] ^= 1;
    assert(upload(data_len) != ESP_OK && stage == SIGNATURE_ERROR);
    data[8200] ^= 1;
    trial = true;
    assert(upload(data_len) != ESP_OK);
    trial = false;
    fail_backup = true;
    assert(upload(data_len) != ESP_OK && stage == BACKUP_ERROR);
    fail_backup = false;
    assert(!written && !selected && !backups && !reboots);
    assert(upload(data_len) == ESP_OK && selected == 1 && reboots == 1);
    assert(upload(data_len) != ESP_OK && selected == 1); // reboot pending
    busy = false;
    uint8_t digest[32];
    char sha[65];
    assert(!mbedtls_sha256(data,data_len,digest,0));
    hex(sha,digest,sizeof(digest));
    snprintf(metadata,sizeof(metadata),
        "{\"draft\":false,\"prerelease\":false,\"tag_name\":\"v2.7.1\",\"assets\":[{"
        "\"name\":\"esp32-s3-router-2.7.1.signed.bin\","
        "\"browser_download_url\":\"" RB_ASSETS "/v2.7.1/esp32-s3-router-2.7.1.signed.bin\","
        "\"digest\":\"sha256:%s\",\"size\":%zu}]}", sha,data_len);
    data[900] ^= 1;
    assert(rb27_update_action("install",in,NULL) == ESP_OK && stage == HASH_ERROR);
    data[900] ^= 1;
    assert(rb27_update_action("install",in,NULL) == ESP_OK && selected == 2 && reboots == 2);
    test_resume(in);
    // A matching release digest cannot override the pinned signature.
    reset_device();
    data[5000] ^= 1;
    assert(!mbedtls_sha256(data,data_len,digest,0));
    char altered[65];
    hex(altered,digest,sizeof(digest));
    char *published = strstr(metadata, sha);
    assert(published);
    memcpy(published,altered,64);
    fault = INTERRUPT;
    assert(rb27_update_action("install",in,NULL) == ESP_OK && stage == SIGNATURE_ERROR);
    assert(ranges == 1 && !backups && !selected);
    data[5000] ^= 1;
    memcpy(published,sha,64);
    test_power(in);
    test_power_cuts();
    reset_device();
    nvs[0] ^= 1;
    rb27_update_init();
    assert(policy == BLOCKED && upload(8192) != ESP_OK);
    rb27_update_forget_key();
    rb27_update_init();
    assert(policy == UNSET);
    data_len = 8192;
    assert(!mbedtls_sha256(data,data_len,digest,0));
    hex(sha,digest,sizeof(digest));
    snprintf(metadata,sizeof(metadata),
        "{\"draft\":false,\"prerelease\":false,\"tag_name\":\"v2.7.1\",\"assets\":[{"
        "\"name\":\"esp32-s3-router-2.7.1.bin\","
        "\"browser_download_url\":\"" RB_ASSETS "/v2.7.1/esp32-s3-router-2.7.1.bin\","
        "\"digest\":\"sha256:%s\",\"size\":%zu}]}", sha,data_len);
    cJSON_AddBoolToObject(in,"allowUnsigned",true);
    cJSON_ReplaceItemInObject(in,"tag",cJSON_CreateString("v2.7.1"));
    cJSON_AddBoolToObject(in,"scheduled",true);
    char *flag=strstr(metadata,"\"prerelease\":false")+strlen("\"prerelease\":");
    memcpy(flag,"true ",5);
    assert(rb27_update_action("install",in,NULL)==ESP_OK && stage==RELEASE_ERROR && !selected);
    memcpy(flag,"false",5);
    assert(rb27_update_action("install",in,NULL) == ESP_OK && selected == 1 && reboots == 1);
    cJSON_Delete(in);
    puts("Signed OTA, GitHub resume, power checks and simulated write interruption passed");
}
