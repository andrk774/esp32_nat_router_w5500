#pragma once
#include <assert.h>
#include <sys/random.h>
static inline void esp_fill_random(void *p, size_t n) { assert(getrandom(p,n,0)==(ssize_t)n); }
