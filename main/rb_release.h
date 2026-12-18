#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "cJSON.h"

/* Only our release tags can become a download link. Stable follows all
 * release candidates of the same version. Ignore drafts and other targets. */
typedef struct { int major, minor, patch, rc; } rb_version_t;
static inline bool rb_number(const char **input, int *number)
{
    const char *s = *input;
    int n = 0;
    while (*s >= '0' && *s <= '9') {
        n = 10*n + (*s++ - '0');
        if (n > 65535) return false;
    }
    if (s == *input) return false;
    *number = n;
    *input = s;
    return true;
}

static inline bool rb_parse_version(const char *s, rb_version_t *version)
{
    if (!s || strlen(s) >= 30) return false;
    if (*s == 'v') ++s;
    version->rc = 65536;
    if (!rb_number(&s, &version->major) || *s++ != '.' ||
        !rb_number(&s, &version->minor) || *s++ != '.' ||
        !rb_number(&s, &version->patch)) return false;
    if (!*s) return true;
    if (strncmp(s, "-rc", 3)) return false;
    s += 3;
    return rb_number(&s, &version->rc) && version->rc > 0 && !*s;
}

static inline bool rb_after(rb_version_t a, rb_version_t b)
{
    if (a.major != b.major) return a.major > b.major;
    if (a.minor != b.minor) return a.minor > b.minor;
    if (a.patch != b.patch) return a.patch > b.patch;
    return a.rc > b.rc;
}

static inline const char *rb_release_channel(const cJSON *list,bool testing,bool signed_only)
{
    rb_version_t best = {0};
    const char *tag = NULL;
    const cJSON *release;
    cJSON_ArrayForEach(release, list) {
        if (!cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(release, "draft"))) continue;
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(release, "tag_name"));
        rb_version_t candidate;
        if (!name || *name != 'v' || !rb_parse_version(name, &candidate) || !rb_after(candidate,best)) continue;
        if (!testing && (candidate.rc!=65536 ||
            !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(release,"prerelease")))) continue;
        char expected[72];
        snprintf(expected, sizeof(expected), "esp32-s3-router-%s%s.bin", name+1, signed_only ? ".signed" : "");
        const cJSON *file;
        cJSON_ArrayForEach(file, cJSON_GetObjectItemCaseSensitive(release, "assets")) {
            const char *item = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(file, "name"));
            if (item && !strcmp(item, expected)) {
                tag = name;
                best = candidate;
                break;
            }
        }
    }
    return tag;
}
