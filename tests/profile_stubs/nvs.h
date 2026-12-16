#pragma once
#include "esp_err.h"
#include <stddef.h>
#define NVS_READONLY 1
#define NVS_READWRITE 2
typedef int nvs_handle_t;
esp_err_t nvs_open(const char *ns,int mode,int *h);
esp_err_t nvs_set_blob(int h,const char *k,const void *p,size_t len);
esp_err_t nvs_get_blob(int h,const char *k,void *p,size_t *len);
esp_err_t nvs_commit(int h);
void nvs_close(int h);
