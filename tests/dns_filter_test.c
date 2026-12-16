// Host tests for the DNS policy and wire format, without lwIP or FreeRTOS.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../main/dns_filter_core.h"

static void test_domains(void)
{
    const char *rules = " \tAds.Example.\r\n\n test.example.org \r\n";
    assert(dns_valid_list(""));
    assert(dns_valid_list(rules));
    assert(dns_valid_list("xn--e1afmkfd.xn--p1ai"));
    assert(dns_blocked_name("ADS.example", rules));
    assert(dns_blocked_name("a.b.ads.example", rules));
    assert(dns_blocked_name("test.example.org", rules));
    assert(!dns_blocked_name("badads.example", rules));
    assert(!dns_blocked_name("ads.example.org", rules));
    assert(!dns_blocked_name("example.org", rules));
    assert(!dns_blocked_name("", rules));
    assert(dns_blocked_name("DoUbLeClIcK.net", ""));
    assert(!dns_blocked_name("doubleclick.net", NULL));
    assert(dns_blocked_name("pagead2.googlesyndication.com", rules));
    assert(!dns_blocked_name("notdoubleclick.net", ""));
    assert(!dns_blocked_name("google.com", rules));

    const char *invalid[] = {
        NULL, ".", "..", ".example", "a..b", "abc..", "a-.b", "-a.b", "a.-b",
        "a.b-", "https://example.org", "*.example.org", "a.b\nc d", "a.b,c.d",
        "<script>", "a#test", "a/b", "a.b:80"
    };
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); i++)
        assert(!dns_valid_list(invalid[i]));

    char list[DNS_FILTER_DOMAINS_MAX + 2];
    memset(list, '\n', sizeof(list));
    list[DNS_FILTER_DOMAINS_MAX + 1] = '\0';
    assert(!dns_valid_list(list));
    list[DNS_FILTER_DOMAINS_MAX] = '\0';
    assert(dns_valid_list(list));
    memset(list, 'a', 255);
    list[63] = list[127] = list[191] = '.';
    list[253] = '\0';
    assert(dns_valid_list(list));
    list[253] = 'a';
    list[254] = '\0';
    assert(!dns_valid_list(list));
    list[63] = 'a';
    list[64] = '\0';
    assert(!dns_valid_list(list));
}

static const uint8_t request[] = {
    0x12, 0x34, 1, 0x30, 0, 1, 0, 0, 0, 0, 0, 1,
    3, 'A', 'd', 's', 7, 'E', 'x', 'a', 'm', 'p', 'l', 'e', 0, 0, 1, 0, 1,
    0, 0, 41, 16, 0, 0, 0, 0x80, 0, 0, 4, 0, 12, 0, 0 // EDNS OPT with padding
};
enum { QUESTION_END = sizeof(request) - 15 };

static void test_packets(void)
{
    uint8_t data[sizeof(request)];
    char name[254];
    for (int edns = 0; edns <= 1; ++edns) {
        const uint8_t types[] = {1, 28, 65}; // A, AAAA, HTTPS
        for (size_t i = 0; i < sizeof(types); ++i) {
            memcpy(data, request, sizeof(request));
            data[11] = edns;
            data[QUESTION_END - 3] = types[i];
            size_t len = edns ? sizeof(request) : QUESTION_END;
            assert(dns_query(data, len, name) == QUESTION_END);
            assert(strcmp(name, "Ads.Example") == 0);
            assert(dns_blocked_name(name, "ads.example"));
            if (edns) assert(dns_read16(data + QUESTION_END + 3) == DNS_UDP_MAX);
            size_t out = dns_error(data, QUESTION_END, DNS_NXDOMAIN);
            assert(out == QUESTION_END + (edns ? 11 : 0));
            assert(dns_read16(data) == 0x1234 && data[2] == 0x81);
            assert(data[3] == 0x93); // RA, CD, NXDOMAIN; never assert AD
            assert(!memcmp(data + 4, request + 4, 7) && data[11] == edns);
            assert(data[QUESTION_END - 3] == types[i]);
            if (edns) {
                assert(data[QUESTION_END + 2] == 41);
                assert(dns_read16(data + QUESTION_END + 7) == 0x8000);
                assert(dns_read16(data + QUESTION_END + 9) == 0);
            }
            assert(dns_query(data, out, name) == 0);
        }
    }

    memcpy(data, request, sizeof(request));
    for (size_t i = 0; i < sizeof(request); ++i)
        assert(!dns_query(data, i, name));
    const uint8_t malformed[][2] = {
        {2, 0x80}, {2, 0x08}, {5, 2}, {7, 1}, {9, 1}, {11, 0}, {11, 2},
        {12, 0xc0}, {12, 64}, {13, 0}, {13, '.'}, {QUESTION_END - 1, 2},
        {QUESTION_END, 1}, {QUESTION_END + 2, 42}, {QUESTION_END + 10, 3}
    };
    for (size_t i = 0; i < sizeof(malformed)/sizeof(*malformed); ++i) {
        memcpy(data, request, sizeof(request));
        data[malformed[i][0]] = malformed[i][1];
        assert(!dns_query(data, sizeof(data), name));
    }

    // The longest wire-format name uses 255 octets including the root.
    uint8_t full[12 + 256 + 4];
    memcpy(full, request, 12);
    full[11] = 0;
    memset(full + 12, 'x', 256);
    full[12] = full[76] = full[140] = 63;
    full[204] = 62;
    memcpy(full + 267, "\0\0\1\0\1", 5);
    assert(!dns_query(full, sizeof(full), name));
    full[204] = 61;
    memcpy(full + 266, "\0\0\1\0\1", 5);
    assert(dns_query(full, sizeof(full) - 1, name) == sizeof(full) - 1);
    assert(strlen(name) == 253);
}

static void test_forwarding(void)
{
    uint8_t reply[sizeof(request)], failure[sizeof(request)];
    memcpy(reply, request, sizeof(reply));
    memcpy(failure, request, sizeof(failure));
    size_t size = dns_error(failure, QUESTION_END, DNS_SERVFAIL);
    assert(size == QUESTION_END + 11 && failure[3] == 0x92);
    dns_write16(reply, 0xbeef);
    assert(!dns_reply_matches(reply, sizeof(reply), 0xbeef, failure, QUESTION_END));
    reply[2] |= 0x80;
    assert(dns_reply_matches(reply, sizeof(reply), 0xbeef, failure, QUESTION_END));
    assert(!dns_reply_matches(reply, sizeof(reply), 0x1234, failure, QUESTION_END));
    assert(!dns_reply_matches(reply, QUESTION_END - 1, 0xbeef, failure, QUESTION_END));
    reply[13] = 'b';
    assert(!dns_reply_matches(reply, sizeof(reply), 0xbeef, failure, QUESTION_END));
    reply[13] = 'A';
    reply[QUESTION_END - 3] = 28;
    assert(!dns_reply_matches(reply, sizeof(reply), 0xbeef, failure, QUESTION_END));
}

int main(void)
{
    test_domains();
    test_packets();
    test_forwarding();
    puts("DNS filter tests passed");
}
