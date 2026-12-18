/* DNS policy and wire format shared with host tests.
 */
#pragma once

#include <string.h>
#include <strings.h>
#include "dns_filter.h"

enum {
    DNS_HEADER = 12,
    DNS_QUESTION_MAX = DNS_HEADER + 255 + 4,  // wire name, QTYPE and QCLASS
    DNS_OPT_SIZE = 11,
    DNS_UDP_MAX = 1232,  // conservative EDNS size to avoid IP fragmentation
    DNS_SERVFAIL = 2,
    DNS_NXDOMAIN = 3,
};

// Scan one line without modifying the caller's settings.
static inline size_t dns_next_domain(const char **list, const char **domain)
{
    const char *start = *list;
    const char *end = start + strcspn(start, "\r\n");
    *list = end + (*end != '\0');
    while (start < end && (*start == ' ' || *start == '\t')) ++start;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) --end;
    if (end - start > 1 && end[-1] == '.') --end;
    *domain = start;
    return end - start;
}

static inline bool dns_valid_list(const char *list)
{
    if (!list || strlen(list) > DNS_FILTER_DOMAINS_MAX) return false;
    while (*list) {
        const char *domain;
        size_t len = dns_next_domain(&list, &domain);
        if (!len) continue;
        if (len > 253) return false;
        size_t label = 0;
        for (size_t i = 0; i < len; ++i) {
            char c = domain[i];
            if (c == '.') {
                if (!label || domain[i - 1] == '-') return false;
                label = 0;
                continue;
            }
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || (label && c == '-'))) return false;
            if (++label > 63) return false;
        }
        if (!label || domain[len - 1] == '-') return false;
    }
    return true;
}

static inline bool dns_list_matches(const char *name, const char *list)
{
    size_t n = strlen(name);
    while (*list) {
        const char *domain;
        size_t len = dns_next_domain(&list, &domain);
        if (len && len <= n && (len == n || name[n - len - 1] == '.') &&
            !strncasecmp(name + n - len, domain, len)) return true;
    }
    return false;
}

static inline bool dns_blocked_name(const char *name, const char *custom)
{
    static const char builtin[] =
        "doubleclick.net\ndoubleclick.com\ngoogleadservices.com\n"
        "googlesyndication.com\ngoogletagservices.com\nadservice.google.com\n"
        "admob.com\namazon-adsystem.com\nads.yahoo.com\nads.msn.com\n"
        "adnxs.com\nadsrvr.org\nadform.net\nadroll.com\nadcolony.com\n"
        "criteo.com\ncriteo.net\nmoatads.com\nopenx.net\npubmatic.com\n"
        "rubiconproject.com\ntaboola.com\noutbrain.com\nunityads.unity3d.com\n"
        "adfox.ru\nan.yandex.ru\nad.mail.ru";
    return custom && (dns_list_matches(name, builtin) || dns_list_matches(name, custom));
}

// Starter categories, independent of the optional advertising/custom list.
// A rule matches a whole domain and its subdomains, never arbitrary substrings.
enum {
    DNS_ADULT = 1, DNS_BETTING = 2, DNS_SOCIAL = 4, DNS_GAMES = 8, DNS_VIDEO = 16,
    DNS_CATEGORIES = DNS_ADULT | DNS_BETTING | DNS_SOCIAL | DNS_GAMES | DNS_VIDEO
};

static inline bool dns_parental_blocked(const char *name, uint8_t categories)
{
    static const struct { uint8_t bit; const char *rules; } lists[] = {
        {DNS_ADULT,
            "pornhub.com\nxvideos.com\nxnxx.com\nxhamster.com\nredtube.com\nyouporn.com\n"
            "chaturbate.com\nonlyfans.com\nstripchat.com\nspankbang.com\nrule34.xxx\n"
            "livejasmin.com\nbongacams.com\nporntube.com\nbrazzers.com"},
        {DNS_BETTING,
            "bet365.com\n1xbet.com\npokerstars.com\nbetfair.com\nfanduel.com\n"
            "draftkings.com\nstake.com\nfon.bet\nfonbet.ru\nwinline.ru\nleon.ru\n"
            "liga-stavok.ru\nbetcity.ru\npari.ru\nbetmgm.com\nwilliamhill.com"},
        {DNS_SOCIAL,
            "facebook.com\nfbcdn.net\ninstagram.com\ncdninstagram.com\ntiktok.com\n"
            "tiktokcdn.com\ntiktokv.com\nsnapchat.com\ntwitter.com\nx.com\ntwimg.com\n"
            "threads.net\nreddit.com\nredd.it\nvk.com\nvk.ru\nuserapi.com\nok.ru\n"
            "discord.com\ndiscord.gg\ndiscordapp.com\npinterest.com\ntumblr.com"},
        {DNS_GAMES,
            "roblox.com\nrbxcdn.com\nsteampowered.com\nsteamcommunity.com\nsteamcontent.com\n"
            "epicgames.com\nfortnite.com\nminecraft.net\nmojang.com\nriotgames.com\n"
            "battle.net\nblizzard.com\nxboxlive.com\nplaystation.net\npoki.com\ncrazygames.com"},
        {DNS_VIDEO,
            "youtube.com\nyoutu.be\nyoutube-nocookie.com\ngooglevideo.com\nytimg.com\n"
            "youtubei.googleapis.com\nyoutubekids.com\ntwitch.tv\nttvnw.net\nnetflix.com\n"
            "nflxvideo.net\nvimeo.com\nrutube.ru\nkinopoisk.ru\nivi.ru\nvkvideo.ru"}
    };
    for (size_t i = 0; i < sizeof(lists)/sizeof(lists[0]); ++i)
        if ((categories & lists[i].bit) && dns_list_matches(name, lists[i].rules)) return true;
    return false;
}

static inline uint16_t dns_read16(const uint8_t *p)
{
    return (uint16_t)p[0] << 8 | p[1];
}

static inline void dns_write16(uint8_t *p, uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value;
}

// Accept a single ordinary IN question, optionally followed by an EDNS OPT.
// Return the end of the question, or 0 on an unsupported/malformed datagram.
static inline size_t dns_query(uint8_t *buf, size_t len, char name[254])
{
    if (len < DNS_HEADER || len > DNS_UDP_MAX || (buf[2] & 0xf8) ||
        dns_read16(buf + 4) != 1 || dns_read16(buf + 6) ||
        dns_read16(buf + 8) || dns_read16(buf + 10) > 1) return 0;

    size_t pos = DNS_HEADER, n = 0;
    while (pos < len && buf[pos]) {
        // The first name has no preceding labels to compress against.
        size_t label = buf[pos++];
        if (label > 63 || label > len - pos || n + (n != 0) + label > 253) return 0;
        if (n) name[n++] = '.';
        for (size_t i = 0; i < label; ++i) {
            uint8_t c = buf[pos++];
            if (!c || c == '.') return 0;
            name[n++] = c;
        }
    }
    name[n] = '\0';
    if (len - pos < 5 || dns_read16(buf + pos + 3) != 1) return 0;
    pos += 5; // terminating root label, QTYPE and QCLASS

    if (!buf[11]) return len == pos ? pos : 0;
    uint8_t *opt = buf + pos;
    if (len - pos < DNS_OPT_SIZE || opt[0] || dns_read16(opt + 1) != 41 ||
        dns_read16(opt + 9) != len - pos - DNS_OPT_SIZE) return 0;
    if (dns_read16(opt + 3) > DNS_UDP_MAX) dns_write16(opt + 3, DNS_UDP_MAX);
    return pos;
}

// Build an error from a validated query. Retain its question and replace any
// EDNS options with an empty OPT advertising our own limit and echoing DO.
static inline size_t dns_error(uint8_t *buf, size_t end, uint8_t rcode)
{
    buf[2] = 0x80 | (buf[2] & 1); // QR, RD
    buf[3] = 0x80 | (buf[3] & 0x10) | rcode; // RA, CD
    if (!buf[11]) return end;
    uint8_t *opt = buf + end;
    dns_write16(opt + 3, DNS_UDP_MAX);
    opt[5] = opt[6] = opt[8] = opt[9] = opt[10] = 0;
    opt[7] &= 0x80;
    return end + DNS_OPT_SIZE;
}

static inline bool dns_reply_matches(const uint8_t *reply, size_t len, uint16_t id,
                                     const uint8_t *query, size_t end)
{
    return len >= end && len <= DNS_UDP_MAX && dns_read16(reply) == id &&
           (reply[2] & 0xf8) == 0x80 && dns_read16(reply + 4) == 1 &&
           !memcmp(reply + DNS_HEADER, query + DNS_HEADER, end - DNS_HEADER);
}
