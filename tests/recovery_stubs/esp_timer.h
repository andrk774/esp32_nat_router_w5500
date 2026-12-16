#pragma once
#include <assert.h>
typedef int esp_timer_handle_t;
typedef struct { const char *name; void (*callback)(void *); } esp_timer_create_args_t;
static int64_t now;
static void (*expire)(void *);
static bool timer_failure;
static int esp_timer_create(const esp_timer_create_args_t *args, int *id)
{
    expire = args->callback;
    *id = 1;
    return ESP_OK;
}
static int esp_timer_start_once(int id, uint64_t us)
{
    assert(id == 1 && us == 180000000);
    return timer_failure ? ESP_FAIL : ESP_OK;
}
static int esp_timer_stop(int id) { assert(id == 1); return ESP_OK; }
static int esp_timer_delete(int id) { assert(id == 1); expire = NULL; return ESP_OK; }
static int64_t esp_timer_get_time(void) { return now; }
