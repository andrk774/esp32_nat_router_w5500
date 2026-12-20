#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Conservative read-only checks on a mounted 512-byte FAT32 card.
// Support a superfloppy or one primary partition. Do not guess an offset
// for ambiguous, extended, GPT or multi-partition media.
typedef enum {
    SD_NONE, SD_OK, SD_MOUNT, SD_LAYOUT, SD_READ, SD_DIRTY, SD_MIRROR,
    SD_FULL, SD_WRITE, SD_VERIFY, SD_MEMORY
} hw_sd_t;
typedef bool (*hw_read_sector_t)(void *,uint32_t,uint8_t *);

static inline uint32_t sd_le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline hw_sd_t hw_fat_probe(hw_read_sector_t read, void *ctx, uint32_t size, uint8_t *p)
{
    uint32_t base = 0, length = size;
    if (!size || !read(ctx,0,p)) return SD_READ;
    if (p[510] != 0x55 || p[511] != 0xaa) return SD_LAYOUT;
    if (p[11] || p[12] != 2 || (p[0] != 0xeb && p[0] != 0xe9)) {
        if ((p[450] != 0x0b && p[450] != 0x0c) || p[466] || p[482] || p[498]) return SD_LAYOUT;
        base = sd_le32(p+454);
        length = sd_le32(p+458);
        if (!base || base >= size || !length || length > size-base) return SD_LAYOUT;
        if (!read(ctx,base,p)) return SD_READ;
    }
    unsigned spc = p[13], reserved = p[14] | p[15]<<8, copies = p[16];
    uint32_t total = sd_le32(p+32), fat = sd_le32(p+36), root = sd_le32(p+44);
    if ((p[0] != 0xeb && p[0] != 0xe9) || p[510] != 0x55 || p[511] != 0xaa ||
        p[11] || p[12] != 2 || !spc || (spc & (spc-1)) || !reserved ||
        (copies != 1 && copies != 2) || p[17] || p[18] || p[19] || p[20] ||
        p[22] || p[23] || (p[40] & 0x80) || p[42] || p[43] || !fat || total > length ||
        (uint64_t)fat * copies + reserved >= total) return SD_LAYOUT;
    uint32_t clusters = (total - reserved - fat*copies)/spc;
    if (clusters < 65525 || clusters > 0x0ffffff5 || clusters+2 > (uint64_t)fat*128 ||
        root < 2 || root >= clusters+2) return SD_LAYOUT;
    uint8_t media = p[21];
    if (media != 0xf0 && media < 0xf8) return SD_LAYOUT;
    unsigned info = p[48] | p[49]<<8;
    if (info && info != 0xffff) {
        if (info >= reserved) return SD_LAYOUT;
        if (!read(ctx,base+info,p)) return SD_READ;
        uint32_t available = sd_le32(p+488);
        if (sd_le32(p) != 0x41615252 || sd_le32(p+484) != 0x61417272 ||
            sd_le32(p+508) != 0xaa550000 || (available != UINT32_MAX && available > clusters))
            return SD_LAYOUT;
    }
    if (!read(ctx,base+reserved,p)) return SD_READ;
    if (p[0] != media || (sd_le32(p) & 0x0fffff00) != 0x0fffff00 ||
        (sd_le32(p+4) & 0x03ffffff) != 0x03ffffff) return SD_LAYOUT;
    if ((p[7] & 0x0c) != 0x0c) return SD_DIRTY;
    if (copies == 2) {
        if (!read(ctx,base+reserved+fat,p+512)) return SD_READ;
        if (memcmp(p,p+512,512)) return SD_MIRROR;
    }
    // The root directory must be allocated, with either an end marker or
    // a valid next cluster. Most cards place it at cluster 2.
    if (root >= 128 && !read(ctx,base+reserved+root/128,p)) return SD_READ;
    uint32_t link = sd_le32(p+(root%128)*4) & 0x0fffffff;
    if (link < 0x0ffffff8 && (link < 2 || link >= clusters+2 || link == root)) return SD_LAYOUT;
    return SD_OK;
}

static inline hw_sd_t hw_fat_check(hw_read_sector_t read, void *ctx, uint32_t size)
{
    uint8_t *p = malloc(1024);
    if (!p) return SD_MEMORY;
    hw_sd_t result = hw_fat_probe(read,ctx,size,p);
    free(p);
    return result;
}

// Reopen the real log after close. No scratch files to overwrite, remove or
// leave behind on a full, damaged or write-protected filesystem.
static inline bool hw_tail_ok(FILE *fp, const char *line, size_t n)
{
    char bytes[192];
    return n && n <= sizeof(bytes) && !fseek(fp,-(long)n,SEEK_END) &&
           fread(bytes,1,n,fp) == n && !memcmp(line,bytes,n);
}
