#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

// Version the PCB wiring rather than an unverified marking on the silkscreen.
// All three supported Waveshare variants share this W5500 layout.
#define RB_LAYOUT "RB-W5500:1:S3:16M:8M:SPI2:12,11,13,14,10,9:"
static const char *const rb_layouts[]={
    RB_LAYOUT "ETH", RB_LAYOUT "POE", RB_LAYOUT "POE-M"
};

static inline bool rb28_layout_ok(const uint8_t *data,size_t size,unsigned board,unsigned rev)
{
    if (!data || size<288 || board>=3 || data[0]!=0xe9 || data[12]!=9 || data[13] ||
        (data[3]>>4)!=4) return false;
    unsigned min=data[15]+256u*data[16], max=data[17]+256u*data[18];
    if (rev<min || (max && max!=65535 && rev>max)) return false;
    const char *marker=rb_layouts[board];
    size_t n=strlen(marker)+1;
    for (size_t off=288;off+n<=size;off++) {
        if (data[off]=='R' && !memcmp(data+off,marker,n)) return true;
    }
    return false;
}

static inline bool rb28_pattern(volatile uint32_t *words,size_t count)
{
    if (!words || !count) return false;
    for (unsigned pass=0;pass<2;pass++) {
        uint32_t mask=pass ? 0x55555555u : 0xaaaaaaaau;
        for (size_t i=0;i<count;i++) words[i]=mask^(uint32_t)i;
        for (size_t i=0;i<count;i++) if (words[i]!=(mask^(uint32_t)i)) return false;
    }
    return true;
}

// Return a future local wall time. Reject skipped DST times rather than
// silently moving a maintenance window into the day.
static inline time_t rb28_next_window(time_t now,unsigned hour)
{
    struct tm local;
    if (hour>5 || now<1704067200 || !localtime_r(&now,&local)) return 0;
    if ((unsigned)local.tm_hour>=hour) local.tm_mday++;
    local.tm_hour=hour; local.tm_min=0; local.tm_sec=0; local.tm_isdst=-1;
    time_t due=mktime(&local);
    return due>now && local.tm_hour==(int)hour && !local.tm_min ? due : 0;
}
