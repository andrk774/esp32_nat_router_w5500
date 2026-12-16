#pragma once
#include "esp_err.h"
#include <stdint.h>

#define ESP_ERR_NO_MEM 4
#define ESP_ERR_INVALID_STATE 5
#define NVS_KEY_NAME_MAX_SIZE 16
typedef enum {
    NVS_TYPE_U8=1, NVS_TYPE_U16=2, NVS_TYPE_U32=4, NVS_TYPE_U64=8,
    NVS_TYPE_I8=17, NVS_TYPE_I16=18, NVS_TYPE_I32=20, NVS_TYPE_I64=24,
    NVS_TYPE_STR=33, NVS_TYPE_BLOB=66, NVS_TYPE_ANY=255
} nvs_type_t;
typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t;
typedef unsigned nvs_handle_t;
typedef struct { char key[NVS_KEY_NAME_MAX_SIZE]; nvs_type_t type; } nvs_entry_info_t;
typedef struct item *nvs_iterator_t;

esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *h);
esp_err_t nvs_entry_find_in_handle(nvs_handle_t h, nvs_type_t type, nvs_iterator_t *it);
esp_err_t nvs_entry_next(nvs_iterator_t *it);
esp_err_t nvs_entry_info(nvs_iterator_t it, nvs_entry_info_t *info);
void nvs_release_iterator(nvs_iterator_t it);
esp_err_t nvs_erase_key(nvs_handle_t h, const char *key);
esp_err_t nvs_erase_all(nvs_handle_t h);
esp_err_t nvs_commit(nvs_handle_t h);
void nvs_close(nvs_handle_t h);

static esp_err_t store(nvs_handle_t h, const char *key, nvs_type_t type, const void *data, size_t len);
static esp_err_t load(nvs_handle_t h, const char *key, nvs_type_t type, void *data, size_t *len);
#define SCALAR(tag, suffix, ctype) \
    static int nvs_get_##suffix(unsigned h, const char *k, ctype *p) { \
        size_t n = sizeof(*p); return load(h, k, NVS_TYPE_##tag, p, &n); \
    } \
    static int nvs_set_##suffix(unsigned h, const char *k, ctype v) { \
        return store(h, k, NVS_TYPE_##tag, &v, sizeof(v)); \
    }
SCALAR(I8, i8, int8_t)
SCALAR(U8, u8, uint8_t)
SCALAR(I16, i16, int16_t)
SCALAR(U16, u16, uint16_t)
SCALAR(I32, i32, int32_t)
SCALAR(U32, u32, uint32_t)
SCALAR(I64, i64, int64_t)
SCALAR(U64, u64, uint64_t)
#undef SCALAR
static int nvs_get_blob(unsigned h, const char *k, void *p, size_t *n) {return load(h,k,NVS_TYPE_BLOB,p,n);}
static int nvs_get_str(unsigned h, const char *k, char *p, size_t *n) {return load(h,k,NVS_TYPE_STR,p,n);}
static int nvs_set_blob(unsigned h, const char *k, const void *p, size_t n) {return store(h,k,NVS_TYPE_BLOB,p,n);}
static int nvs_set_str(unsigned h, const char *k, const char *s) {return store(h,k,NVS_TYPE_STR,s,strlen(s)+1);}
