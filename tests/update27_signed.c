// Run with update27_signed.sh. Production mbedTLS verifier, OTA installer,
// release metadata processing and action handling, using mock flash and HTTPS.
#include <assert.h>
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
#define esp_timer_get_time() 0
#define httpd_resp_set_type(req,type) ((void)0)
#define httpd_resp_sendstr(req,str) (strstr(str,"\"ok\":true") ? ESP_OK : ESP_FAIL)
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
static char metadata[1024];
static int status, backups, selected, reboots;
static bool fail_backup, trial;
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
    return ESP_OK;
}
void rb27_request_reboot(void) { assert(false); }
bool rb28_testing(void) { return false; }
bool rb27_outbound_allowed(void) { return true; }
void rb27_reboot_after_update(void) { reboots++; }
static const esp_app_desc_t *esp_app_get_description(void) { return &local; }
static const esp_partition_t *esp_ota_get_next_update_partition(void *from) { return &next; }
static int esp_ota_begin(const esp_partition_t *to, int mode, unsigned *h)
{
    assert(backups == selected + 1 && to == &next);
    written = 0;
    *h = 1;
    return ESP_OK;
}
static int esp_ota_write(unsigned h, const uint8_t *p, size_t n)
{
    assert(!memcmp(data + written, p, n));
    written += n;
    return ESP_OK;
}
static int esp_ota_end(unsigned h) { assert(written == 8192); return ESP_OK; }
static void esp_ota_abort(unsigned h) { assert(false); }
static int esp_ota_set_boot_partition(const esp_partition_t *to) { selected++; return ESP_OK; }
static int httpd_req_recv(httpd_req_t *req, char *buf, size_t n)
{
    memcpy(buf, data + req->pos, n);
    req->pos += n;
    return n;
}
static esp_http_client_handle_t esp_http_client_init(esp_http_client_config_t *client) {return client;}
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c)
{
    received = 0;
    status = 200;
    if (!strcmp(c->url, RB_API "/latest") || !strcmp(c->url,RB_API "/tags/v2.7.1")) {
        response = (const uint8_t *)metadata;
        response_len = strlen(metadata);
    } else if (!strcmp(c->url, RB_ASSETS "/v2.7.1/esp32-s3-router-2.7.1.signed.bin") ||
               !strcmp(c->url, RB_ASSETS "/v2.7.1/esp32-s3-router-2.7.1.bin")) {
        status = 302;
        esp_http_client_event_t evt = {1,c->user_data,"Location","https://release-assets.githubusercontent.com/app"};
        c->event_handler(&evt);
        return 0;
    } else {
        assert(!strcmp(c->url, "https://release-assets.githubusercontent.com/app"));
        response = data;
        response_len = data_len;
    }
    return response_len;
}
static int esp_http_client_read(esp_http_client_handle_t c, char *p, size_t n)
{
    if (n > response_len - received) n = response_len - received;
    memcpy(p, response + received, n);
    received += n;
    return n;
}

#include "../main/rb27_update.c"

static int upload(size_t n)
{
    httpd_req_t req = { .content_len = n };
    return rb27_update_upload(&req);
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
    busy = false;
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
    assert(rb27_update_action("install",in,NULL)==ESP_OK && stage==RELEASE_ERROR && selected==2);
    memcpy(flag,"false",5);
    assert(rb27_update_action("install",in,NULL) == ESP_OK && selected == 3 && reboots == 3);
    cJSON_Delete(in);
    puts("Signed local and GitHub OTA integration tests passed");
}
