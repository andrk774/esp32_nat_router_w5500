#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum {
    DOH_OFF, DOH_CLOUDFLARE, DOH_GOOGLE, DOH_QUAD9, DOH_FAMILY, DOH_COUNT,
    WOL_PACKET_SIZE = 6 + 16 * 6
};

// Persistent format. Settings are immutable until a trial reboot.
typedef struct {
    uint8_t version, provider, categories, duckdns;
    char label[64], token[37];
} network_settings_t;

static inline bool duckdns_valid(const char *label, const char *token)
{
    size_t n = strlen(label);
    if (!n || n > 63 || label[0] == '-' || label[n-1] == '-' ||
        strspn(label, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != n ||
        strlen(token) != 36) return false;
    for (unsigned i = 0; i < 36; ++i) {
        bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? token[i] != '-' : !strchr("0123456789abcdefABCDEF", token[i])) return false;
    }
    return true;
}

static inline bool duckdns_ok(const uint8_t *body, size_t n)
{
    while (n && (body[n-1] == '\n' || body[n-1] == '\r')) --n;
    return n == 2 && !memcmp(body,"OK",2);
}

// Only a canonical unicast MAC, never a user-supplied address or payload.
static inline bool wol_build(const char *mac, uint8_t packet[WOL_PACKET_SIZE])
{
    if (!mac || strlen(mac) != 17) return false;
    const char *digits = "0123456789abcdefABCDEF";
    uint8_t bytes[6] = {0};
    unsigned nonzero = 0;
    for (unsigned i = 0; i < 6; ++i) {
        if (i && mac[i*3-1] != ':') return false;
        for (unsigned j = 0; j < 2; ++j) {
            const char *p = strchr(digits, mac[i*3+j]);
            if (!p) return false;
            unsigned v = p - digits;
            bytes[i] = (bytes[i] << 4) | (v >= 16 ? v - 6 : v);
        }
        nonzero |= bytes[i];
    }
    if (!nonzero || (bytes[0] & 1)) return false;
    memset(packet, 0xff, 6);
    for (unsigned i = 1; i <= 16; ++i) memcpy(packet + 6*i, bytes, 6);
    return true;
}

uint8_t rb27_dns_categories(void);
bool rb27_doh_enabled(void);
bool rb27_network_https_allowed(void);
bool rb29_time_synced(void);
// Called only by the single HTTPS worker in dns_filter.c.
size_t rb27_doh_exchange(const uint8_t *query, size_t len, uint8_t *reply, size_t capacity);
void rb27_doh_close(void);

typedef struct { uint32_t parental, answered, errors; } dns_network_stats_t;
dns_network_stats_t dns_network_stats(void);
