#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include "recovery.h"
#include "cJSON.h"
#include <errno.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_crc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "ota_trial.h"
#include "router_config.h"

#define TRIAL_US (180LL * 1000000)
#define RECOVERY_NS "rb_recovery"
#ifndef RECOVERY_PATH
#define RECOVERY_PATH "/data/RBTRIAL.BIN"
#endif
#ifndef OTA_BACKUP_A
#define OTA_BACKUP_A "/data/RBOTA0.BIN"
#define OTA_BACKUP_B "/data/RBOTA1.BIN"
#endif
#define OTA_MARKER "ota_backup"
// Even escaped control characters need at most six bytes per byte in NVS.
#define MAX_JSON (6 * 65536)
static const char *TAG = "recovery";

// NVS stores strings terminated by NUL. cJSON would silently truncate an
// escaped NUL. Bound nesting before invoking its recursive parser on the MCU.
cJSON *recovery_parse_json(const char *json)
{
    unsigned depth = 0;
    bool quoted = false;
    for (const char *p = json; *p; ++p) {
        if (quoted && *p == '\\') {
            if (!*++p || !strncmp(p, "u0000", 5)) return NULL;
        } else if (*p == '"') {
            quoted = !quoted;
        } else if (!quoted && (*p == '[' || *p == '{')) {
            if (++depth > 2) return NULL;
        } else if (!quoted && (*p == ']' || *p == '}')) {
            if (!depth) return NULL;
            --depth;
        }
    }
    return cJSON_ParseWithOpts(json, NULL, true);
}

static bool sensitive(const char *key, nvs_type_t type)
{
    // Treat all opaque blobs as sensitive, including router_v1 (WAN and guest
    // credentials) and rb_options (Telegram token and chat).
    return type == NVS_TYPE_BLOB || !strcmp(key, "router_v1") || !strcmp(key, "rb_options") ||
           !strcmp(key, "passwd") || !strcmp(key, "ap_passwd") ||
           !strcmp(key, "vpn_privkey") || !strcmp(key, "vpn_psk") ||
           !strcmp(key, "web_password") || !strcmp(key, "mqtt_pass");
}

static cJSON *read_value(nvs_handle_t h, const char *key, nvs_type_t type)
{
    switch (type) {
#define READ_NUMBER(tag, suffix, ctype) case NVS_TYPE_##tag: { \
    ctype value; \
    return nvs_get_##suffix(h, key, &value) == ESP_OK ? cJSON_CreateNumber(value) : NULL; \
}
        READ_NUMBER(U8, u8, uint8_t)
        READ_NUMBER(I8, i8, int8_t)
        READ_NUMBER(U16, u16, uint16_t)
        READ_NUMBER(I16, i16, int16_t)
        READ_NUMBER(U32, u32, uint32_t)
        READ_NUMBER(I32, i32, int32_t)
#undef READ_NUMBER
        // Preserve all 64 bits even if the JSON reader uses IEEE doubles.
        case NVS_TYPE_I64:
        case NVS_TYPE_U64: {
            char text[24];
            if (type == NVS_TYPE_I64) {
                int64_t value;
                if (nvs_get_i64(h, key, &value) != ESP_OK) return NULL;
                snprintf(text, sizeof(text), "%" PRId64, value);
            } else {
                uint64_t value;
                if (nvs_get_u64(h, key, &value) != ESP_OK) return NULL;
                snprintf(text, sizeof(text), "%" PRIu64, value);
            }
            return cJSON_CreateString(text);
        }
        case NVS_TYPE_STR:
        case NVS_TYPE_BLOB: {
            size_t n = 0;
            bool blob = type == NVS_TYPE_BLOB;
            esp_err_t err = blob ? nvs_get_blob(h, key, NULL, &n) : nvs_get_str(h, key, NULL, &n);
            if (err != ESP_OK || n > 65536 || (!blob && !n)) return NULL;
            char *data = malloc(blob ? n * 2 + 1 : n);
            if (!data) return NULL;
            if (blob) {
                err = nvs_get_blob(h, key, data, &n);
                if (err == ESP_OK) {
                    static const char hex[] = "0123456789abcdef";
                    data[2 * n] = 0;
                    while (n) {
                        uint8_t byte = data[--n];
                        data[2 * n] = hex[byte >> 4];
                        data[2 * n + 1] = hex[byte & 15];
                    }
                }
            } else {
                err = nvs_get_str(h, key, data, &n);
            }
            cJSON *value = err == ESP_OK ? cJSON_CreateString(data) : NULL;
            free(data);
            return value;
        }
        default: return NULL;
    }
}

char *recovery_export(bool full)
{
    cJSON *array = cJSON_CreateArray();
    if (!array) return NULL;
    nvs_handle_t h;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_OK) {
        nvs_iterator_t it = NULL;
        err = nvs_entry_find_in_handle(h, NVS_TYPE_ANY, &it);
        while (err == ESP_OK) {
            nvs_entry_info_t info;
            err = nvs_entry_info(it, &info);
            if (err != ESP_OK) break;
            if (full || !sensitive(info.key, info.type)) {
                cJSON *entry = cJSON_CreateObject();
                if (!entry || !cJSON_AddItemToArray(array, entry)) {
                    cJSON_Delete(entry);
                    err = ESP_ERR_NO_MEM;
                    break;
                }
                cJSON *value = read_value(h, info.key, info.type);
                if (!value || !cJSON_AddStringToObject(entry, "key", info.key) ||
                    !cJSON_AddNumberToObject(entry, "type", info.type) ||
                    !cJSON_AddItemToObject(entry, "val", value)) {
                    cJSON_Delete(value);
                    err = ESP_FAIL;
                    break;
                }
            }
            err = nvs_entry_next(&it);
        }
        nvs_release_iterator(it);
        nvs_close(h);
    }
    // No namespace yet is normal for a fresh device. An empty snapshot must
    // still be able to undo a failed first-run wizard.
    char *json = err == ESP_ERR_NVS_NOT_FOUND ? cJSON_PrintUnformatted(array) : NULL;
    cJSON_Delete(array);
    return json;
}

// Validate the entire array before opening the target for writing. Check every
// field and key exactly once, including entries near the end of large uploads.
static bool valid_entry(const cJSON *entry, bool full)
{
    const char *key = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "key"));
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(entry, "type");
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(entry, "val");
    if (!cJSON_IsObject(entry) || cJSON_GetArraySize(entry) != 3 || !key || !*key ||
        strlen(key) >= NVS_KEY_NAME_MAX_SIZE || !cJSON_IsNumber(t) ||
        t->valueint < 0 || t->valueint > UINT8_MAX || t->valuedouble != t->valueint ||
        !value || (!full && sensitive(key, t->valueint))) return false;
    const char *s = cJSON_GetStringValue(value);
    double n = value->valuedouble;
    switch (t->valueint) {
        case NVS_TYPE_STR: return s && strlen(s) < 4000;
        case NVS_TYPE_BLOB: {
            if (!s) return false;
            size_t len = strlen(s);
            return len <= 2 * 65536 && !(len % 2) && strspn(s, "0123456789abcdefABCDEF") == len;
        }
        case NVS_TYPE_I64:
        case NVS_TYPE_U64: {
            if (!s || !*s || strlen(s) > 20) return false;
            const char *digits = s + (*s == '-' && t->valueint == NVS_TYPE_I64);
            if (!*digits || digits[strspn(digits, "0123456789")]) return false;
            char *end;
            errno = 0;
            if (t->valueint == NVS_TYPE_I64) strtoll(s, &end, 10);
            else strtoull(s, &end, 10);
            return !errno && !*end && end != s;
        }
        default: break;
    }
    if (!cJSON_IsNumber(value) || !(n >= INT32_MIN && n <= UINT32_MAX) || (int64_t)n != n)
        return false;
    switch (t->valueint) {
        case NVS_TYPE_U8:  return n >= 0 && n <= UINT8_MAX;
        case NVS_TYPE_I8:  return n >= INT8_MIN && n <= INT8_MAX;
        case NVS_TYPE_U16: return n >= 0 && n <= UINT16_MAX;
        case NVS_TYPE_I16: return n >= INT16_MIN && n <= INT16_MAX;
        case NVS_TYPE_U32: return n >= 0;
        case NVS_TYPE_I32: return n <= INT32_MAX;
        default: return false;
    }
}

static const char *entry_key(const cJSON *entry)
{
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "key"));
}

static cJSON *parse_settings(const char *json, bool full, bool snapshot)
{
    if (strlen(json) > MAX_JSON) return NULL;
    cJSON *array = recovery_parse_json(json);
    if (!cJSON_IsArray(array) || (!snapshot && !array->child) || cJSON_GetArraySize(array) > 2048)
        goto invalid;
    cJSON *entry;
    cJSON_ArrayForEach(entry, array) {
        if (!valid_entry(entry, full)) goto invalid;
        const char *key = entry_key(entry);
        for (const cJSON *p = array->child; p != entry; p = p->next)
            if (!strcmp(entry_key(p), key)) goto invalid;
    }
    return array;
invalid:
    cJSON_Delete(array);
    return NULL;
}

static unsigned hex_digit(unsigned char c)
{
    return c <= '9' ? c - '0' : (c | 32) - 'a' + 10;
}

static esp_err_t write_entry(nvs_handle_t h, const cJSON *entry)
{
    const char *key = entry_key(entry);
    cJSON *v = cJSON_GetObjectItemCaseSensitive(entry, "val");
    switch (cJSON_GetObjectItemCaseSensitive(entry, "type")->valueint) {
        case NVS_TYPE_U8:  return nvs_set_u8(h, key, v->valueint);
        case NVS_TYPE_I8:  return nvs_set_i8(h, key, v->valueint);
        case NVS_TYPE_U16: return nvs_set_u16(h, key, v->valueint);
        case NVS_TYPE_I16: return nvs_set_i16(h, key, v->valueint);
        case NVS_TYPE_U32: return nvs_set_u32(h, key, (uint32_t)v->valuedouble);
        case NVS_TYPE_I32: return nvs_set_i32(h, key, v->valueint);
        case NVS_TYPE_U64: return nvs_set_u64(h, key, strtoull(v->valuestring, NULL, 10));
        case NVS_TYPE_I64: return nvs_set_i64(h, key, strtoll(v->valuestring, NULL, 10));
        case NVS_TYPE_STR: return nvs_set_str(h, key, v->valuestring);
        case NVS_TYPE_BLOB: {
            // The parsed tree is consumed only once. Decode the validated hex in place.
            char *s = v->valuestring;
            size_t len = strlen(s) / 2;
            for (size_t i = 0; i < len; ++i)
                s[i] = hex_digit(s[2 * i]) * 16 + hex_digit(s[2 * i + 1]);
            return nvs_set_blob(h, key, s, len);
        }
        default: return ESP_ERR_INVALID_ARG;
    }
}

static esp_err_t apply_settings(cJSON *array, bool replace)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    if (replace) err = nvs_erase_all(h);
    cJSON *entry;
    cJSON_ArrayForEach(entry, array) {
        if (err != ESP_OK) break;
        err = write_entry(h, entry);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

// The snapshot can be larger than all the free space remaining in the 64 KiB
// NVS partition. Keep its bytes on the existing FAT volume and a single atomic
// marker in a separate NVS namespace. The low 32 bits bind it to that file.
#define RESTORE (UINT64_C(1) << 32)
#define TRY_ONCE (UINT64_C(2) << 32)
enum phase { IDLE, WRITING, REBOOTING, TESTING, CONFIRMING, RECOVERING };
static _Atomic enum phase phase;
static uint32_t checksum;
static int64_t deadline;
static esp_timer_handle_t timer;
static bool reverted;

static esp_err_t read_marker(const char *key, uint64_t *value)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(RECOVERY_NS, NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    err = nvs_get_u64(h, key, value);
    nvs_close(h);
    return err;
}

bool recovery_allow_format(void)
{
    uint64_t value;
    return read_marker("marker", &value) == ESP_ERR_NVS_NOT_FOUND &&
           read_marker(OTA_MARKER, &value) == ESP_ERR_NVS_NOT_FOUND;
}

static esp_err_t write_marker(const char *key, uint64_t value)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(RECOVERY_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    if (value) {
        err = nvs_set_u64(h, key, value);
    } else {
        err = nvs_erase_key(h, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static esp_err_t mark(uint64_t action)
{
    esp_err_t err = write_marker("marker", action ? action | checksum : 0);
    if (err == ESP_OK && !action) {
        unlink(RECOVERY_PATH);
        phase = IDLE;
    }
    return err;
}

void recovery_reset(void)
{
    unlink(OTA_BACKUP_A);
    unlink(OTA_BACKUP_B);
    if (write_marker(OTA_MARKER, 0) != ESP_OK) ESP_LOGE(TAG, "Cannot clear OTA backup marker");
    if (mark(0) != ESP_OK) ESP_LOGE(TAG, "Cannot cancel settings recovery");
}

static cJSON *read_snapshot(const char *path, uint32_t crc)
{
    struct stat st;
    if (stat(path, &st) || st.st_size < 2 || st.st_size > MAX_JSON) return NULL;
    size_t len = st.st_size;
    char *json = malloc(len + 1);
    if (!json) return NULL;
    FILE *file = fopen(path, "rb");
    cJSON *array = NULL;
    if (file) {
        bool ok = fread(json, 1, len, file) == len;
        fclose(file);
        json[len] = 0;
        if (ok && crc == esp_crc32_le(0, (uint8_t *)json, len))
            array = parse_settings(json, true, true);
    }
    free(json);
    return array;
}

static esp_err_t write_snapshot(const char *path, uint32_t *crc)
{
    char *json = recovery_export(true);
    if (!json) return ESP_FAIL;
    size_t len = strlen(json);
    *crc = esp_crc32_le(0, (uint8_t *)json, len);
    FILE *file = fopen(path, "wb");
    bool ok = file && fwrite(json, 1, len, file) == len &&
              !fflush(file) && !fsync(fileno(file));
    if (file && fclose(file)) ok = false;
    free(json);
    // Verify the entire round trip before allowing any changes to live NVS.
    cJSON *copy = ok ? read_snapshot(path, *crc) : NULL;
    if (!copy) return ESP_FAIL;
    cJSON_Delete(copy);
    return ESP_OK;
}

static esp_err_t restore(void)
{
    phase = RECOVERING;
    cJSON *array = read_snapshot(RECOVERY_PATH, checksum);
    esp_err_t err = array ? apply_settings(array, true) : ESP_FAIL;
    cJSON_Delete(array);
    if (err == ESP_OK) err = mark(0);
    if (err != ESP_OK) {
        // Never replace or delete the last known-good snapshot on an I/O
        // failure. The next boot retries from the start.
        ESP_LOGE(TAG, "Settings recovery failed (%d), retaining snapshot", err);
    }
    return err;
}

esp_err_t recovery_begin(void)
{
    if (phase != IDLE || ota_trial_pending()) return ESP_ERR_INVALID_STATE;
    phase = WRITING;
    esp_err_t err = write_snapshot(RECOVERY_PATH, &checksum);
    if (err == ESP_OK) err = mark(RESTORE);
    if (err != ESP_OK) {
        uint64_t marker;
        if (read_marker("marker", &marker) == ESP_ERR_NVS_NOT_FOUND) {
            unlink(RECOVERY_PATH);
            phase = IDLE;
        } else {
            phase = RECOVERING;
        }
    }
    return err;
}

esp_err_t recovery_finish(esp_err_t result)
{
    if (phase != WRITING) return ESP_ERR_INVALID_STATE;
    if (result == ESP_OK) result = mark(TRY_ONCE);
    if (result == ESP_OK) {
        phase = REBOOTING;
    } else if (restore() != ESP_OK) {
        // Retry before services start. Do not continue serving a partially
        // written configuration that might lack the admin password.
        esp_restart();
    }
    return result;
}

esp_err_t recovery_import(const char *json, bool full)
{
    cJSON *array = parse_settings(json, full, false);
    if (!array) return ESP_ERR_INVALID_ARG;
    esp_err_t err = recovery_begin();
    if (err == ESP_OK) err = recovery_finish(apply_settings(array, full));
    cJSON_Delete(array);
    return err;
}

// Alternate files. The atomic NVS marker switches only after sync, readback,
// CRC and full JSON validation. A power cut leaves the previous copy usable.
static const char *backup_path(uint64_t marker)
{
    switch (marker >> 32) {
        case 1: return OTA_BACKUP_A;
        case 2: return OTA_BACKUP_B;
        default: return NULL;
    }
}

esp_err_t recovery_backup_before_ota(void)
{
    if (recovery_pending() || ota_trial_pending()) return ESP_ERR_INVALID_STATE;
    uint64_t old = 0;
    esp_err_t err = read_marker(OTA_MARKER, &old);
    if (err != ESP_ERR_NVS_NOT_FOUND && (err != ESP_OK || !backup_path(old))) return ESP_FAIL;
    uint64_t slot = (old >> 32) == 1 ? 2 : 1;
    const char *path = backup_path(slot << 32);
    uint32_t crc;
    err = write_snapshot(path, &crc);
    if (err == ESP_OK) err = write_marker(OTA_MARKER, (slot << 32) | crc);
    if (err == ESP_OK && backup_path(old)) unlink(backup_path(old));
    return err;
}

bool recovery_has_ota_backup(void)
{
    uint64_t marker;
    return read_marker(OTA_MARKER, &marker) == ESP_OK && backup_path(marker);
}

esp_err_t recovery_restore_ota_backup(void)
{
    uint64_t marker;
    if (read_marker(OTA_MARKER, &marker) != ESP_OK || !backup_path(marker)) return ESP_FAIL;
    cJSON *array = read_snapshot(backup_path(marker), (uint32_t)marker);
    if (!array) return ESP_FAIL;
    esp_err_t err = recovery_begin();
    if (err == ESP_OK) err = recovery_finish(apply_settings(array, true));
    cJSON_Delete(array);
    return err;
}

static void trial_expired(void *arg)
{
    enum phase expected = TESTING;
    if (atomic_compare_exchange_strong(&phase, &expected, RECOVERING)) {
        // Restore early on the next boot, before any service can write NVS.
        esp_restart();
    }
}

esp_err_t recovery_boot(void)
{
    uint64_t marker;
    esp_err_t err = read_marker("marker", &marker);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        phase = IDLE;
        return ESP_OK;
    }
    phase = RECOVERING;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not read settings trial marker (%d)", err);
        return err;
    }
    checksum = (uint32_t)marker;
    // Consume the one boot *before* starting drivers. A crash, manual reset
    // or power loss now has exactly the same effect as a timeout.
    if (marker == (TRY_ONCE | checksum) && mark(RESTORE) == ESP_OK) {
        const esp_timer_create_args_t args = {.name="settings", .callback=trial_expired};
        deadline = esp_timer_get_time() + TRIAL_US;
        if (esp_timer_create(&args, &timer) == ESP_OK) {
            if (esp_timer_start_once(timer, TRIAL_US) == ESP_OK) {
                phase = TESTING;
                ESP_LOGI(TAG, "Settings require confirmation within 180 seconds");
                return ESP_OK;
            }
            esp_timer_delete(timer);
        }
    }
    err = restore();
    if (err == ESP_OK) {
        reverted = true;
        ESP_LOGW(TAG, "Restored previous settings");
    }
    return err;
}

bool recovery_pending(void)
{
    return phase != IDLE;
}

esp_err_t recovery_confirm(void)
{
    enum phase expected = TESTING;
    if (esp_timer_get_time() >= deadline ||
        !atomic_compare_exchange_strong(&phase, &expected, CONFIRMING))
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = mark(0);
    if (err == ESP_OK) {
        esp_timer_stop(timer);
        esp_timer_delete(timer);
    } else {
        phase = TESTING;
        // The callback may have returned during the flash write.
        if (esp_timer_get_time() >= deadline) trial_expired(NULL);
    }
    return err;
}

void recovery_status(cJSON *root)
{
    cJSON *trial = cJSON_AddObjectToObject(root, "trial");
    if (!trial) return;
    bool pending = phase == TESTING;
    int64_t left = pending ? deadline - esp_timer_get_time() : 0;
    cJSON_AddBoolToObject(trial, "pending", pending);
    cJSON_AddNumberToObject(trial, "remaining", left > 0 ? (left + 999999) / 1000000 : 0);
    cJSON_AddBoolToObject(trial, "reverted", reverted);
}
#endif
