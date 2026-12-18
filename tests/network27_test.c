// Pure policy and wire-format checks. No sockets or network access.
#include <assert.h>
#include <stdio.h>
#include "../main/dns_filter_core.h"
#include "../main/rb27_network.h"

static void categories(void)
{
    const struct { const char *name; unsigned category; } examples[] = {
        {"www.PornHub.COM", DNS_ADULT}, {"live.BET365.com", DNS_BETTING},
        {"m.vk.com", DNS_SOCIAL}, {"ROBLOX.com", DNS_GAMES},
        {"video.googlevideo.com", DNS_VIDEO}
    };
    for (unsigned mask = 0; mask <= DNS_CATEGORIES; ++mask) {
        for (unsigned i = 0; i < sizeof(examples)/sizeof(*examples); ++i)
            assert(dns_parental_blocked(examples[i].name, mask) ==
                   !!(examples[i].category & mask));
        assert(!dns_parental_blocked("notyoutube.com", mask));
        assert(!dns_parental_blocked("youtube.com.example.org", mask));
        assert(!dns_parental_blocked("example.org", mask));
        assert(!dns_parental_blocked("doubleclick.net", mask));
    }
    assert(dns_blocked_name("doubleclick.net", ""));
}

static void duckdns(void)
{
    const char *token = "01234567-89ab-cdef-0123-456789abcdef";
    assert(duckdns_valid("my-HOME-3", token));
    assert(duckdns_valid("a", token));
    const char *bad[] = {"", "-home", "home-", "a.b", "me.duckdns.org", "x&ip=evil",
                         "x@other", "domain%20", "foo/bar", "a\r\nb", "x,y"};
    for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) assert(!duckdns_valid(bad[i], token));
    char label[65];
    memset(label, 'a', 64);
    label[64] = 0;
    assert(!duckdns_valid(label, token));
    label[63] = 0;
    assert(duckdns_valid(label, token));
    assert(!duckdns_valid("home", ""));
    assert(!duckdns_valid("home", "01234567-89ab-cdef-0123-456789abcde&"));
    assert(!duckdns_valid("home", "0123456789abcdef0123456789abcdef0123"));
    assert(duckdns_ok((const uint8_t *)"OK\r\n", 4));
    assert(!duckdns_ok((const uint8_t *)"KO", 2));
    assert(!duckdns_ok((const uint8_t *)"OK\0more", 7));
    assert(!duckdns_ok(NULL, 0));
}

static void wol(void)
{
    uint8_t packet[WOL_PACKET_SIZE];
    const uint8_t expected[6] = {2,0xa1,0xfb,0x2c,0xd0,0xee};
    assert(sizeof(packet) == 102);
    assert(wol_build("02:a1:fB:2C:d0:EE", packet));
    for (unsigned i = 0; i < 6; ++i) assert(packet[i] == 0xff);
    for (unsigned i = 1; i <= 16; ++i) assert(!memcmp(packet + i*6, expected, 6));
    const char *bad[] = {NULL, "", "00:00:00:00:00:00", "ff:ff:ff:ff:ff:ff",
        "01:00:5e:01:02:03", "02:11:22:33:44:gg", "02:11:22:33:44:55x",
        "02:11:22:33:44:5", "02-11-22-33-44-55", "02:00:00:zz:00:01"};
    for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) assert(!wol_build(bad[i], packet));
}

int main(void)
{
    categories();
    duckdns();
    wol();
    puts("Network 2.7 policy and packet tests passed");
}
