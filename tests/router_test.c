// Run tests/run.sh on a host with a C11 compiler.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <arpa/inet.h>
#include "captive_dns.h"
#include "router_settings.h"

static void test_captive_dns(void)
{
    const uint8_t query[] = {
        0xab, 0xcd, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1,
        3, 'a', 'p', '1', 4, 't', 'e', 's', 't', 0, 0, 1, 0, 1,
        0, 0, 41, 4, 208, 0, 0, 0, 0, 0, 0 // EDNS OPT
    };
    const size_t end = sizeof(query) - 11;
    const uint32_t ip = inet_addr("192.168.4.1");
    const uint8_t answer[] = {192, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 168, 4, 1};
    uint8_t buf[512];
    for (int edns = 0; edns <= 1; ++edns) {
        for (int t = 0; t < 3; ++t) {
            const uint8_t types[] = {1, 28, 65}; // A, AAAA, HTTPS
            memcpy(buf, query, sizeof(query));
            buf[11] = edns;
            buf[end - 3] = types[t];
            size_t len = captive_dns_reply(buf, edns ? sizeof(query) : end, sizeof(buf), ip);
            size_t after_answer = end + (t == 0 ? sizeof(answer) : 0);
            assert(len == after_answer + (edns ? 11 : 0));
            assert(buf[0] == 0xab && buf[1] == 0xcd && (buf[2] & 0x80) && !(buf[3] & 0xf));
            assert(buf[5] == 1 && buf[7] == (t == 0) && buf[9] == 0 && buf[11] == edns);
            assert(buf[end - 3] == types[t]);
            if (t == 0) assert(memcmp(buf + end, answer, sizeof(answer)) == 0);
            if (edns) assert(buf[after_answer + 2] == 41);
            assert(captive_dns_reply(buf, len, sizeof(buf), ip) == 0);
        }
    }
    memcpy(buf, query, sizeof(query));
    buf[11] = 0;
    for (size_t i = 0; i < end; i++) assert(!captive_dns_reply(buf, i, sizeof(buf), ip));
    assert(!captive_dns_reply(buf, end, end + 15, ip));
}

static void test_settings(void)
{
    char url[32];
    format_web_url(url, sizeof(url), inet_addr("192.168.4.1"), 80);
    assert(strcmp(url, "http://192.168.4.1/") == 0);
    format_web_url(url, sizeof(url), inet_addr("255.255.255.255"), 65535);
    assert(strcmp(url, "http://255.255.255.255:65535/") == 0);
    format_web_endpoint(url,sizeof(url),inet_addr("192.168.4.1"),443,true);
    assert(!strcmp(url,"https://192.168.4.1/"));
    format_web_endpoint(url,sizeof(url),inet_addr("255.255.255.255"),8443,true);
    assert(!strcmp(url,"https://255.255.255.255:8443/"));
    assert(valid_static_ipv4("192.168.1.4", "255.255.255.0", "192.168.1.1"));
    assert(!valid_static_ipv4("0.0.0.0", "255.255.255.0", "192.168.1.1"));
    assert(!valid_static_ipv4("192.168.1.4", "255.0.255.0", "192.168.1.1"));
    assert(!valid_static_ipv4("192.168.1.4", "255.255.255.0", ""));
    assert(!valid_static_ipv4("192.168.1.4", "255.255.255.0", "192.168.1.256"));
    assert(!valid_static_ipv4("10.0.0.255", "255.255.255.0", "10.0.0.1"));
    assert(!valid_static_ipv4("10.0.0.1", "255.255.255.0", "10.0.0.1"));
    assert(!valid_static_ipv4("10.0.0.2", "255.255.255.0", "10.0.1.1"));
    assert(valid_static_ipv4("10.0.0.2", "255.255.255.0", "0.0.0.0"));
    assert(!valid_static_ipv4("10.1", "255.255.255.0", "10.0.0.1"));
    assert(valid_ap_ipv4("192.168.4.254"));
    assert(!valid_ap_ipv4("192.168.4.0") && !valid_ap_ipv4("192.168.4.255"));
    assert(!ap_subnet_changed("192.168.4.1", "192.168.4.2"));
    assert(ap_subnet_changed("192.168.4.1", "192.168.5.1"));
    assert(ap_subnet_changed("192.168.4.1", "10.168.4.1"));
    uint8_t ssid[32];
    const char full[] = "0123456789abcdef0123456789abcdef";
    assert(copy_wifi_ssid(ssid, full) == sizeof(ssid));
    assert(memcmp(ssid, full, sizeof(ssid)) == 0);
    assert(copy_wifi_ssid(ssid, "AP") == 2 && ssid[2] == 0);
}

int main(void)
{
    test_captive_dns();
    test_settings();
    puts("Router tests passed");
}
