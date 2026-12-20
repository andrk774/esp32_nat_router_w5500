/* Rate limiting, usage accounting and scheduled Internet access for SoftAP. */
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lwip/pbuf.h"
#include "nvs.h"
#include "client_policy.h"
#include "rb27.h"
#include "policy_core.h"
#include "router_runtime.h"
#include "rb28_rules.h"
#include "rb27_family.h"
#include "router_config.h"
#include "wifi_config.h"

#define POLICY_COUNT 16
#define CHECKPOINT_US (300LL * 1000000)
_Static_assert(sizeof(policy_record_t) == 56, "Update the policy1 NVS format");

static const char *TAG = "client_policy";
static policy_slot_t slots[POLICY_COUNT];
static atomic_int slot_limit;
static policy_time_t wall_clock;
static int64_t last_checkpoint;

/* The mutex serializes configuration, clock updates and NVS writes.
 * The packet path takes only the spinlock and never waits for flash or JSON. */
static StaticSemaphore_t mutex_buffer;
static SemaphoreHandle_t mutex;
static portMUX_TYPE packet_lock = portMUX_INITIALIZER_UNLOCKED;

void rb29_policy_enter(void) { portENTER_CRITICAL(&packet_lock); }
void rb29_policy_exit(void) { portEXIT_CRITICAL(&packet_lock); }

/* MACs change only while both locks are held. A zero MAC marks an empty slot.
 * Don't parse frames or lock the packet path if no rules are configured. */
static void refresh_slot_limit(void)
{
    int n = POLICY_COUNT;
    while (n && !policy_valid_mac(slots[n-1].record.rule.mac)) --n;
    atomic_store(&slot_limit, n);
}

static int find_slot(const uint8_t mac[6], int count)
{
    for (int i = 0; i < count; ++i) {
        if (!memcmp(slots[i].record.rule.mac, mac, 6)) return i;
    }
    return -1;
}

bool client_policy_allow(const struct pbuf *p, bool download)
{
    int count = atomic_load(&slot_limit);
    bool cutoff=atomic_load(&rb28_paused) ||
        (rb27_mobile_blocked() && (rb27_mobile_only() || !ap_connect));
    const rb28_settings_t *rules=&rb28_settings;
    bool restricted=rules->backup_only && router_profile.backup;
    bool reserve=atomic_load(&rb30_reserving);
    bool mobile_backup=(restricted || reserve) && rb27_mobile_only();
    bool backup=mobile_backup || (restricted && !ap_connect);
    uint32_t guest=router_guest_active() ? (download ? rules->guest_down : rules->guest_up) : 0;
    bool family=rb29_family_active();
    if ((!family && !count && !cutoff && !rb27_priority_enabled() &&
         !rules->background && !backup && !guest) || !p || p->tot_len < POLICY_HEADER_LEN) return true;
    // Maximum IPv4 header plus Ethernet and the two port numbers. lwIP
    // may put even the fixed header in more than one buffer.
    uint8_t hdr[14+60+4];
    uint16_t len=POLICY_HEADER_LEN;
    const uint8_t *frame = pbuf_get_contiguous(p, hdr, sizeof(hdr), len, 0);
    if (!frame) return false;
    if ((family || rules->background || backup) && frame[12]==8 && !frame[13] && frame[14]>>4==4 &&
        (frame[23]==6 || frame[23]==17) && !(frame[20]&0x1f) && !frame[21]) {
        unsigned ihl=4*(frame[14]&15);
        if (ihl>=20 && p->tot_len>=14+ihl+4) {
            len=14+ihl+4;
            frame=pbuf_get_contiguous(p,hdr,sizeof(hdr),len,0);
            if (!frame) return false;
        }
    }
    const uint8_t *mac = policy_frame_mac(frame, download, my_ap_ip);
    if (!mac) {
        // Keep the panel and DHCP available. A client outside the backup
        // list also cannot use the AP as an upstream DNS proxy over 4G.
        if (mobile_backup && !download && frame[12]==8 && !frame[13] && frame[23]==17 &&
            !memcmp(frame+30,&my_ap_ip,4) && !rb28_permitted(rules,frame+6,true)) {
            unsigned ihl=4*(frame[14]&15);
            if (ihl<20 || len<14+ihl+4 || (frame[20]&0x3f) || frame[21] ||
                dns_read16(frame+14+ihl+2)==53) return false;
        }
        if (family && !download && frame[12]==8 && !frame[13] && !memcmp(frame+30,&my_ap_ip,4))
            return rb29_local_frame(frame,len);
        return true;
    }
    if (cutoff || !rb28_permitted(rules,mac,backup)) return false;
    if (!policy_valid_mac(mac)) return !guest && !family;
    static policy_priority_t traffic;
    static policy_bucket_t guests[2];
    bool priority;
    uint32_t rate = rb27_background_rate(mac,&priority);
    if (rules->background) {
        priority=priority || rb28_priority(rules,frame,len,download);
        if (!rate || rules->background<rate) rate=rules->background;
    }
    uint64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&packet_lock);
    int i = find_slot(mac, count);
    policy_bucket_t next=guests[download];
    rb29_ticket_t ticket;
    bool allowed = (!family || rb29_prepare(&ticket,mac,download,p->tot_len,now_us)) &&
        policy_take(&next,guest,p->tot_len,now_us) &&
        policy_admit(i < 0 ? NULL : &slots[i],wall_clock,download,
                     p->tot_len,now_us,&traffic,rate,priority);
    if (allowed && family) rb29_commit(&ticket);
    if (allowed && guest) guests[download]=next;
    portEXIT_CRITICAL(&packet_lock);
    return allowed;
}

static policy_time_t local_clock(void)
{
    time_t now = time(NULL);
    struct tm tm;
    /* Match the clock readiness shown by router_status (2024-01-01 UTC). */
    if (now < 1704067200 || !localtime_r(&now, &tm)) return (policy_time_t){0};
    return (policy_time_t){
        .date = (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday,
        .minute = tm.tm_hour * 60 + tm.tm_min,
        .weekday = (tm.tm_wday + 6) % 7,
    };
}

/* A separate record per MAC keeps a checkpoint of one active client small. */
static esp_err_t save_record(unsigned index, const policy_record_t *record, bool checkpoint)
{
    char key[20];
    snprintf(key, sizeof(key), "policy1_%02u", index);
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    if (checkpoint) {
        /* A factory reset or restored configuration may precede esp_restart().
         * Do not recreate deleted rules or overwrite changed settings. */
        policy_record_t old;
        size_t size = sizeof(old);
        err = nvs_get_blob(nvs, key, &old, &size);
        if (err == ESP_OK && (size != sizeof(old) ||
                             memcmp(&old.rule, &record->rule, sizeof(old.rule))))
            err = ESP_ERR_INVALID_STATE;
    }
    if (err == ESP_OK) {
        err = record ? nvs_set_blob(nvs, key, record, sizeof(*record)) : nvs_erase_key(nvs, key);
        if (err == ESP_OK) err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

static void save_dirty(bool all)
{
    for (unsigned i = 0; i < POLICY_COUNT; ++i) {
        policy_slot_t *slot = &slots[i];
        policy_record_t snapshot;
        portENTER_CRITICAL(&packet_lock);
        bool save = slot->dirty && (all || slot->urgent);
        if (save) {
            snapshot = slot->record;
            /* Traffic during a write will set dirty again. */
            slot->dirty = slot->urgent = false;
        }
        portEXIT_CRITICAL(&packet_lock);
        if (!save) continue;
        esp_err_t err = save_record(i, &snapshot, true);
        if (err != ESP_OK) {
            portENTER_CRITICAL(&packet_lock);
            slot->dirty = true;
            portEXIT_CRITICAL(&packet_lock);
            ESP_LOGW(TAG, "Usage checkpoint %u failed: %s", i, esp_err_to_name(err));
        }
    }
}

static void save_on_restart(void)
{
    if (xSemaphoreTake(mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        save_dirty(true);
        rb29_family_checkpoint();
        xSemaphoreGive(mutex);
    }
}

void client_policy_tick(void)
{
    if (!mutex) return;
    xSemaphoreTake(mutex, portMAX_DELAY);
    policy_time_t now = local_clock();
    portENTER_CRITICAL(&packet_lock);
    wall_clock = now;
    for (int i = 0; i < POLICY_COUNT; ++i) {
        if (policy_valid_mac(slots[i].record.rule.mac)) policy_rollover(&slots[i], now.date);
    }
    portEXIT_CRITICAL(&packet_lock);
    int64_t us = esp_timer_get_time();
    bool due = us - last_checkpoint >= CHECKPOINT_US;
    if (due) last_checkpoint = us;
    save_dirty(due);
    xSemaphoreGive(mutex);
    rb29_family_tick(now,due);
    rb28_rules_tick(now);
}

static bool valid_record(const policy_record_t *p)
{
    const policy_rule_t *r = &p->rule;
    return policy_valid_mac(r->mac) && find_slot(r->mac, POLICY_COUNT) < 0 &&
           r->up <= POLICY_MAX_RATE && r->down <= POLICY_MAX_RATE &&
           r->daily <= INT32_MAX && r->monthly <= INT32_MAX &&
           r->days <= 127 && r->start < 1440 && r->end < 1440 && r->blocked <= 1 &&
           p->undated_bytes <= p->day_bytes && p->day_bytes <= p->month_bytes &&
           p->month_bytes <= INT32_MAX * POLICY_MIB;
}

void client_policy_init(void)
{
    if (mutex) return;
    mutex = xSemaphoreCreateMutexStatic(&mutex_buffer);
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READONLY, &nvs);
    if (err == ESP_OK) {
        for (unsigned i = 0; i < POLICY_COUNT; ++i) {
            char key[20];
            snprintf(key, sizeof(key), "policy1_%02u", i);
            policy_record_t record;
            size_t size = sizeof(record);
            err = nvs_get_blob(nvs, key, &record, &size);
            if (err == ESP_ERR_NVS_NOT_FOUND) continue;
            if (err != ESP_OK || size != sizeof(record) || !valid_record(&record)) {
                ESP_LOGW(TAG, "Invalid policy record %u", i);
                continue;
            }
            slots[i].record = record;
        }
        nvs_close(nvs);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGE(TAG, "Reading policies failed: %s", esp_err_to_name(err));
    }
    rb27_family_init();
    client_policy_tick();
    refresh_slot_limit();
    if (esp_register_shutdown_handler(save_on_restart) != ESP_OK)
        ESP_LOGW(TAG, "Restart checkpoint unavailable");
}

static bool read_number(const cJSON *obj, const char *name, uint32_t max, uint32_t *value)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!item) return true;
    if (!cJSON_IsNumber(item) || item->valuedouble != item->valueint ||
        item->valueint < 0 || (uint32_t)item->valueint > max) return false;
    *value = item->valueint;
    return true;
}

static bool update_rule(policy_rule_t *r, const cJSON *obj)
{
    uint32_t days = r->days, start = r->start, end = r->end;
    const cJSON *blocked = cJSON_GetObjectItemCaseSensitive(obj, "blocked");
    if (blocked && !cJSON_IsBool(blocked)) return false;
    if (!read_number(obj, "down", POLICY_MAX_RATE, &r->down) ||
        !read_number(obj, "up", POLICY_MAX_RATE, &r->up) ||
        !read_number(obj, "daily", INT32_MAX, &r->daily) ||
        !read_number(obj, "monthly", INT32_MAX, &r->monthly) ||
        !read_number(obj, "days", 127, &days) ||
        !read_number(obj, "start", 1439, &start) ||
        !read_number(obj, "end", 1439, &end)) return false;
    r->days = days;
    r->start = start;
    r->end = end;
    if (blocked) r->blocked = cJSON_IsTrue(blocked);
    return true;
}

esp_err_t client_policy_set(const cJSON *obj)
{
    if (!mutex) return ESP_ERR_INVALID_STATE;
    if (!cJSON_IsObject(obj)) return ESP_ERR_INVALID_ARG;
    uint8_t mac[6];
    const cJSON *addr = cJSON_GetObjectItemCaseSensitive(obj, "mac");
    const cJSON *remove = cJSON_GetObjectItemCaseSensitive(obj, "remove");
    if (!policy_parse_mac(cJSON_GetStringValue(addr), mac) ||
        (remove && !cJSON_IsBool(remove))) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(mutex, portMAX_DELAY);
    int i = find_slot(mac, POLICY_COUNT);
    bool erase = cJSON_IsTrue(remove);
    if (i < 0 && !erase) i = find_slot((const uint8_t[6]){0}, POLICY_COUNT);
    if (i < 0) {
        xSemaphoreGive(mutex);
        return erase ? ESP_OK : ESP_ERR_NO_MEM;
    }
    policy_slot_t *slot = &slots[i];
    portENTER_CRITICAL(&packet_lock);
    policy_record_t next = slot->record;
    portEXIT_CRITICAL(&packet_lock);
    if (!policy_valid_mac(next.rule.mac)) next.date = wall_clock.date;
    memcpy(next.rule.mac, mac, 6);
    if (!erase && !update_rule(&next.rule, obj)) {
        xSemaphoreGive(mutex);
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = save_record(i, erase ? NULL : &next, false);
    if (err == ESP_OK) {
        portENTER_CRITICAL(&packet_lock);
        if (erase) {
            *slot = (policy_slot_t){0};
        } else {
            /* Preserve bytes accepted while NVS was busy and unchanged buckets. */
            if (slot->record.rule.down != next.rule.down) slot->down = (policy_bucket_t){0};
            if (slot->record.rule.up != next.rule.up) slot->up = (policy_bucket_t){0};
            slot->record.rule = next.rule;
            slot->record.date = next.date;
            if (slot->record.day_bytes == next.day_bytes)
                slot->dirty = slot->urgent = false;
        }
        refresh_slot_limit();
        portEXIT_CRITICAL(&packet_lock);
    }
    xSemaphoreGive(mutex);
    return err;
}

// Snapshot rules without spending tokens, bytes or active minutes. Report
// the first blocking rule before softer limits such as speed and DNS.
static const char *restriction(const uint8_t mac[6],const policy_time_t *preview,const char *family)
{
    if (atomic_load(&rb28_paused)) return "paused";
    bool mobile=rb27_mobile_only();
    if (rb27_mobile_blocked() && (mobile || !ap_connect)) return "mobile";
    bool reserve=atomic_load(&rb30_reserving) && mobile;
    bool backup=rb28_settings.backup_only && router_profile.backup && (mobile || !ap_connect);
    if (!rb28_permitted(&rb28_settings,mac,reserve || backup)) return reserve?"reserve":"backup";
    uint64_t now=esp_timer_get_time();
    rb29_policy_enter();
    int i=find_slot(mac,atomic_load(&slot_limit));
    policy_record_t p=i<0 ? (policy_record_t){0} : slots[i].record;
    policy_time_t when=preview ? *preview : wall_clock;
    if (!preview) family=rb30_family_reason(mac,now);
    rb29_policy_exit();
    // Only matching daily/monthly balances are known. A preview never
    // modifies the live rules or estimates traffic between now and then.
    if (preview && p.date!=when.date) {
        p.day_bytes=0;
        if (p.date/100!=when.date/100) p.month_bytes=0;
    }
    if (p.rule.blocked) return "block";
    if (!policy_in_window(&p.rule,when)) return when.date?"hours":"clock";
    if (p.rule.daily && p.day_bytes>=p.rule.daily*POLICY_MIB) return "daily";
    if (p.rule.monthly && p.month_bytes>=p.rule.monthly*POLICY_MIB) return "monthly";
    if (family && strcmp(family,"dns") && strcmp(family,"groupSpeed")) return family;
    if (policy_over_quota(&p,1536)) return "dataLow";
    if (p.rule.down || p.rule.up) return "speed";
    return family ? family : "none";
}

const char *rb30_restriction(const uint8_t mac[6])
{
    return restriction(mac,NULL,NULL);
}

const char *rb31_preview_reason(const uint8_t mac[6],policy_time_t when,const char *family)
{
    return restriction(mac,&when,family);
}

static bool append_record(cJSON *list, const policy_record_t *p)
{
    const policy_rule_t *r = &p->rule;
    char mac[18];
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
             r->mac[0], r->mac[1], r->mac[2], r->mac[3], r->mac[4], r->mac[5]);
    cJSON *obj = cJSON_CreateObject();
    if (!obj || !cJSON_AddItemToArray(list, obj)) {
        cJSON_Delete(obj);
        return false;
    }
    return cJSON_AddStringToObject(obj, "mac", mac) &&
           cJSON_AddStringToObject(obj, "reason", rb30_restriction(r->mac)) &&
           cJSON_AddNumberToObject(obj, "down", r->down) &&
           cJSON_AddNumberToObject(obj, "up", r->up) &&
           cJSON_AddNumberToObject(obj, "daily", r->daily) &&
           cJSON_AddNumberToObject(obj, "monthly", r->monthly) &&
           cJSON_AddNumberToObject(obj, "dayBytes", p->day_bytes) &&
           cJSON_AddNumberToObject(obj, "monthBytes", p->month_bytes) &&
           cJSON_AddNumberToObject(obj, "days", r->days) &&
           cJSON_AddNumberToObject(obj, "start", r->start) &&
           cJSON_AddNumberToObject(obj, "end", r->end) &&
           cJSON_AddBoolToObject(obj, "blocked", r->blocked);
}

cJSON *client_policy_list(void)
{
    cJSON *list = cJSON_CreateArray();
    if (!list || !mutex) return list;
    xSemaphoreTake(mutex, portMAX_DELAY);
    for (int i = 0; i < POLICY_COUNT; ++i) {
        portENTER_CRITICAL(&packet_lock);
        policy_record_t p = slots[i].record;
        portEXIT_CRITICAL(&packet_lock);
        if (policy_valid_mac(p.rule.mac) && !append_record(list, &p)) {
            cJSON_Delete(list);
            list = NULL;
            break;
        }
    }
    xSemaphoreGive(mutex);
    return list;
}
