#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { RB30_ECHO_MIN=1280, RB30_ECHO_MAX=1500 };
typedef struct { uint32_t server,token; unsigned bytes; } rb30_echo_t;

// Test the interface ceiling first. Then at most eight bisections,
// repeating each timeout once to reduce false low estimates. The driver
// can reduce the requested size to the local interface MTU.
static inline int rb30_estimate_mtu(int fd,rb30_echo_t *echo,int (*probe)(int,rb30_echo_t *))
{
    int lo=RB30_ECHO_MIN-1,hi=RB30_ECHO_MAX;
    for (int step=0;step<9 && lo<hi;step++) {
        echo->bytes=step ? (lo+hi+1)/2 : hi;
        int ok=probe(fd,echo);
        if (!ok) ok=probe(fd,echo);
        if (ok<0) return -2;
        if (ok) {
            lo=echo->bytes;
            if (!step) break;
        } else hi=(int)echo->bytes-1;
    }
    return lo>=RB30_ECHO_MIN ? lo : -2;
}

// Populate one fixed IPv4 echo request. lwIP checksum routines run in
// the TCP/IP thread immediately before transmission on the chosen netif.
static inline void rb30_echo(uint8_t *p,unsigned bytes,uint32_t local,
                             uint32_t server,uint32_t token)
{
    memset(p,0,bytes);
    p[0]=0x45;
    p[2]=bytes>>8;
    p[3]=bytes;
    p[6]=0x40; // Don't Fragment
    p[8]=64;
    p[9]=1;
    memcpy(p+12,&local,4);
    memcpy(p+16,&server,4);
    p[20]=8;
    memcpy(p+24,&token,4);
}

static inline bool rb30_echo_reply(const uint8_t *p,unsigned received,unsigned expected,
                                   uint32_t local,uint32_t server,uint32_t token)
{
    return received==expected && received>=RB30_ECHO_MIN && received<=RB30_ECHO_MAX &&
        p[0]==0x45 && p[2]*256u+p[3]==received && !(p[6]&0x3f) && !p[7] && p[9]==1 &&
        !memcmp(p+12,&server,4) && !memcmp(p+16,&local,4) &&
        !p[20] && !p[21] && !memcmp(p+24,&token,4);
}

// Parse just the status prefix. No Location, cookies or page content
// enter the router's state, log or UI. 2 means a *possible* sign-in page.
static inline int rb30_portal_code(const char *s,unsigned n)
{
    if (n<13 || (memcmp(s,"HTTP/1.1 ",9) && memcmp(s,"HTTP/1.0 ",9)) ||
        (s[12]!=' ' && s[12]!='\r')) return -2;
    for (unsigned i=9;i<12;i++) if (s[i]<'0' || s[i]>'9') return -2;
    int code=100*(s[9]-'0')+10*(s[10]-'0')+(s[11]-'0');
    if (code==204) return 1;
    return code==200 || code==511 || code==301 || code==302 || code==303 ||
        code==307 || code==308 ? 2 : -2;
}
