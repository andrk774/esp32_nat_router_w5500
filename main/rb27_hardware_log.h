#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <errno.h>
#include "rb27_hardware_core.h"

#define HW_BASE_COLUMNS "unix_s,uptime_s,wan,vpn,rx_bytes,tx_bytes,ups_bits,usb_mV,usb_mA"
#define HW_COLUMNS HW_BASE_COLUMNS "\n"
#define HW_DAILY_COLUMNS HW_BASE_COLUMNS ",ambient_cC,humidity_cPct,battery_mV,charge_pct,saving\n"
#define HW_DAILY_HEADER "#RouterBox S3 UTC %05d\n" HW_DAILY_COLUMNS
enum { HW_HEADER_SIZE = 160 };
_Static_assert(sizeof(HW_DAILY_HEADER) + 1 <= HW_HEADER_SIZE, "Daily CSV header must fit");
#define CSV_LIMIT (8 * 1024 * 1024)

// Call on a stream opened for reading and appending. Return -2 at capacity,
// -1 for any I/O failure or incompatible content, 1 on a completed append.
static inline int hw_write_row(FILE *fp, const char *line, int n, const char *header)
{
    size_t length = strlen(header);
    if (length >= HW_HEADER_SIZE) return -1;
    if (n <= 0 || n > 192 || line[n-1] != '\n') return -1;
    long size = fseek(fp, 0, SEEK_END) ? -1 : ftell(fp);
    int result = -1;
    if (size > CSV_LIMIT - n) result = -2;
    else if (size >= 0) {
        bool valid;
        if (!size) {
            valid = fputs(header, fp) >= 0;
        } else {
            char first[HW_HEADER_SIZE];
            valid = !fseek(fp, 0, SEEK_SET) && fread(first, 1, length, fp) == length &&
                    !memcmp(first, header, length) && !fseek(fp, -1, SEEK_END) && fgetc(fp) == '\n' &&
                    !fseek(fp, 0, SEEK_END);
        }
        if (valid && fwrite(line, 1, n, fp) == (size_t)n && !fflush(fp)) result = 1;
    }
    return result;
}

static inline int hardware_log_write(FILE *fp, const char *line, int n)
{
    return hw_write_row(fp, line, n, HW_COLUMNS);
}

// Fixed 8.3 names, no directory scan, exactly one open file. Never rotate
// RB27.CSV. The marker, CSV columns and day-to-slot relationship must agree.
static inline void hw_day_path(char path[64], const char *dir, int slot)
{
    snprintf(path, 64, "%s/RB28%02d.CSV", dir, slot);
}

static inline void hw_day_header(char header[HW_HEADER_SIZE], int day)
{
    snprintf(header, HW_HEADER_SIZE, HW_DAILY_HEADER, day);
}

static inline bool hw_log_day_ok(int day)
{
    return day >= 19723 && day < 47482; // 2024 through 2099 UTC
}

static inline int hw_log_day(FILE *fp, int slot)
{
    char found[HW_HEADER_SIZE], expected[HW_HEADER_SIZE];
    hw_day_header(expected, 0);
    size_t n = strlen(expected);
    if (fread(found, 1, n, fp) != n) return -1;
    found[n] = 0;
    int day = 0;
    const char *digits = found + strlen("#RouterBox S3 UTC ");
    for (int i = 0; i < 5; i++) {
        if (digits[i] < '0' || digits[i] > '9') return -1;
        day = day*10 + digits[i] - '0';
    }
    hw_day_header(expected, day);
    return hw_log_day_ok(day) && day % HW_LOG_DAYS == slot && !memcmp(found, expected, n)
           ? day : -1;
}

static inline bool hw_log_sweep(const char *dir, int today, int keep, unsigned *removed)
{
    if (!hw_log_day_ok(today) || keep < 1 || keep > HW_LOG_DAYS) return false;
    for (int slot = 0; slot < HW_LOG_DAYS; slot++) {
        char path[64];
        hw_day_path(path, dir, slot);
        FILE *fp = fopen(path, "rb");
        if (!fp) {
            if (errno == ENOENT) continue;
            return false;
        }
        int day = hw_log_day(fp, slot);
        bool bad = ferror(fp);
        if (fclose(fp) || bad) return false;
        if (day > 0 && today - day >= keep) {
            if (remove(path)) return false;
            ++*removed;
        }
    }
    return true;
}
