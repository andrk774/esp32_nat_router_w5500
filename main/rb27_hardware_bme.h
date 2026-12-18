// BME280 temperature + relative humidity, Bosch datasheet section 4.2.
// Pressure is skipped. Decode the packed, signed humidity trims explicitly.
#pragma once
#include <stdint.h>
#include <stdbool.h>

static inline int bme_signed12(int n)
{
    return (n & 0x800) ? n - 4096 : n;
}

static inline int bme_i16(const uint8_t *b)
{
    return (int16_t)(b[0] | b[1] << 8);
}

static inline bool bme_compensate(const uint8_t t[6], uint8_t h1, const uint8_t h[7],
                                  const uint8_t raw[5], float *c, float *rh)
{
    int temp = raw[0] * 4096 + raw[1] * 16 + (raw[2] >> 4);
    int humidity = raw[3] * 256 + raw[4];
    int t1 = t[0] | t[1] << 8, t2 = bme_i16(t + 2), t3 = bme_i16(t + 4);
    int h2 = bme_i16(h), h3 = h[2], h4 = bme_signed12(h[3]*16 + (h[4] & 15));
    int h5 = bme_signed12(h[5]*16 + (h[4] >> 4)), h6 = (int8_t)h[6];
    if (!t1 || t1 == 65535 || !t2 || !h2 || temp == 0x80000 || humidity == 0x8000 ||
        temp == 0xfffff || humidity == 0xffff) return false;
    float x = temp / 131072.0f - t1 / 8192.0f;
    float fine = (temp / 16384.0f - t1 / 1024.0f) * t2 + x * x * t3;
    float ambient = fine / 5120.0f;
    if (ambient < -40 || ambient > 85) return false;
    float v = fine - 76800.0f;
    float y = (humidity - (h4 * 64.0f + h5 * v / 16384.0f)) * (h2 / 65536.0f) *
              (1.0f + h6 * v / 67108864.0f * (1.0f + h3 * v / 67108864.0f));
    y *= 1.0f - h1 * y / 524288.0f;
    *c = ambient;
    *rh = y < 0 ? 0 : y > 100 ? 100 : y;
    return true;
}
