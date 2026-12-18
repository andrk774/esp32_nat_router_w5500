#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

#define OTP_SIZE 20
#define OTP_CLOCK_MIN 1704067200

/* RFC 4648 without padding. Exactly 160 bits become 32 symbols. */
static void otp_base32(const unsigned char key[OTP_SIZE], char out[33])
{
    const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    unsigned bits=0, buffer=0;
    for (unsigned i=0; i<OTP_SIZE; i++) {
        buffer = (buffer << 8) | key[i];
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            *out++ = alphabet[(buffer >> bits) & 31];
        }
    }
    *out = 0;
}

static bool constant_equal(const void *a, const void *b, size_t len)
{
    const unsigned char *x=a, *y=b;
    volatile unsigned diff=0;
    for (size_t i=0; i<len; i++) diff |= x[i] ^ y[i];
    return diff == 0;
}

/* RFC 6238 SHA-1, T0=0. The caller durably records the returned step
 * before issuing a session, so a reboot does not allow a repeated code. */
static uint64_t otp_step(const unsigned char key[OTP_SIZE], uint64_t last, int64_t now,
                         const char *code)
{
    if (!code || strlen(code)!=6 || strspn(code,"0123456789")!=6 || now<OTP_CLOCK_MIN) return 0;
    uint64_t accepted=0, step=(uint64_t)now/30;
    for (uint64_t n=step-1; n<=step+1; n++) {
        unsigned char counter[8], digest[20];
        for (int j=0; j<8; j++) counter[7-j]=(unsigned char)(n>>(8*j));
        if (!otp_hmac(key, counter, digest)) return 0;
        const unsigned char *p=digest+(digest[19]&15);
        unsigned value=((unsigned)(p[0]&127)<<24) | (p[1]<<16) | (p[2]<<8) | p[3];
        char digits[7];
        snprintf(digits,sizeof(digits),"%06u",value%1000000);
        if (constant_equal(digits,code,6) && n>last) accepted=n;
    }
    return accepted;
}

/* No flash writes on bad credentials. Do not evict active blocks when
 * the bounded address table fills. */
typedef struct {
    char ip[16];
    int64_t start, until;
    unsigned failures;
} rb_attempt_t;
typedef struct { rb_attempt_t slots[16]; } rb_attempts_t;

static rb_attempt_t *attempt_slot(rb_attempts_t *table, const char *ip, int64_t now)
{
    rb_attempt_t *oldest=NULL;
    for (unsigned i=0; i<16; i++) {
        rb_attempt_t *slot=&table->slots[i];
        if (!strcmp(slot->ip,ip)) {
            if (now>=slot->until && now-slot->start>=60) {
                slot->failures=0;
                slot->start=now;
            }
            return slot;
        }
        if (slot->until<=now && (!oldest || !*slot->ip || slot->start<oldest->start)) oldest=slot;
    }
    if (!oldest) return NULL;
    *oldest=(rb_attempt_t){.start=now};
    snprintf(oldest->ip,sizeof(oldest->ip),"%s",ip);
    return oldest;
}

static bool attempt_result(rb_attempt_t *slot, int64_t now, bool success)
{
    if (!slot || slot->until>now) return false;
    if (success) {
        *slot=(rb_attempt_t){0};
    } else if (++slot->failures>=5) {
        slot->until=now+300;
        return true;
    }
    return false;
}
