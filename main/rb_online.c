/* All outbound HTTPS runs on a separate task. Do not log bot URLs, tokens,
 * responses or chat IDs. Credentials never leave the configured endpoint. */
#include <inttypes.h>
#include <stdio.h>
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
#include "rb27.h"
#include "rb31_diag.h"
#include "rb32_guard.h"
#include "rb27_telegram.h"
#include "rb_release.h"
#include "web_password.h"

#define REPO "andrk774/esp32_nat_router_w5500"
#define RELEASES "https://github.com/" REPO "/releases"
#define RELEASE_API "https://api.github.com/repos/" REPO "/releases?per_page=5"
#define RESPONSE_LIMIT (80u * 1024)
#define RETRY_US (60LL * 1000000)

typedef struct { char *text; size_t length, limit; bool overflow, failed; } response_t;
typedef struct { char text[256]; } message_t;
typedef struct {
    char tag[32];
    bool busy, failed, available, empty;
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
    if (r->failed) return ESP_ERR_NO_MEM;
    if (r->overflow || n > r->limit - r->length) {
        r->overflow = true;
        return ESP_FAIL;
    }
    char *buf = realloc(r->text, r->length + n + 1);
    if (!buf) {
        r->failed = true;
        return ESP_ERR_NO_MEM;
    }
    memcpy(buf + r->length,event->data,n);
    r->text = buf;
    r->length += n;
    buf[r->length] = 0;
    return ESP_OK;
}

// Only the HTTPS task owns these. Reuse the connection for idle long polls,
// releasing its TLS buffers before another request or when polling stops.
static esp_http_client_handle_t poller;
static response_t incoming;

static void close_poll(void)
{
    if (poller) esp_http_client_cleanup(poller);
    poller = NULL;
}

static esp_http_client_handle_t open_client(const char *method, response_t *response)
{
    char path[160];
    if (method) snprintf(path,sizeof(path),"/bot%s/%s",cfg->token,method);
    esp_http_client_config_t conf = {
        .url = method ? NULL : RELEASE_API,
        .host = method ? "api.telegram.org" : NULL,
        .path = method ? path : NULL, .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .user_agent = "RouterBox-S3", .timeout_ms = response == &incoming ? 20000 : 10000,
        .method = method ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach, .disable_auto_redirect = true,
        .event_handler = receive, .user_data = response, .buffer_size_tx = 1024
    };
    return esp_http_client_init(&conf);
}

static bool exchange(esp_http_client_handle_t client, const char *post)
{
    if (post && (esp_http_client_set_header(client,"Content-Type","application/json")!=ESP_OK ||
        esp_http_client_set_post_field(client,post,strlen(post))!=ESP_OK)) return false;
    return esp_http_client_perform(client)==ESP_OK && esp_http_client_get_status_code(client)==200;
}

bool rb_online_alerts_enabled(void)
{
    return cfg && cfg->telegram && notices && worker;
}

bool rb_online_telegram_poll(int64_t offset, char **json, size_t *length)
{
    static char body[128];
    snprintf(body,sizeof(body),"{\"offset\":%" PRId64 ",\"limit\":1,\"timeout\":10,"
             "\"allowed_updates\":[\"message\"]}",offset);
    incoming = (response_t){.limit=8192};
    if (!poller) poller = open_client("getUpdates",&incoming);
    bool ok = poller && exchange(poller,body) && !incoming.failed;
    if (!ok || incoming.overflow) {
        close_poll();
        free(incoming.text);
        incoming.text = NULL;
        incoming.length = 0;
    }
    *json = incoming.text;
    *length = incoming.length;
    incoming.text = NULL;
    return ok;
}

static bool one_request(const char *method, const char *post, response_t *response)
{
    close_poll();
    esp_http_client_handle_t client = open_client(method,response);
    if (!client) return false;
    bool ok = exchange(client,post);
    esp_http_client_cleanup(client);
    return ok;
}

bool rb_online_telegram_send(const char *json)
{
    return one_request("sendMessage",json,NULL);
}

static bool send_message(const char *message)
{
    cJSON *obj = cJSON_CreateObject();
    if (!obj) return false;
    char *json = NULL;
    if (cJSON_AddStringToObject(obj,"chat_id",cfg->chat) &&
        cJSON_AddStringToObject(obj,"text",message)) json = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    bool ok = json && rb_online_telegram_send(json);
    cJSON_free(json);
    return ok;
}

static void check_releases(void)
{
    response_t r = {.limit=RESPONSE_LIMIT};
    update_t result = {.failed = true};
    if (one_request(NULL,NULL,&r) && !r.overflow && !r.failed && r.text) {
        cJSON *list = cJSON_ParseWithOpts(r.text,NULL,true);
        if (cJSON_IsArray(list)) {
            const char *tag = rb_release_channel(list,rb28_testing(),rb28_signed_only());
            rb_version_t remote, local;
            if (!tag) {
                result.empty=true;
                result.failed=false;
            } else if (rb_parse_version(tag,&remote) &&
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

void rb_online_wake(void)
{
    if (worker) xTaskNotifyGive(worker);
}

static void online_task(void *arg)
{
    message_t pending = {0};
    int64_t retry_at = 0, poll_at = 0;
    unsigned attempts = 0;
    for (;;) {
        if (rb31_heartbeat(RB31_HTTPS)) {
            close_poll();
            retry_at=poll_at=0;
            rb31_recovered(RB31_HTTPS);
        }
        if (rb32_report_due()) {
            close_poll();
            rb32_deliver();
        }
        rb31_checks();
        bool ready = rb27_outbound_allowed() && time(NULL)>=1704067200;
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
        bool active = ready && rb_online_alerts_enabled() && rb_internet_ready() && rb27_telegram_active();
        if (active && esp_timer_get_time() >= poll_at) {
            bool ok = rb27_telegram_poll();
            if (!ok) close_poll();
            poll_at = esp_timer_get_time() + (ok ? 1000000 : RETRY_US);
        } else if (!active) close_poll();
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(active ? 1000 : 3000));
    }
}

void rb_online_start(const rb_options_t *options)
{
    cfg = options;
    if (!rb27_mini() && !rb27_safe_mode()) rb27_telegram_init();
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
    if (message && *message) rb27_record_notice(message);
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
    if (!worker || !rb27_outbound_allowed() || time(NULL)<1704067200 || now-last_check<RETRY_US)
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
    cJSON_AddBoolToObject(obj,"empty",state.empty);
    cJSON_AddBoolToObject(obj,"available",state.available);
    cJSON_AddStringToObject(obj,"version",state.tag[0] ? state.tag+1 : "");
    char url[128] = RELEASES;
    if (state.tag[0]) snprintf(url,sizeof(url),RELEASES "/tag/%s",state.tag);
    cJSON_AddStringToObject(obj,"url",url);
}
