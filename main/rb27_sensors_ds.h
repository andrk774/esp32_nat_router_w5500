// Standard-speed 1-Wire, externally powered DS18B20 only.
// The caller supplies reset, read and write slots with bus-specific timing.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { DS_LIMIT = 4 };
typedef struct { uint8_t rom[8], branch; } ds_search_t;

static inline uint8_t ds_crc(const uint8_t *bytes, unsigned n)
{
    uint8_t crc = 0;
    while (n--) {
        crc ^= *bytes++;
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ (crc & 1 ? 0x8c : 0);
    }
    return crc;
}

static inline void ds_send(uint8_t value)
{
    for (int b = 0; b < 8; b++) ow_write_bit((value >> b) & 1);
}

// Replay the previous path up to the last zero branch. Take its other
// route and then prefer zero at all new discrepancies. One ROM per call.
static inline bool ds_search(ds_search_t *s)
{
    if (!ow_reset()) return false;
    ds_send(0xf0);
    int branch = 0;
    for (int i = 0; i < 64; i++) {
        int bit = ow_read_bit();
        int complement = ow_read_bit();
        if (bit && complement) return false;
        uint8_t *byte = s->rom + i/8, mask = 1u << (i%8);
        if (!bit && !complement) {
            bit = i+1 < s->branch ? !!(*byte & mask) : i+1 == s->branch;
            if (!bit) branch = i+1;
        }
        if (bit) *byte |= mask;
        else *byte &= ~mask;
        ow_write_bit(bit);
    }
    s->branch = branch;
    return s->rom[0] == 0x28 && !ds_crc(s->rom,8);
}

static inline bool ds_temperature(const uint8_t pad[9], int16_t *raw)
{
    if (ds_crc(pad,9) || (pad[4] & 0x9f) != 0x1f) return false;
    int16_t t = (int16_t)(pad[0] | pad[1] << 8);
    // Reject the power-on sentinel and mask undefined bits at <12 bits.
    if (t == 85*16 || t > 125*16 || t < -55*16) return false;
    *raw = t & ~((1 << (3 - (pad[4] >> 5))) - 1);
    return true;
}

static inline bool ds_read(const uint8_t rom[8], int16_t *raw)
{
    if (!ow_reset()) return false;
    ds_send(0x55);
    for (int i = 0; i < 8; ++i) ds_send(rom[i]);
    ds_send(0xbe);
    uint8_t pad[9] = {0};
    for (int i = 0; i < 72; ++i) pad[i/8] |= ow_read_bit() << (i%8);
    return ds_temperature(pad,raw);
}
