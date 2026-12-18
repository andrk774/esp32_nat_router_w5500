#pragma once
#include "modem27.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static inline int modem27_hex(char c)
{
    if ('0' <= c && c <= '9') return c - '0';
    if ('a' <= c && c <= 'f') return c - 'a' + 10;
    if ('A' <= c && c <= 'F') return c - 'A' + 10;
    return -1;
}

static inline bool modem27_unhex(const char *p, size_t n, uint8_t *bytes, size_t capacity)
{
    if (!n || n % 2 || n / 2 > capacity) return false;
    for (size_t i = 0; i < n; i += 2) {
        int a = modem27_hex(p[i]), b = modem27_hex(p[i+1]);
        if (a < 0 || b < 0) return false;
        bytes[i / 2] = (a << 4) | b;
    }
    return true;
}

static inline bool modem27_utf8(char *dst, size_t cap, size_t *pos, unsigned cp)
{
    if (cp < 32 && cp != '\n' && cp != '\r') cp = ' ';
    if (cp >= 0xd800 && cp <= 0xdfff) cp = 0xfffd;
    unsigned count = cp < 128 ? 1 : cp < 2048 ? 2 : 3;
    if (*pos + count >= cap) return false;
    if (count == 3) dst[(*pos)++] = 0xe0 | (cp >> 12);
    if (count > 1) {
        dst[(*pos)++] = (count == 3 ? 0x80 : 0xc0) | ((cp >> 6) & 63);
        dst[(*pos)++] = 0x80 | (cp & 63);
    } else dst[(*pos)++] = cp;
    dst[*pos] = 0;
    return true;
}

static inline bool modem27_ucs2(char *dst, size_t cap, const uint8_t *p, size_t bytes)
{
    if (bytes % 2 || !bytes) return false;
    size_t pos = 0;
    for (size_t i = 0; i < bytes; i += 2)
        if (!modem27_utf8(dst, cap, &pos, (p[i] << 8) | p[i+1])) return false;
    return true;
}

// 3GPP TS 23.038 default alphabet and extension table.
static inline unsigned modem27_gsmchar(unsigned c, bool escape)
{
    static const uint16_t low[32] = {
        '@',0xa3,'$',0xa5,0xe8,0xe9,0xf9,0xec,0xf2,0xc7,10,0xd8,0xf8,13,0xc5,0xe5,
        0x394,'_',0x3a6,0x393,0x39b,0x3a9,0x3a0,0x3a8,0x3a3,0x398,0x39e,0xfffd,0xc6,0xe6,0xdf,0xc9
    };
    static const uint16_t upper[] = {0xc4,0xd6,0xd1,0xdc,0xa7,0xbf};
    static const uint16_t lower[] = {0xe4,0xf6,0xf1,0xfc,0xe0};
    if (escape) {
        switch (c) {
        case 10: return ' ';
        case 20: return '^';
        case 40: return '{';
        case 41: return '}';
        case 47: return '\\';
        case 60: return '[';
        case 61: return '~';
        case 62: return ']';
        case 64: return '|';
        case 101: return 0x20ac;
        default: return 0xfffd;
        }
    }
    if (c < 32) return low[c];
    if (c == 36) return 0xa4;
    if (c == 64) return 0xa1;
    if (c >= 91 && c <= 96) return upper[c - 91];
    return c >= 123 ? lower[c - 123] : c;
}

static inline bool modem27_gsm7(char *dst, size_t cap, const uint8_t *p, size_t bytes,
                                 unsigned skip, unsigned count)
{
    if (count * 7 > bytes * 8 || count <= skip) return false;
    bool escape = false;
    size_t pos = 0;
    for (unsigned i = skip; i < count; ++i) {
        unsigned bit = 7 * i, index = bit / 8;
        unsigned pair = p[index];
        if (index + 1 < bytes) pair |= p[index + 1] << 8;
        unsigned c = (pair >> (bit % 8)) & 127;
        if (!escape && c == 27) escape = true;
        else {
            if (!modem27_utf8(dst, cap, &pos, modem27_gsmchar(c, escape))) return false;
            escape = false;
        }
    }
    return pos && !escape;
}

// Decode one received SMS-DELIVER PDU. Never interpret arbitrary message
// content as command framing, and never expose stored outgoing messages.
static inline bool modem27_sms(const char *response, modem27_message_t *m)
{
    const char *h = strstr(response, "+CMGR:");
    unsigned status;
    char comma;
    if (!h || sscanf(h, "+CMGR: %1u%c", &status, &comma) != 2 || comma != ',' || status > 1) return false;
    const char *hex = strstr(h, "\r\n");
    if (!hex) return false;
    hex += 2;
    uint8_t b[192];
    size_t n = strcspn(hex, "\r\n");
    if (!modem27_unhex(hex, n, b, sizeof(b))) return false;
    n /= 2;
    size_t i = 1 + b[0]; // SMSC
    if (i + 3 > n || (b[i] & 3) != 0) return false;
    bool udhi = b[i++] & 64;
    unsigned digits = b[i++], toa = b[i++];
    unsigned len = (digits + 1) / 2;
    if (!digits || digits > 20 || i + len + 10 > n) return false;
    if ((toa & 0x70) == 0x50) {
        if (!modem27_gsm7(m->from, sizeof(m->from), b + i, len, 0, digits * 4 / 7)) return false;
    } else {
        unsigned pos = 0;
        if ((toa & 0x70) == 0x10) m->from[pos++] = '+';
        for (unsigned j = 0; j < digits; ++j) {
            unsigned d = (b[i+j/2] >> ((j & 1) * 4)) & 15;
            if (d > 9) return false;
            m->from[pos++] = '0' + d;
        }
        m->from[pos] = 0;
    }
    i += len + 1; // skip originator & protocol id
    unsigned dcs = b[i++];
    i += 7; // timestamp
    unsigned udl = b[i++];
    if (i >= n || (dcs & 0xe0) || n - i > 140) return false;
    unsigned skip = udhi ? 1 + b[i] : 0;
    if (skip >= n - i) return false;
    m->unread = status == 0;
    if ((dcs & 12) == 8 && udl == n - i)
        return modem27_ucs2(m->text, sizeof(m->text), b + i + skip, udl - skip);
    return !(dcs & 12) && (7 * udl + 7) / 8 == n - i &&
           modem27_gsm7(m->text, sizeof(m->text), b + i, n - i, (8 * skip + 6) / 7, udl);
}

static inline bool modem27_ussd(const char *response, char *dst, size_t cap)
{
    const char *h = strstr(response, "+CUSD:");
    int start = 0;
    unsigned mode;
    if (!h || sscanf(h, "+CUSD: %1u , \"%n", &mode, &start) != 1 || mode > 1 || !start) return false;
    const char *p = h + start, *end = strchr(p, '"');
    if (!end || end == p) return false;
    size_t n = end - p;
    unsigned dcs = 15;
    if (end[1] == ',' && sscanf(end+2, "%3u", &dcs) != 1) return false;
    uint8_t bytes[192];
    if ((dcs == 72 || dcs == 8 || dcs == 17) ||
        (n >= 8 && n % 4 == 0 && p[0] == '0' && (p[1] == '4' || p[1] == '0') &&
         strspn(p, "0123456789ABCDEFabcdef") == n)) {
        return modem27_unhex(p, n, bytes, sizeof(bytes)) && modem27_ucs2(dst, cap, bytes, n/2);
    }
    if (n >= cap) return false;
    // Accept ASCII or validated UTF-8 (some devices return decoded Cyrillic).
    for (size_t i = 0; i < n; ++i) {
        unsigned c = (uint8_t)p[i];
        if (c < 128) continue;
        unsigned extra = c >= 0xe0 ? 2 : 1;
        if (c < 0xc2 || c > 0xef || i + extra >= n) return false;
        unsigned second = (uint8_t)p[i+1];
        if ((c == 0xe0 && second < 0xa0) || (c == 0xed && second >= 0xa0)) return false;
        while (extra--) if ((p[++i] & 0xc0) != 0x80) return false;
    }
    memcpy(dst, p, n);
    dst[n] = 0;
    return true;
}

// Forward only a currency amount to the optional bot, never sender details,
// a phone number, access codes, or arbitrary operator text.
static inline bool modem27_amount(const char *p, char *out, size_t size)
{
    const char *begin = p;
    while (*p) {
        if (strchr("0123456789-", *p) == NULL) { ++p; continue; }
        const char *start = p;
        if (*p == '-') ++p;
        size_t whole = strspn(p, "0123456789");
        p += whole;
        size_t fraction = 0;
        if ((*p == '.' || *p == ',') && p[1] >= '0' && p[1] <= '9') {
            fraction = strspn(++p, "0123456789");
            p += fraction;
        }
        if (!whole || whole > 7 || fraction > 2 ||
            (start > begin && strchr("+0123456789.,", start[-1]))) continue;
        size_t n = p - start;
        p += strspn(p, " \t");
        if (strncmp(p, "руб", 6) && strncmp(p, "РУБ", 6) && strncmp(p, "₽", 3) &&
            strncmp(p, "RUB", 3) && strncmp(p, "р.", 3)) continue;
        if (n + 5 > size) return false;
        memcpy(out, start, n);
        memcpy(out + n, " RUB", 5);
        return true;
    }
    return false;
}

static inline bool modem27_cesq(const char *reply, modem27_radio_t *r)
{
    unsigned q, p;
    const char *h = strstr(reply, "+CESQ:");
    if (!h || sscanf(h, "+CESQ: %*3u , %*3u , %*3u , %*3u , %3u , %3u", &q, &p) != 2) return false;
    if (q <= 34) r->rsrq_x2 = (int)q - 40;
    if (p <= 97) r->rsrp = (int)p - 141;
    return q <= 34 || p <= 97;
}

static inline bool modem27_qcsq(const char *reply, modem27_radio_t *r)
{
    int p, s, q;
    const char *h = strstr(reply, "+QCSQ:");
    if (!h || sscanf(h, "+QCSQ: \"LTE\" , %*4d , %4d , %4d , %4d", &p, &s, &q) != 3) return false;
    if (p < -145 || p > -40 || q < -30 || q > 0 || s < 0 || s > 250) return false;
    r->rsrp = p;
    r->rsrq_x2 = q * 2;
    r->sinr_x5 = s - 100;
    return true;
}

static inline uint64_t modem27_band_mask(const char *reply)
{
    const char *h = strstr(reply, "+QCFG:");
    int start = 0;
    if (h) sscanf(h, "+QCFG: \"band\" , %*18[0-9a-fA-FxX] , %n", &start);
    if (!start) return 0;
    h += start;
    if (h[0] == '0' && (h[1] == 'x' || h[1] == 'X')) h += 2;
    uint64_t val = 0;
    unsigned n = 0;
    while (modem27_hex(*h) >= 0) {
        if (++n > 16) return 0;
        val = (val << 4) | modem27_hex(*h++);
    }
    return *h == ',' ? val : 0;
}
