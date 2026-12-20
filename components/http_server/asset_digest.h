#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "mbedtls/sha256.h"

// These digests detect damage to the embedded files. OTA signature policy
// separately decides whether the image may be installed in the first place.
static inline bool rb_asset_valid(const unsigned char *bytes, size_t len,
                                  const unsigned char expected[32])
{
    unsigned char digest[32];
    return len && !mbedtls_sha256(bytes,len,digest,0) &&
           memcmp(digest,expected,sizeof(digest))==0;
}

#define RB_ASSET_VALID(name) rb_asset_valid(name,sizeof(name),name##_sha256)
