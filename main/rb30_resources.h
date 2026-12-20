#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Keep local recovery, power controls (including Stop) and family approvals.
static inline bool rb30_keep_panel(const char *name)
{
    return !strcmp(name,"hardware") || !strcmp(name,"health") || !strcmp(name,"system") ||
           !strcmp(name,"maintenance") || !strcmp(name,"family") || !strcmp(name,"access") ||
           !strcmp(name,"update");
}

// Called by one telemetry writer. Do not change policy, radio, GPIO or boot mode.
typedef struct {
    uint32_t transitions;
    unsigned consecutive;
    bool light;
} rb30_load_t;

static inline bool rb30_pressure(rb30_load_t *s, size_t free_bytes, size_t block)
{
    if (s->light) {
        if (free_bytes < 36*1024 || block < 16*1024) s->consecutive=0;
        else if (++s->consecutive >= 12) {
            s->light=false;
            s->consecutive=0;
        }
    } else if (free_bytes >= 22*1024 && block >= 8*1024) {
        s->consecutive=0;
    } else if (free_bytes < 12*1024 || block < 4*1024 || ++s->consecutive >= 3) {
        s->light=true;
        s->consecutive=0;
        ++s->transitions;
    }
    return s->light;
}

typedef struct {
    uint64_t writes, bytes, erases, erased;
} rb30_flash_t;

// Extend the four 32-bit IDF counters, sampled before a full wrap can occur.
static inline void rb30_record_flash(rb30_flash_t *s, uint32_t writes, uint32_t bytes,
                                     uint32_t erases, uint32_t erased)
{
    s->writes+=(uint32_t)(writes-(uint32_t)s->writes);
    s->bytes+=(uint32_t)(bytes-(uint32_t)s->bytes);
    s->erases+=(uint32_t)(erases-(uint32_t)s->erases);
    s->erased+=(uint32_t)(erased-(uint32_t)s->erased);
}
