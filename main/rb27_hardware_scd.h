// Sensirion SCD40/SCD41, address 0x62. The caller owns the shared I2C bus.
// Leave the polling task free for UPS contacts during start-up and conversion.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t next_ms, deadline_ms, sample_ms;
    enum { SCD_STOP, SCD_START, SCD_READ } phase;
    int ppm;
    bool high;
} scd_t;

static bool scd_command(i2c_master_dev_handle_t dev, uint16_t cmd)
{
    const uint8_t p[] = {cmd >> 8, (uint8_t)cmd};
    return i2c_master_transmit(dev, p, sizeof(p), 100) == ESP_OK;
}

static bool scd_words(i2c_master_dev_handle_t dev, uint16_t cmd, uint8_t *p, int words)
{
    if (!scd_command(dev, cmd)) return false;
    // Allow a complete tick even when the write finishes just before a tick.
    vTaskDelay(pdMS_TO_TICKS(1) + 2);
    if (i2c_master_receive(dev, p, 3*words, 100) != ESP_OK) return false;
    for (int i = 0; i < words; ++i, p += 3) {
        uint8_t crc = 0xff;
        for (int j = 0; j < 2; ++j) {
            crc ^= p[j];
            for (int k = 0; k < 8; ++k) crc = (crc << 1) ^ ((crc & 0x80) ? 0x31 : 0);
        }
        if (p[2] != crc) return false;
    }
    return true;
}

// Return one event per alarm edge. A silent or rebooted sensor is restarted.
static int scd_poll(scd_t *s, i2c_master_dev_handle_t dev, int64_t ms, int limit)
{
    if (ms < s->next_ms) return 0;
    uint8_t p[9];
    if (s->phase == SCD_STOP) {
        if (scd_command(dev, 0x3f86)) {
            s->phase = SCD_START;
            s->next_ms = ms + 600;
            return 0;
        }
    } else if (s->phase == SCD_START) {
        if (scd_command(dev, 0x21b1)) {
            s->phase = SCD_READ;
            s->next_ms = ms + 5000;
            s->deadline_ms = ms + 15000;
            return 0;
        }
    } else if (ms <= s->deadline_ms && scd_words(dev, 0xe4b8, p, 1)) {
        if (!(p[0] & 7) && !p[1]) {
            s->next_ms = ms + 1000;
            return 0;
        }
        if (scd_words(dev, 0xec05, p, 3)) {
            int ppm = p[0]*256 + p[1];
            if (ppm > 0 && ppm <= 40000) {
                s->sample_ms = ms;
                s->ppm = ppm;
                s->next_ms = ms + 5000;
                s->deadline_ms = ms + 15000;
                bool prior = s->high;
                s->high = ppm >= limit || (prior && ppm > limit - 100);
                return (int)s->high - (int)prior;
            }
        }
    }
    s->phase = SCD_STOP;
    s->sample_ms = 0;
    s->next_ms = ms + 10000;
    return 0;
}
