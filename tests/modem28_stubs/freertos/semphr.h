#pragma once
#include <assert.h>
typedef int StaticSemaphore_t;
typedef int *SemaphoreHandle_t;
enum { pdTRUE=1, pdPASS=1, portMAX_DELAY=99999 };
static inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(int *storage) { *storage=0; return storage; }
static inline int xSemaphoreTake(int *s, unsigned delay) { (void)delay; assert(!*s); return ++*s; }
static inline void xSemaphoreGive(int *s) { assert(*s); --*s; }
