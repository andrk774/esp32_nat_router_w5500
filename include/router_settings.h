#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>

static inline void format_web_endpoint(char *out, size_t size, uint32_t ip, uint16_t port, bool tls)
{
    const uint8_t *addr = (const uint8_t *)&ip;
    char suffix[7] = "";
    if (port != (tls ? 443 : 80)) snprintf(suffix, sizeof(suffix), ":%u", port);
    snprintf(out, size, "%s://%u.%u.%u.%u%s/", tls ? "https" : "http", addr[0], addr[1], addr[2], addr[3], suffix);
}

static inline void format_web_url(char *out, size_t size, uint32_t ip, uint16_t port)
{
    format_web_endpoint(out, size, ip, port, false);
}

// lwIP accepts abbreviated addresses such as "10.1". Require a complete
// dotted decimal address and do subnet arithmetic in host byte order.
static inline bool parse_ipv4(const char *str, uint32_t *host)
{
    struct in_addr addr;
    char canonical[16];
    if (inet_pton(AF_INET, str, &addr) != 1 ||
        !inet_ntop(AF_INET, &addr, canonical, sizeof(canonical)) ||
        strcmp(str, canonical)) return false;
    *host = ntohl(addr.s_addr);
    return true;
}

static inline bool valid_host(uint32_t ip, uint32_t host_mask)
{
    if (!(ip >> 24) || (ip >> 24) == 127 || (ip >> 24) >= 224) return false;
    uint32_t part = ip & host_mask;
    return host_mask <= 1 || (part != 0 && part != host_mask);
}

static inline bool valid_static_ipv4(const char *ip, const char *mask, const char *gateway)
{
    uint32_t addr, netmask, gw;
    if (!parse_ipv4(ip, &addr) || !parse_ipv4(mask, &netmask) || !netmask ||
        !parse_ipv4(gateway, &gw)) return false;
    uint32_t host_mask = ~netmask;
    if ((host_mask & (host_mask + 1)) || !valid_host(addr, host_mask)) return false;
    return !gw || (valid_host(gw, host_mask) && addr != gw && ((gw ^ addr) & netmask) == 0);
}

static inline bool valid_ap_ipv4(const char *ip)
{
    uint32_t addr;
    return parse_ipv4(ip, &addr) && valid_host(addr, 0xff);
}

static inline bool ap_subnet_changed(const char *old_ip, const char *new_ip)
{
    uint32_t old_addr, new_addr;
    return parse_ipv4(old_ip, &old_addr) && parse_ipv4(new_ip, &new_addr) &&
           (old_addr >> 8) != (new_addr >> 8);
}

// ESP-IDF stores an SSID in 32 bytes, with no terminator at maximum length.
static inline uint8_t copy_wifi_ssid(uint8_t dst[32], const char *ssid)
{
    size_t n = strlen(ssid);
    if (n > 32) n = 32;
    memset(dst, 0, 32);
    memcpy(dst, ssid, n);
    return (uint8_t)n;
}
