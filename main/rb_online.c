/* All outbound HTTPS runs on a separate task. Do not log bot URLs, tokens,
 * responses or chat IDs. Credentials never leave the configured endpoint. */
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "cJSON.h"
#include "wifi_config.h"
#include "rb_online.h"
#include "rb_release.h"
#include "web_password.h"

#define REPO "andrk774/esp32_nat_router_w5500"
#define RELEASES "https://github.com/" REPO "/releases"
#define RELEASE_API "https://api.github.com/repos/" REPO "/releases?per_page=5"
#define RESPONSE_LIMIT (80u * 1024)
#define RETRY_US (60LL * 1000000)

typedef struct { char *text; size_t length; bool overflow; } response_t;
typedef struct { char text[256]; } message_t;
typedef struct {
    char tag[32];
    bool busy, failed, available;
} update_t;
enum delivery { DISABLED, WAITING, SENT, FAILED };
static atomic_int delivery;
static const rb_options_t *cfg;
static QueueHandle_t notices;
static TaskHandle_t worker;
static portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;
static update_t update;
static int64_t last_check = -RETRY_US;

static esp_err_t receive(esp_http_client_event_t *event)
{
    response_t *r = event->user_data;
    if (!r || event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
    size_t n = event->data_len;
    if (r->overflow || n > RESPONSE_LIMIT - r->length) {
        r->overflow = true;
        return ESP_FAIL;
    }
    char *buf = realloc(r->text, r->length + n + 1);
    if (!buf) {
        r->overflow = true;
        return ESP_ERR_NO_MEM;
    }
    memcpy(buf + r->length,event->data,n);
    r->text = buf;
    r->length += n;
    buf[r->length] = 0;
    return ESP_OK;
}

static bool exchange(const char *url, const char *post, response_t *response)
{
    esp_http_client_config_t conf = {
        .url = url, .user_agent = "RouterBox-S3", .timeout_ms = 10000,
        .method = post ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach, .disable_auto_redirect = true,
        .event_handler = receive, .user_data = response, .buffer_size_tx = 1024
    };
    esp_http_client_handle_t client = esp_http_client_init(&conf);
    if (!client) return false;
    bool success = true;
    if (post) success = esp_http_client_set_header(client,"Content-Type","application/json")==ESP_OK &&
        esp_http_client_set_post_field(client,post,strlen(post))==ESP_OK;
    success = success && esp_http_client_perform(client)==ESP_OK &&
        esp_http_client_get_status_code(client)==200;
    esp_http_client_cleanup(client);
    return success;
}

static bool send_message(const char *message)
{
    char url[200];
    snprintf(url,sizeof(url),"https://api.telegram.org/bot%s/sendMessage",cfg->token);
    cJSON *obj = cJSON_CreateObject();
    if (!obj) return false;
    char *json = NULL;
    if (cJSON_AddStringToObject(obj,"chat_id",cfg->chat) &&
        cJSON_AddStringToObject(obj,"text",message)) json = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    bool ok = json && exchange(url,json,NULL);
    cJSON_free(json);
    return ok;
}

static void check_releases(void)
{
    response_t r = {0};
    update_t result = {.failed = true};
    if (exchange(RELEASE_API,NULL,&r) && !r.overflow && r.text) {
        cJSON *list = cJSON_ParseWithOpts(r.text,NULL,true);
        if (cJSON_IsArray(list)) {
            const char *tag = rb_release_tag(list);
            rb_version_t remote, local;
            if (tag && rb_parse_version(tag,&remote) &&
                rb_parse_version(esp_app_get_description()->version,&local)) {
                strlcpy(result.tag,tag,sizeof(result.tag));
                result.available = rb_after(remote,local);
                result.failed = false;
            }
        }
        cJSON_Delete(list);
    }
    free(r.text);
    portENTER_CRITICAL(&status_lock);
    update = result;
    portEXIT_CRITICAL(&status_lock);
}

static void online_task(void *arg)
{
    message_t pending = {0};
    int64_t retry_at = 0;
    unsigned attempts = 0;
    for (;;) {
        bool ready = ap_connect && time(NULL)>=1704067200;
        portENTER_CRITICAL(&status_lock);
        bool check = update.busy;
        portEXIT_CRITICAL(&status_lock);
        if (check) {
            if (ready) check_releases();
            else {
                portENTER_CRITICAL(&status_lock);
                update.busy = false;
                update.failed = true;
                portEXIT_CRITICAL(&status_lock);
            }
        }
        if (ready && notices && rb_internet_ready() && !rb_trial_pending() && esp_timer_get_time()>=retry_at &&
            (pending.text[0] || xQueueReceive(notices,&pending,0)==pdTRUE)) {
            bool ok = is_web_password_set() && send_message(pending.text);
            atomic_store(&delivery,ok ? SENT : FAILED);
            if (ok || ++attempts >= 3) {
                pending.text[0] = 0;
                attempts = 0;
            }
            retry_at = esp_timer_get_time() + (ok ? 1500000 : RETRY_US);
        }
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(3000));
    }
}

void rb_online_start(const rb_options_t *options)
{
    cfg = options;
    if (cfg->telegram && is_web_password_set()) {
        notices = xQueueCreate(12,sizeof(message_t));
        atomic_store(&delivery, notices ? WAITING : FAILED);
    }
    if (xTaskCreate(online_task,"rb_https",12288,NULL,3,&worker)!=pdPASS) {
        if (notices) atomic_store(&delivery,FAILED);
    }
}

void rb_notice(const char *message)
{
    if (!worker || !notices || !message || !*message || strlen(message)>=sizeof(((message_t *)0)->text)) return;
    message_t item;
    strlcpy(item.text,message,sizeof(item.text));
    if (xQueueSend(notices,&item,0)!=pdTRUE) {
        // After a long outage, prefer a current recovery alert over a stale one.
        message_t old;
        xQueueReceive(notices,&old,0);
        xQueueSend(notices,&item,0);
    }
    atomic_store(&delivery,WAITING);
    xTaskNotifyGive(worker);
}

esp_err_t rb_check_updates(void)
{
    int64_t now = esp_timer_get_time();
    if (!worker || !ap_connect || time(NULL)<1704067200 || now-last_check<RETRY_US)
        return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&status_lock);
    bool busy = update.busy;
    update.busy = true;
    portEXIT_CRITICAL(&status_lock);
    if (busy) return ESP_ERR_INVALID_STATE;
    last_check = now;
    xTaskNotifyGive(worker);
    return ESP_OK;
}

void rb_online_status(cJSON *root)
{
    portENTER_CRITICAL(&status_lock);
    update_t state = update;
    portEXIT_CRITICAL(&status_lock);
    static const char *const names[] = {"disabled","waiting","sent","failed"};
    cJSON_AddStringToObject(root,"telegramState",names[atomic_load(&delivery)]);
    cJSON *obj = cJSON_AddObjectToObject(root,"update");
    if (!obj) return;
    cJSON_AddBoolToObject(obj,"busy",state.busy);
    cJSON_AddBoolToObject(obj,"error",state.failed);
    cJSON_AddBoolToObject(obj,"available",state.available);
    cJSON_AddStringToObject(obj,"version",state.tag[0] ? state.tag+1 : "");
    char url[128] = RELEASES;
    if (state.tag[0]) snprintf(url,sizeof(url),RELEASES "/tag/%s",state.tag);
    cJSON_AddStringToObject(obj,"url",url);
}
