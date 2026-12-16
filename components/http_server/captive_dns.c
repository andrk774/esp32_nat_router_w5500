#include "captive_dns.h"
#include <stdbool.h>
#include <string.h>

size_t captive_dns_reply(uint8_t *buf, size_t len, size_t capacity, uint32_t ap_ip)
{
    // Only standard queries with a single question and no answers or authorities.
    if (len < 12 || len > capacity || (buf[2] & 0xf8) ||
        buf[4] || buf[5] != 1 || buf[6] || buf[7] || buf[8] || buf[9]) return 0;

    size_t pos = 12;
    while (pos < len && buf[pos]) {
        size_t label = buf[pos++];
        if (label > 63 || label > len - pos) return 0;
        pos += label;
    }
    if (pos - 12 >= 255 || len - pos < 5) return 0;
    pos++; // QNAME terminator
    if (buf[pos + 2] || buf[pos + 3] != 1) return 0; // IN only
    bool ipv4 = buf[pos] == 0 && buf[pos + 1] == 1;
    pos += 4;

    // An OPT record belongs *after* the answer. Advertise our 512-byte UDP
    // limit, without echoing the client's options or EDNS flags.
    static const uint8_t opt[] = {0, 0, 41, 2, 0, 0, 0, 0, 0, 0, 0};
    bool edns = !buf[10] && buf[11] == 1 && len - pos >= sizeof(opt) &&
                !memcmp(buf + pos, opt, 3);
    static const uint8_t a_record[] = {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4};
    size_t extra = (ipv4 ? sizeof(a_record) + sizeof(ap_ip) : 0) + (edns ? sizeof(opt) : 0);
    if (capacity - pos < extra) return 0;

    buf[2] = 0x84 | (buf[2] & 1); // authoritative response, preserve RD
    buf[3] = 0; // NOERROR, empty answer for AAAA, HTTPS and other types
    buf[7] = ipv4;
    buf[10] = 0;
    buf[11] = edns;
    if (ipv4) {
        memcpy(buf + pos, a_record, sizeof(a_record));
        pos += sizeof(a_record);
        memcpy(buf + pos, &ap_ip, sizeof(ap_ip));
        pos += sizeof(ap_ip);
    }
    if (edns) {
        memcpy(buf + pos, opt, sizeof(opt));
        pos += sizeof(opt);
    }
    return pos;
}
