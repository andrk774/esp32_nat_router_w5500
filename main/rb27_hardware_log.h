#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define CSV_LIMIT (8 * 1024 * 1024)

// Call on a stream opened for reading and appending. Return -2 at capacity,
// -1 for any I/O failure or incompatible content, 1 on a completed append.
static inline int hardware_log_write(FILE *fp, const char *line, int n)
{
    static const char header[] = "unix_s,uptime_s,wan,vpn,rx_bytes,tx_bytes,ups_bits,usb_mV,usb_mA\n";
    if (n <= 0 || n > 192 || line[n-1] != '\n') return -1;
    long size = fseek(fp, 0, SEEK_END) ? -1 : ftell(fp);
    int result = -1;
    if (size > CSV_LIMIT - n) result = -2;
    else if (size >= 0) {
        bool valid;
        if (!size) {
            valid = fputs(header, fp) >= 0;
        } else {
            char first[sizeof(header)];
            valid = !fseek(fp, 0, SEEK_SET) && fgets(first, sizeof(first), fp) &&
                    !strcmp(first, header) && !fseek(fp, -1, SEEK_END) && fgetc(fp) == '\n' &&
                    !fseek(fp, 0, SEEK_END);
        }
        if (valid && fwrite(line, 1, n, fp) == (size_t)n && !fflush(fp)) result = 1;
    }
    return result;
}
