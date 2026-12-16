#pragma once
#include <stdint.h>
#include <assert.h>
#include "esp_err.h"
typedef int esp_timer_handle_t;
typedef struct { const char *name; void (*callback)(void *); } esp_timer_create_args_t;
static uint64_t delay;
static int esp_timer_create(const esp_timer_create_args_t *args, int *id){assert(args->callback);*id=1;return ESP_OK;}
static int esp_timer_start_once(int id,uint64_t us){assert(id==1);delay=us;return ESP_OK;}
static void esp_timer_delete(int id){}
static int64_t esp_timer_get_time(void){return 5000000;}
