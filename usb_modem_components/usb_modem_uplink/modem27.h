#pragma once
#include <stdbool.h>
#include <stdint.h>

#define MODEM27_TEXT 512
#define MODEM28_PDU 314 // (1 SMSC length + 15 header + 140 payload) * 2 + Ctrl-Z + NUL
enum { SIM_UNKNOWN, SIM_READY, SIM_PIN_NEEDED, SIM_PUK_NEEDED, SIM_MISSING };
enum { PROFILE30_INHERIT, PROFILE30_MANUAL, PROFILE30_AUTO };
enum { APN30_IDLE, APN30_TESTING, APN30_VERIFIED, APN30_RETRY, APN30_FAILED, APN30_REJECTED };
typedef struct { uint8_t mode; char apn[64]; } modem30_profile_t;
typedef struct modem27_radio {
    int rsrp, rsrq_x2, sinr_x5; // -999 for missing values
    bool ec25, silent; // three timed out AT queries, no received bytes
    uint64_t bands;
    unsigned used, total;
    bool sms;
    unsigned session;
    int registration, sim, rssi;
    bool cell, sector;
    unsigned cell_id, pci, earfcn;
    char plmn[7], carrier[64];
    uint64_t card; // salted comparison tag, kept off all public interfaces
    unsigned sample;
    uint8_t band, ca_count, ca[5], slot; // zero slot means unverified
    bool temperature_valid;
    int16_t temperature;
    uint8_t spn, apn_state;
    bool apn_manual, apn_fallback, slot_pending, dual_seen;
} modem27_radio_t;

typedef struct {
    char from[48], text[MODEM27_TEXT];
    unsigned slot;
    bool unread;
} modem27_message_t;

static inline bool modem27_valid_band(int n)
{
    return n == 0 || n == 1 || n == 3 || n == 7 || n == 8 || n == 20 ||
           n == 28 || n == 38 || n == 40;
}

typedef struct {
    int64_t down, up, next;
    unsigned attempts;
} modem27_recovery_t;

static inline bool modem27_restart(modem27_recovery_t *r, int64_t now, bool healthy,
                                    bool enabled, bool manual)
{
    if (!enabled) *r = (modem27_recovery_t){0};
    else if (healthy) {
        r->down = 0;
        if (!r->up) r->up = now + 1;
        // Brief DHCP success between outages shouldn't defeat backoff.
        if (now + 1 - r->up >= 300) r->next = r->attempts = 0;
    } else {
        r->up = 0;
        if (!r->down) r->down = now + 1;
    }
    if (!manual && (!r->down || now + 1 - r->down < 120 || now < r->next)) return false;
    unsigned interval = 180u << r->attempts;
    r->next = now + (interval > 1800 ? 1800 : interval);
    r->up = r->down = 0;
    if (r->attempts < 4) ++r->attempts;
    return true;
}
