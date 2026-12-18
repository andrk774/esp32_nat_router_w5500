#pragma once

#include <stdint.h>
#include <string.h>
#include "rb_release.h"

#define RB_REPO "andrk774/esp32_nat_router_w5500"
#define RB_ASSETS "https://github.com/" RB_REPO "/releases/download"
#define RB_API "https://api.github.com/repos/" RB_REPO "/releases"
#define RB_TRAILER "RB27SIG1"
#define RB_TRAILER_MAX (72 + sizeof(RB_TRAILER))
#define RB_KEY_SIZE 91
#define RB_IMAGE_MAX (4U * 1024 * 1024)
#define RB_URL_MAX 3072

typedef struct {
    char tag[32];
    char url[180];
    size_t length;
    uint8_t digest[32];
} rb_asset_t;

static inline bool rb_hex(const char *hex, uint8_t *out, size_t size)
{
    if (!hex || strlen(hex) != size * 2) return false;
    for (size_t i = 0; i < size * 2; ++i) {
        const char *alphabet = "0123456789abcdefABCDEF";
        const char *p = strchr(alphabet, hex[i]);
        if (!p) return false;
        unsigned n = p - alphabet;
        if (n > 15) n -= 6;
        if (!(i & 1)) out[i / 2] = n << 4;
        else out[i / 2] |= n;
    }
    return true;
}

// Exact DER SubjectPublicKeyInfo prefix for an uncompressed P-256 public point.
// mbedTLS also parses and validates the point before it can be enrolled.
static inline bool rb_p256(const uint8_t *der)
{
    static const uint8_t prefix[] = {
        0x30,0x59,0x30,0x13,0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01,
        0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07,0x03,0x42,0x00,0x04
    };
    return !memcmp(der, prefix, sizeof(prefix));
}

// OTA transport envelope: original IDF app || DER signature || uint8 length || magic.
static inline bool rb_signed_size(const uint8_t *bytes, size_t size, size_t *image, size_t *sig)
{
    if (size <= sizeof(RB_TRAILER) ||
        memcmp(bytes + size - (sizeof(RB_TRAILER) - 1), RB_TRAILER, sizeof(RB_TRAILER) - 1))
        return false;
    *sig = bytes[size - sizeof(RB_TRAILER)];
    if (*sig < 8 || *sig > 72 || size <= *sig + sizeof(RB_TRAILER)) return false;
    *image = size - *sig - sizeof(RB_TRAILER);
    return true;
}

static inline bool rb_new_tag(const char *tag, const char *current)
{
    rb_version_t remote, local;
    return tag && *tag == 'v' && rb_parse_version(tag, &remote) &&
           rb_parse_version(current, &local) && rb_after(remote, local);
}

static inline bool rb_asset_redirect(const char *url)
{
    static const char *const prefixes[] = {
        "https://release-assets.githubusercontent.com/",
        "https://objects.githubusercontent.com/",
        "https://github-releases.githubusercontent.com/"
    };
    if (!url || strlen(url) >= RB_URL_MAX || strpbrk(url, " \r\n\t\\#")) return false;
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(*prefixes); ++i)
        if (!strncmp(url, prefixes[i], strlen(prefixes[i]))) return true;
    return false;
}

// Accept just the exact target and release requested. Never execute a URL
// supplied by a release description, the admin, or an arbitrary redirect.
static inline bool rb_select_asset(const cJSON *meta, const char *requested, const char *current,
                                   bool signed_only, rb_asset_t *out)
{
    const char *tag = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(meta, "tag_name"));
    const cJSON *assets = cJSON_GetObjectItemCaseSensitive(meta, "assets");
    if (!cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(meta, "draft")) ||
        !cJSON_IsArray(assets) || !rb_new_tag(tag, current) ||
        (requested[0] ? strcmp(requested, tag) != 0 :
          (!cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(meta, "prerelease")) || strstr(tag, "-rc"))))
        return false;
    char expected[80];
    snprintf(expected, sizeof(expected), "esp32-s3-router-%s%s.bin", tag + 1, signed_only ? ".signed" : "");
    strcpy(out->tag, tag); // rb_parse_version bounds tags to 29 characters
    snprintf(out->url, sizeof(out->url), RB_ASSETS "/%s/%s", tag, expected);
    const cJSON *asset;
    bool found = false;
    cJSON_ArrayForEach(asset, assets) {
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(asset, "name"));
        if (!name || strcmp(name, expected)) continue;
        const char *url = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(asset, "browser_download_url"));
        const char *digest = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(asset, "digest"));
        const cJSON *n = cJSON_GetObjectItemCaseSensitive(asset, "size");
        if (found || !url || strcmp(url, out->url) || !digest || strncmp(digest, "sha256:", 7) ||
            !rb_hex(digest + 7, out->digest, 32) || !cJSON_IsNumber(n) || n->valueint <= 0 ||
            n->valuedouble != n->valueint || (size_t)n->valueint > RB_IMAGE_MAX + (signed_only ? RB_TRAILER_MAX : 0))
            return false;
        out->length = n->valueint;
        found = true;
    }
    return found;
}
