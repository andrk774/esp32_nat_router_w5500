#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include "recovery.h"
#include "router_settings.h"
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
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#include "esp_random.h"
extern void xchacha20poly1305_encrypt(uint8_t *,const uint8_t *,size_t,const uint8_t *,size_t,const uint8_t *,const uint8_t *);
extern bool xchacha20poly1305_decrypt(uint8_t *,const uint8_t *,size_t,const uint8_t *,size_t,const uint8_t *,const uint8_t *);
extern void crypto_zero(void *,size_t);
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
#define FILE_MAGIC "RB28ENC1"
#define SEALED_HEADER 32u  // format identifier + random 192-bit XChaCha nonce
#define SEALED_EXTRA (SEALED_HEADER + 16u)
#define KEY_NAME "snapshot_key"
#ifndef MANUAL_DIR
#define MANUAL_DIR "/data"
#endif
static const char *const versions[3]={"copy1","copy2","copy3"};
// Even escaped control characters need at most six bytes per byte in NVS.
#define MAX_JSON (6 * 65536)
static const char *TAG = "recovery";

// NVS stores strings terminated by NUL. cJSON would silently truncate an
// escaped NUL. Bound nesting before invoking its recursive parser on the MCU.
static cJSON *parse_bounded(const char *json,unsigned limit)
{
    unsigned depth = 0;
    bool quoted = false;
    for (const char *p = json; *p; ++p) {
        if (quoted && *p == '\\') {
            if (!*++p || !strncmp(p, "u0000", 5)) return NULL;
        } else if (*p == '"') {
            quoted = !quoted;
        } else if (!quoted && (*p == '[' || *p == '{')) {
            if (++depth > limit) return NULL;
        } else if (!quoted && (*p == ']' || *p == '}')) {
            if (!depth) return NULL;
            --depth;
        }
    }
    return cJSON_ParseWithOpts(json, NULL, true);
}

cJSON *recovery_parse_json(const char *json)
{
    return parse_bounded(json,2);
}

// Tool payloads can contain a list of SIM plan objects.
cJSON *recovery_parse_action_json(const char *json)
{
    return parse_bounded(json,3);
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

// The same typed conversion feeds the live writer and the in-memory trial.
typedef struct { uint8_t *bytes; size_t length; } trial_value_t;
static esp_err_t trial_store(trial_value_t *v,const void *p,size_t n)
{
#ifdef ESP_PLATFORM
    v->bytes=heap_caps_malloc(n?n:1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    v->bytes=malloc(n?n:1);
#endif
    if (!v->bytes) return ESP_ERR_NO_MEM;
    v->length=n;
    if (n) memcpy(v->bytes,p,n);
    return ESP_OK;
}

static esp_err_t write_entry(nvs_handle_t h,const cJSON *entry,trial_value_t *trial)
{
    const char *key=entry_key(entry);
    cJSON *v=cJSON_GetObjectItemCaseSensitive(entry,"val");
    switch (cJSON_GetObjectItemCaseSensitive(entry,"type")->valueint) {
#define SCALAR(tag, suffix, type, expr) case NVS_TYPE_##tag: { \
        type value=(expr); \
        return trial ? trial_store(trial,&value,sizeof(value)) : nvs_set_##suffix(h,key,value); }
        SCALAR(U8,u8,uint8_t,v->valueint)
        SCALAR(I8,i8,int8_t,v->valueint)
        SCALAR(U16,u16,uint16_t,v->valueint)
        SCALAR(I16,i16,int16_t,v->valueint)
        SCALAR(U32,u32,uint32_t,v->valuedouble)
        SCALAR(I32,i32,int32_t,v->valueint)
        SCALAR(U64,u64,uint64_t,strtoull(v->valuestring,NULL,10))
        SCALAR(I64,i64,int64_t,strtoll(v->valuestring,NULL,10))
#undef SCALAR
        case NVS_TYPE_STR:
            return trial ? trial_store(trial,v->valuestring,strlen(v->valuestring)+1) :
                nvs_set_str(h,key,v->valuestring);
        case NVS_TYPE_BLOB: {
            char *s=v->valuestring;
            size_t len=strlen(s)/2;
            for (size_t i=0;i<len;i++) s[i]=hex_digit(s[2*i])*16+hex_digit(s[2*i+1]);
            return trial ? trial_store(trial,s,len) : nvs_set_blob(h,key,s,len);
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
        err = write_entry(h,entry,NULL);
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
    for (int i=0;i<3;i++)
        if (read_marker(versions[i],&value)!=ESP_ERR_NVS_NOT_FOUND) return false;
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

static void version_path(char *path, size_t n, unsigned i, unsigned slot)
{
    snprintf(path,n,"%s/RBVER%u%u.BIN",MANUAL_DIR,i,slot);
}

void recovery_reset(void)
{
    for (int i=0;i<3;i++) {
        for (int slot=1;slot<=2;slot++) {
            char path[144];
            version_path(path,sizeof(path),i,slot);
            unlink(path);
        }
        write_marker(versions[i],0);
    }
    nvs_handle_t handle;
    if (nvs_open(RECOVERY_NS,NVS_READWRITE,&handle)==ESP_OK) {
        if (nvs_erase_key(handle,KEY_NAME)==ESP_OK) nvs_commit(handle);
        nvs_close(handle);
    }
    unlink(OTA_BACKUP_A);
    unlink(OTA_BACKUP_B);
    if (write_marker(OTA_MARKER, 0) != ESP_OK) ESP_LOGE(TAG, "Cannot clear OTA backup marker");
    if (mark(0) != ESP_OK) ESP_LOGE(TAG, "Cannot cancel settings recovery");
}

// The device key lives outside the exported settings. Never replace a key
// that could not be read, or create one in response to a failed restore.
static bool snapshot_key(uint8_t key[32],bool create)
{
    nvs_handle_t h;
    if (nvs_open(RECOVERY_NS,create ? NVS_READWRITE : NVS_READONLY,&h)!=ESP_OK) return false;
    size_t n=32;
    esp_err_t err=nvs_get_blob(h,KEY_NAME,key,&n);
    if (create && err==ESP_ERR_NVS_NOT_FOUND) {
        esp_fill_random(key,32);
        err=nvs_set_blob(h,KEY_NAME,key,32);
        if (err==ESP_OK) err=nvs_commit(h);
        n=32;
    }
    nvs_close(h);
    return err==ESP_OK && n==32;
}

static cJSON *read_snapshot(const char *path, uint32_t crc, bool legacy)
{
    struct stat st;
    if (stat(path,&st) || st.st_size<2 || st.st_size>MAX_JSON+SEALED_EXTRA) return NULL;
    size_t len=st.st_size;
    uint8_t *file=malloc(len+1), key[32]={0};
    if (!file) return NULL;
    FILE *stream=fopen(path,"rb");
    bool ok=stream && fread(file,1,len,stream)==len;
    if (stream) fclose(stream);
    ok=ok && crc==esp_crc32_le(0,file,len);
    char *json=NULL;
    size_t size=0;
    if (ok && len>=SEALED_EXTRA+2 && !memcmp(file,FILE_MAGIC,8)) {
        size=len-SEALED_EXTRA;
        if (snapshot_key(key,false)) {
            json=malloc(size+1);
            ok=json && xchacha20poly1305_decrypt((uint8_t*)json,file+SEALED_HEADER,len-SEALED_HEADER,
                (const uint8_t*)path,strlen(path),file+8,key);
        }
    } else if (ok && legacy && len<=MAX_JSON && file[0]=='[') {
        // Read old 2.7 snapshots only when their existing CRC matches.
        json=(char *)file;
        size=len;
        file=NULL;
    }
    crypto_zero(key,sizeof(key));
    cJSON *array=NULL;
    if (json) {
        json[size]=0;
        if (ok && !memchr(json,0,size)) array=parse_settings(json,true,true);
        crypto_zero(json,size);
        free(json);
    }
    free(file);
    return array;
}

// Takes ownership of the exported JSON, including on failure.
static esp_err_t seal_snapshot(const char *path, uint32_t *crc, char *json)
{
    if (!json) return ESP_FAIL;
    size_t size=strlen(json),len=size+SEALED_EXTRA;
    uint8_t key[32]={0};
    uint8_t *data=size<=MAX_JSON ? malloc(len) : NULL;
    bool ok=data && snapshot_key(key,true);
    if (ok) {
        memcpy(data,FILE_MAGIC,8);
        esp_fill_random(data+8,24);
        xchacha20poly1305_encrypt(data+SEALED_HEADER,(const uint8_t *)json,size,
            (const uint8_t*)path,strlen(path),data+8,key);
        *crc=esp_crc32_le(0,data,len);
        FILE *file=fopen(path,"wb");
        ok=file && fwrite(data,1,len,file)==len && !fflush(file) && !fsync(fileno(file));
        if (file && fclose(file)) ok=false;
    }
    crypto_zero(key,sizeof(key));
    crypto_zero(json,size);
    free(data);
    free(json);
    cJSON *copy=ok ? read_snapshot(path,*crc,false) : NULL;
    if (!copy) return ESP_FAIL;
    cJSON_Delete(copy);
    return ESP_OK;
}

bool rb29_settings_valid(void)
{
    char *json=recovery_export(true);
    if (!json) return false;
    cJSON *array=parse_settings(json,true,true);
    crypto_zero(json,strlen(json));
    free(json);
    bool valid=array!=NULL;
    cJSON *entry;
    cJSON_ArrayForEach(entry,array) {
        if (!strcmp(entry_key(entry),"ap_ip")) {
            const char *ip=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry,"val"));
            if (!ip || !valid_ap_ipv4(ip)) valid=false;
        }
    }
    cJSON_Delete(array);
    return valid;
}

static esp_err_t write_snapshot(const char *path, uint32_t *crc)
{
    return seal_snapshot(path,crc,recovery_export(true));
}

static esp_err_t restore(void)
{
    phase = RECOVERING;
    cJSON *array = read_snapshot(RECOVERY_PATH, checksum, true);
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

// Upgrade a 2.7 restore point after the new firmware is confirmed. Keep
// the old file and marker intact until the replacement passes readback.
// Never substitute current settings for those saved by the previous image.
esp_err_t recovery_migrate_ota(void)
{
    if (recovery_pending() || ota_trial_pending()) return ESP_ERR_INVALID_STATE;
    uint64_t old;
    esp_err_t err=read_marker(OTA_MARKER,&old);
    if (err==ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err!=ESP_OK || !backup_path(old)) return ESP_FAIL;
    const char *source=backup_path(old);
    FILE *fp=fopen(source,"rb");
    if (!fp) return ESP_FAIL;
    int magic=fgetc(fp);
    fclose(fp);
    if (magic==FILE_MAGIC[0]) return ESP_OK;
    if (magic!='[') return ESP_FAIL;
    cJSON *array=read_snapshot(source,(uint32_t)old,true);
    if (!array) return ESP_FAIL;
    char *json=cJSON_PrintUnformatted(array);
    cJSON_Delete(array);
    uint64_t target=((old>>32)==1 ? UINT64_C(2) : UINT64_C(1))<<32;
    uint32_t crc;
    err=seal_snapshot(backup_path(target),&crc,json);
    if (err==ESP_OK) err=write_marker(OTA_MARKER,target|crc);
    if (err==ESP_OK && unlink(source)) err=ESP_FAIL;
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
    cJSON *array = read_snapshot(backup_path(marker), (uint32_t)marker, true);
    if (!array) return ESP_FAIL;
    esp_err_t err = recovery_begin();
    if (err == ESP_OK) err = recovery_finish(apply_settings(array, true));
    cJSON_Delete(array);
    return err;
}

// Three independent restore points. The marker selects one of two files
// so a failed replacement leaves the previously committed version intact.
bool recovery_has_version(unsigned i)
{
    uint64_t marker;
    return i<3 && read_marker(versions[i],&marker)==ESP_OK && backup_path(marker);
}

esp_err_t recovery_version(unsigned i, bool load)
{
    if (i>=3) return ESP_ERR_INVALID_ARG;
    if (recovery_pending() || ota_trial_pending()) return ESP_ERR_INVALID_STATE;
    char path[144];
    uint64_t previous=0;
    esp_err_t err=read_marker(versions[i],&previous);
    if (err==ESP_OK && !backup_path(previous)) return ESP_FAIL;
    if (err!=ESP_OK && (load || err!=ESP_ERR_NVS_NOT_FOUND)) return ESP_FAIL;
    unsigned slot=(unsigned)(previous>>32);
    if (load) {
        version_path(path,sizeof(path),i,slot);
        cJSON *array=read_snapshot(path,(uint32_t)previous,false);
        if (!array) return ESP_FAIL;
        err=recovery_begin();
        if (err==ESP_OK) err=recovery_finish(apply_settings(array,true));
        cJSON_Delete(array);
        return err;
    }
    unsigned next=slot==1 ? 2 : 1;
    version_path(path,sizeof(path),i,next);
    uint32_t crc;
    err=write_snapshot(path,&crc);
    if (err==ESP_OK) err=write_marker(versions[i],((uint64_t)next<<32)|crc);
    if (err==ESP_OK && slot) {
        version_path(path,sizeof(path),i,slot);
        unlink(path);
    }
    return err;
}

// The allowlist is shared by preview, manual edits and scheduled application.
// Zero is the boot default for each field, including absent keys. Never return
// strings or opaque records, even when imported under a familiar key.
static const struct {
    const char *key;
    uint16_t min_nonzero, max;
} editable[RECOVERY_FIELDS] = {
    {"ap_channel",1,13}, {"ap_hidden",1,1}, {"sta_ttl",1,255},
    {"tx_power",2,20}, {"wd_s",60,65535}
};

static cJSON *settings_source(unsigned index)
{
    if (index == RECOVERY_LIVE) {
        char *json = recovery_export(true);
        if (!json) return NULL;
        cJSON *array = parse_settings(json,true,true);
        crypto_zero(json,strlen(json));
        free(json);
        return array;
    }
    uint64_t marker;
    if (index >= 3 || read_marker(versions[index],&marker) != ESP_OK || !backup_path(marker))
        return NULL;
    char path[144];
    version_path(path,sizeof(path),index,marker>>32);
    return read_snapshot(path,(uint32_t)marker,false);
}

// Restore a verified snapshot into an isolated, short-lived RAM image. This
// does not claim that physical NVS has enough contiguous pages or boot a copy.
esp_err_t recovery_rehearse(unsigned slot,unsigned *items)
{
    if (!items || slot>=3) return ESP_ERR_INVALID_ARG;
    *items=0;
    cJSON *copy=settings_source(slot);
    if (!copy) return ESP_FAIL;
    unsigned n=cJSON_GetArraySize(copy);
    trial_value_t *ram=calloc(n?n:1,sizeof(*ram));
    esp_err_t err=ram ? ESP_OK : ESP_ERR_NO_MEM;
    if (ram) {
        cJSON *entry;
        unsigned i=0;
        cJSON_ArrayForEach(entry,copy) {
            err=write_entry(0,entry,&ram[i++]);
            if (err!=ESP_OK) break;
        }
        for (unsigned k=0;k<i;k++) if (ram[k].bytes) {
            crypto_zero(ram[k].bytes,ram[k].length);
            free(ram[k].bytes);
        }
        free(ram);
    }
    cJSON_Delete(copy);
    if (err==ESP_OK) *items=n;
    return err;
}

static int field_index(const char *key)
{
    if (key) for (unsigned i=0; i<RECOVERY_FIELDS; ++i)
        if (!strcmp(key,editable[i].key)) return i;
    return -1;
}

static const cJSON *find_entry(const cJSON *array, const char *key)
{
    const cJSON *entry;
    cJSON_ArrayForEach(entry,array)
        if (!strcmp(entry_key(entry),key)) return entry;
    return NULL;
}

static bool allowed_number(unsigned i, int value)
{
    return value==0 || (value>=editable[i].min_nonzero && value<=editable[i].max);
}

static int field_value(unsigned i, const cJSON *entry)
{
    if (!entry) return 0;
    if (cJSON_GetObjectItemCaseSensitive(entry,"type")->valueint != NVS_TYPE_I32) return -1;
    int v = cJSON_GetObjectItemCaseSensitive(entry,"val")->valueint;
    return allowed_number(i,v) ? v : -1;
}

// Count additions, removals and changes once, independently of iteration order.
// Unknown keys can themselves contain private text, so only report a count.
static unsigned hidden_changes(const cJSON *left, const cJSON *right)
{
    unsigned hidden=0;
    const cJSON *a;
    for (unsigned side=0; side<2; ++side) {
        cJSON_ArrayForEach(a,(side ? right : left)) {
            const cJSON *b = find_entry(side ? left : right,entry_key(a));
            if (side && b) continue;
            int i = field_index(entry_key(a));
            if (i>=0 && field_value(i,a)>=0 && field_value(i,b)>=0) continue;
            if (!b || !cJSON_Compare(a,b,true)) ++hidden;
        }
    }
    return hidden;
}

static bool selected_mask(const cJSON *fields, bool manual, unsigned *mask)
{
    if (manual ? !cJSON_IsObject(fields) : !cJSON_IsArray(fields)) return false;
    *mask=0;
    const cJSON *v;
    cJSON_ArrayForEach(v,fields) {
        int i=field_index(manual ? v->string : cJSON_GetStringValue(v));
        if (i<0 || (*mask & (1u<<i))) return false;
        if (manual && (!cJSON_IsNumber(v) || v->valuedouble!=v->valueint ||
                       !allowed_number(i,v->valueint))) return false;
        *mask |= 1u<<i;
    }
    return *mask!=0;
}

bool recovery_patch_rows(const recovery_patch_t *patch, cJSON *rows)
{
    if (!rows) return false;
    for (unsigned i=0; i<RECOVERY_FIELDS; ++i) {
        if (!(patch->mask & (1u<<i))) continue;
        cJSON *row=cJSON_CreateObject();
        if (!row || !cJSON_AddItemToArray(rows,row)) {
            cJSON_Delete(row);
            return false;
        }
        if (!cJSON_AddStringToObject(row,"key",editable[i].key) ||
            !cJSON_AddNumberToObject(row,"before",patch->before[i]) ||
            !cJSON_AddNumberToObject(row,"after",patch->after[i])) return false;
    }
    return true;
}

esp_err_t recovery_prepare(unsigned from, unsigned slot, const cJSON *fields, cJSON *out,
                           recovery_patch_t *patch)
{
    bool manual=slot==RECOVERY_LIVE;
    unsigned mask=(1u<<RECOVERY_FIELDS)-1;
    if (!out || !patch || from>RECOVERY_LIVE || slot>RECOVERY_LIVE ||
        (fields ? (from!=RECOVERY_LIVE || !selected_mask(fields,manual,&mask))
                : (manual || slot==from))) return ESP_ERR_INVALID_ARG;
    *patch=(recovery_patch_t){0};
    cJSON *left=settings_source(from);
    cJSON *right=manual ? NULL : settings_source(slot);
    esp_err_t err=ESP_FAIL;
    if (!left || (!manual && !right)) goto done;
    err=ESP_ERR_NO_MEM;
    cJSON *rows=cJSON_AddArrayToObject(out,"rows");
    if (!rows) goto done;
    for (unsigned i=0; i<RECOVERY_FIELDS; ++i) {
        if (!(mask & (1u<<i))) continue;
        const char *key=editable[i].key;
        int before=field_value(i,find_entry(left,key));
        int after=manual ? cJSON_GetObjectItemCaseSensitive(fields,key)->valueint
                         : field_value(i,find_entry(right,key));
        if (before<0 || after<0) {
            if (!fields) continue;
            err=ESP_ERR_INVALID_ARG;
            goto done;
        }
        if (before==after) continue;
        patch->mask |= 1u<<i;
        patch->before[i]=before;
        patch->after[i]=after;
    }
    if (!recovery_patch_rows(patch,rows)) goto done;
    if (!fields && !cJSON_AddNumberToObject(out,"hidden",hidden_changes(left,right))) goto done;
    // An optimistic concurrency check over the approved public changes only.
    uint32_t revision=esp_crc32_le(0,(const uint8_t *)patch,sizeof(*patch));
    if (cJSON_AddNumberToObject(out,"revision",revision)) err=ESP_OK;
done:
    cJSON_Delete(left);
    cJSON_Delete(right);
    return err;
}

bool recovery_patch_valid(const recovery_patch_t *p)
{
    if (!p || !p->mask || p->mask >= (1u<<RECOVERY_FIELDS)) return false;
    for (unsigned i=0; i<RECOVERY_FIELDS; ++i) {
        if (!(p->mask & (1u<<i))) {
            if (p->before[i] || p->after[i]) return false;
        } else if (p->before[i]==p->after[i] || !allowed_number(i,p->before[i]) ||
                   !allowed_number(i,p->after[i])) return false;
    }
    return true;
}

esp_err_t recovery_apply_patch(const recovery_patch_t *p)
{
    if (!recovery_patch_valid(p)) return ESP_ERR_INVALID_ARG;
    cJSON *current=settings_source(RECOVERY_LIVE);
    if (!current) return ESP_FAIL;
    bool valid=true;
    for (unsigned i=0; i<RECOVERY_FIELDS; ++i)
        if ((p->mask & (1u<<i)) && p->before[i]!=field_value(i,find_entry(current,editable[i].key)))
            valid=false;
    cJSON_Delete(current);
    if (!valid) return ESP_ERR_INVALID_STATE;
    esp_err_t err=recovery_begin();
    if (err!=ESP_OK) return err;
    nvs_handle_t h;
    err=nvs_open(PARAM_NAMESPACE,NVS_READWRITE,&h);
    if (err==ESP_OK) {
        for (unsigned i=0; i<RECOVERY_FIELDS && err==ESP_OK; ++i)
            if (p->mask & (1u<<i)) err=nvs_set_i32(h,editable[i].key,p->after[i]);
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    return recovery_finish(err);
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
