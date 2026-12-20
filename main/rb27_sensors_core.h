// Wire formats and pure helpers, shared between the S3 and the host tests.
#pragma once
#include <string.h>
#include "rb27_sensors.h"
#include "cJSON.h"

typedef struct {
    uint8_t version, gps, share_gps, contact, rtu, slave, function, leak;
    uint16_t reg;
    uint8_t esp[6], ble[6];
    uint8_t ds, pms;
} sensor_cfg_t;
#define SENSOR_V2_SIZE offsetof(sensor_cfg_t, ds)
_Static_assert(SENSOR_V2_SIZE == 22, "legacy sensor layout changed");

static inline sensor_cfg_t sensor_defaults(void)
{
    return (sensor_cfg_t){.version = 3, .slave = 1, .function = 4};
}

static inline uint64_t sensor_pins(const sensor_cfg_t *cfg)
{
    return (cfg->gps || cfg->pms ? SENSOR_GPS : 0) | (cfg->ds ? SENSOR_DS : 0) | (cfg->contact ? SENSOR_CASE : 0) |
           (cfg->rtu ? SENSOR_RTU : 0) | (cfg->leak ? SENSOR_LEAK : 0);
}

static inline bool sensor_mac_set(const uint8_t mac[6])
{
    return memcmp(mac, (uint8_t[6]){0}, 6) != 0;
}

static inline bool sensor_valid(const sensor_cfg_t *cfg)
{
    // Byte 7 was reserved and always zero on 2.9.
    return ((cfg->version == 1 && !cfg->leak) || (cfg->version >= 2 && cfg->version <= 3 && cfg->leak <= 1)) &&
           (cfg->version == 3 || (!cfg->ds && !cfg->pms)) &&
           cfg->ds <= 1 && cfg->pms <= 1 && !(cfg->gps && cfg->pms) &&
           cfg->gps <= 1 &&
           cfg->share_gps <= cfg->gps && cfg->contact <= 1 && cfg->rtu <= 1 &&
           cfg->slave && cfg->slave <= 247 && (cfg->function == 3 || cfg->function == 4) &&
           !(cfg->esp[0] & 1) && memcmp(cfg->ble, (uint8_t[]){255,255,255,255,255,255}, 6);
}

static inline int sensor_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static inline bool sensor_mac(const char *s, uint8_t mac[6])
{
    if (!s) return false;
    if (!*s) {
        memset(mac, 0, 6);
        return true;
    }
    if (strlen(s) != 17) return false;
    for (int i = 0; i < 6; i++) {
        int a = sensor_hex(s[3*i]), b = sensor_hex(s[3*i+1]);
        if (a < 0 || b < 0 || (i < 5 && s[3*i+2] != ':')) return false;
        mac[i] = a * 16 + b;
    }
    return sensor_mac_set(mac);
}

static inline bool sensor_parse(const cJSON *in, sensor_cfg_t *cfg)
{
    *cfg = sensor_defaults();
    const cJSON *ds = cJSON_GetObjectItemCaseSensitive(in, "ds");
    const cJSON *pms = cJSON_GetObjectItemCaseSensitive(in, "pms");
    if ((ds || pms) && (!cJSON_IsBool(ds) || !cJSON_IsBool(pms))) return false;
    cfg->ds = cJSON_IsTrue(ds);
    cfg->pms = cJSON_IsTrue(pms);
    const cJSON *leak = cJSON_GetObjectItemCaseSensitive(in, "leak");
    if (leak && !cJSON_IsBool(leak)) return false;
    cfg->leak = cJSON_IsTrue(leak);
    const struct { const char *key; uint8_t *out; } flags[] = {
        {"gps",&cfg->gps}, {"shareGps",&cfg->share_gps},
        {"contact",&cfg->contact}, {"rtu",&cfg->rtu}
    };
    for (unsigned i = 0; i < sizeof(flags)/sizeof(*flags); i++) {
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(in, flags[i].key);
        if (!cJSON_IsBool(j)) return false;
        *flags[i].out = cJSON_IsTrue(j);
    }
    static const char *const keys[] = {"slave","function","reg"};
    int values[3];
    for (int i = 0; i < 3; i++) {
        const cJSON *j = cJSON_GetObjectItemCaseSensitive(in, keys[i]);
        if (!cJSON_IsNumber(j) || j->valueint != j->valuedouble ||
            j->valueint < 0 || j->valueint > (i == 2 ? 65535 : 255)) return false;
        values[i] = j->valueint;
    }
    cfg->slave = values[0];
    cfg->function = values[1];
    cfg->reg = values[2];
    return sensor_mac(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"espMac")),cfg->esp) &&
           sensor_mac(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"bleMac")),cfg->ble) &&
           sensor_valid(cfg);
}

typedef struct {
    int64_t changed_ms, sampled_ms;
    bool last, open, stable;
} sensor_contact_t;

static inline bool sensor_debounce(sensor_contact_t *c, bool open, int64_t now)
{
    if (open != c->last || !sensor_fresh(c->sampled_ms, now, 250)) {
        c->last = open;
        c->changed_ms = now;
        c->stable = false;
    }
    c->sampled_ms = now;
    if (now - c->changed_ms < 100) return false;
    bool event = open != c->open;
    c->open = open;
    c->stable = true;
    return event;
}

// NMEA DDMM.mmmm / DDDMM.mmmm. Reject signs, exponents and out-of-range minutes.
static inline bool sensor_coord(const char *s, const char *hemi, bool lat, double *out)
{
    int n = lat ? 2 : 3;
    if (!*hemi || hemi[1] || (*hemi != (lat ? 'N' : 'E') && *hemi != (lat ? 'S' : 'W')))
        return false;
    int deg = 0, minutes = 0;
    for (int i = 0; i < n + 2; i++, s++) {
        if (*s < '0' || *s > '9') return false;
        if (i < n) deg = deg * 10 + *s - '0';
        else minutes = minutes * 10 + *s - '0';
    }
    int fraction = 0, scale = 1;
    if (*s == '.') {
        if (!*++s) return false;
        while (*s) {
            if (*s < '0' || *s > '9' || scale >= 100000000) return false;
            fraction = fraction * 10 + *s++ - '0';
            scale *= 10;
        }
    }
    if (*s || minutes >= 60) return false;
    double decimal = deg + (minutes + fraction / (double)scale) / 60;
    if (decimal > (lat ? 90 : 180)) return false;
    *out = (*hemi == 'S' || *hemi == 'W') ? -decimal : decimal;
    return true;
}

// 1 valid fix, -1 explicit loss of fix, 0 unrelated or malformed sentence.
static inline int sensor_rmc(const char *s, double *lat, double *lon, double *speed)
{
    if (strncmp(s,"$G",2) || !strchr("PNL",s[2]) || !s[2] || strncmp(s+3,"RMC,",4)) return 0;
    const char *star = strchr(s+7,'*');
    char fields[96];
    if (!star || star - (s+7) >= (int)sizeof(fields) || strlen(star+1) != 2) return 0;
    unsigned checksum = 0;
    for (const char *p = s+1; p < star; p++) checksum ^= (uint8_t)*p;
    if (sensor_hex(star[1]) != (int)(checksum >> 4) ||
        sensor_hex(star[2]) != (int)(checksum & 15)) return 0;
    size_t size = star - (s+7);
    memcpy(fields, s+7, size);
    fields[size] = 0;
    char *p = fields, *part[6];
    for (int i = 0; i < 6; i++) {
        if (!p) return 0;
        part[i] = p;
        p = strchr(p,',');
        if (p) *p++ = 0;
    }
    if (!strcmp(part[1], "V")) return -1;
    *speed = -1;
    if (p && *p >= '0' && *p <= '9') {
        int knots = 0, scale = 1;
        bool decimal = false;
        while (*p && *p != ',' && knots < 10000000) {
            if (*p == '.' && !decimal) decimal = true;
            else if (*p >= '0' && *p <= '9' && scale < 1000000) {
                knots = knots * 10 + *p - '0';
                if (decimal) scale *= 10;
            } else break;
            ++p;
        }
        if ((!*p || *p == ',') && knots <= 1000 * scale) *speed = 1.852 * knots / scale;
    }
    return !strcmp(part[1], "A") && sensor_coord(part[2],part[3],true,lat) &&
           sensor_coord(part[4],part[5],false,lon);
}

static inline uint16_t sensor_crc(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xffff;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ ((crc & 1) ? 0xa001 : 0);
    }
    return crc;
}

static inline void sensor_query(uint8_t p[8], uint8_t id, uint8_t fn, uint16_t reg)
{
    p[0] = id;
    p[1] = fn;
    p[2] = reg >> 8;
    p[3] = reg;
    p[4] = 0;
    p[5] = 1;
    uint16_t crc = sensor_crc(p,6);
    p[6] = crc;
    p[7] = crc >> 8;
}

static inline int sensor_register(const uint8_t *p, size_t n, uint8_t id, uint8_t fn)
{
    return n == 7 && p[0] == id && p[1] == fn && p[2] == 2 && !sensor_crc(p,n) ?
           p[3] * 256 + p[4] : -1;
}

typedef struct { int16_t centi_c, centi_rh, pct; } sensor_env_t;

// BTHome v2, clear-text environmental subset. Both transports use BLE AD
// framing. Reject unsupported objects rather than guessing their lengths.
static inline bool sensor_bthome(const uint8_t *p, size_t n, sensor_env_t *out)
{
    if (!n || (*p != 0x40 && *p != 0x44)) return false;
    sensor_env_t v = {INT16_MIN,-1,-1};
    for (size_t i = 1; i < n;) {
        uint8_t id = p[i++];
        if (i >= n) return false;
        int raw = p[i++];
        if (id == 0 || id == 0x0c || id == 0x02 || id == 0x03 || id == 0x45) {
            if (id == 0) continue; // packet ID
            if (i >= n) return false;
            raw |= p[i++] << 8;
            if (id == 0x0c) continue; // voltage
        }
        if (id == 1 && raw <= 100) v.pct = raw;
        else if (id == 2 || id == 0x45) {
            int c = (int16_t)raw * (id == 2 ? 1 : 10);
            if (c < -6000 || c > 12500) return false;
            v.centi_c = c;
        } else if (id == 3 || id == 0x2e) {
            int rh = raw * (id == 3 ? 1 : 100);
            if (rh > 10000) return false;
            v.centi_rh = rh;
        } else return false;
    }
    if (v.centi_c == INT16_MIN && v.centi_rh < 0 && v.pct < 0) return false;
    *out = v;
    return true;
}

static inline bool sensor_ad(const uint8_t *p, size_t n, sensor_env_t *out)
{
    if (n > 31) return false;
    while (n) {
        size_t len = *p++;
        if (!len || len >= n) return false;
        if (len >= 4 && p[0] == 0x16 && p[1] == 0xd2 && p[2] == 0xfc)
            return sensor_bthome(p+3, len-3, out);
        n -= len+1;
        p += len;
    }
    return false;
}

// Plantower active-mode frame. Keep possible partial headers on a bad
// checksum or truncated frame. Report the atmospheric values, not CF=1.
typedef struct { uint8_t data[32], used; } pms_t;

static inline bool sensor_pm(pms_t *p, uint8_t byte, uint16_t pm[3])
{
    static const uint8_t header[] = {0x42, 0x4d, 0, 28};
    uint8_t *data = p->data;
    data[p->used++] = byte;
    while (p->used) {
        size_t n = p->used < sizeof(header) ? p->used : sizeof(header);
        if (!memcmp(data,header,n)) {
            if (p->used < sizeof(p->data)) return false;
            int sum = 0;
            for (int i = 0; i < 30; i++) sum += data[i];
            if (!data[29] && sum == (data[30] << 8 | data[31])) {
                p->used = 0;
                unsigned a = data[10] << 8 | data[11], b = data[12] << 8 | data[13];
                unsigned c = data[14] << 8 | data[15];
                if (a > b || b > c || c == UINT16_MAX) return false;
                pm[0] = a;
                pm[1] = b;
                pm[2] = c;
                return true;
            }
        }
        --p->used;
        memmove(data,data+1,p->used);
    }
    return false;
}
