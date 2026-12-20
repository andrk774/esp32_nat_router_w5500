#pragma once
#include <stdatomic.h>
#include "policy_core.h"
#include "dns_filter_core.h"

enum { RB28_MACS=16, RB28_PORTS=12, RB28_HOSTS=12 };
typedef struct { uint16_t first, last; uint8_t protocol; } rb28_port_t;
typedef struct { char name[32]; uint8_t octet; } rb28_host_t;

// Immutable after boot. Only the final octet of each /24 LAN address is
// stored, so a later change of AP subnet cannot direct names to the WAN.
typedef struct {
    uint8_t version, backup_only, auto_channel, days, fallback;
    uint16_t start, end;
    uint32_t guest_down, guest_up, background;
    uint8_t mac_count, port_count, host_count;
    uint8_t mac[RB28_MACS][6];
    rb28_port_t ports[RB28_PORTS];
    rb28_host_t hosts[RB28_HOSTS];
} rb28_settings_t;

extern rb28_settings_t rb28_settings;
extern atomic_bool rb28_paused, rb30_reserving;
bool rb30_reserve_enabled(void);
bool rb28_temporary_wifi(void);
void rb28_rules_tick(policy_time_t now);
void rb28_rules_channel(unsigned channel);
uint32_t rb28_dns_candidate(uint32_t primary,unsigned attempt);
bool rb28_rules_dns(uint32_t primary,uint32_t tested);
uint32_t rb28_dns_effective(uint32_t primary);
const char *rb28_dns_fallback(void);

static inline bool rb28_permitted(const rb28_settings_t *s, const uint8_t *mac, bool backup)
{
    if (!backup || (!s->backup_only && !atomic_load(&rb30_reserving))) return true;
    for (unsigned i=0;i<s->mac_count;i++)
        if (!memcmp(s->mac[i],mac,6)) return true;
    return false;
}

// Ethernet/IPv4 header and remote port only. Non-initial fragments do not
// contain transport headers and must never gain priority from their contents.
static inline bool rb28_priority(const rb28_settings_t *s, const uint8_t *frame,
                                 size_t len, bool down)
{
    if (len<34 || frame[12]!=8 || frame[13] || frame[14]>>4!=4 ||
        (frame[20]&0x1f) || frame[21]) return false;
    size_t ihl=4*(frame[14]&15);
    if (ihl<20 || len<14+ihl+4) return false;
    uint16_t port=dns_read16(frame+14+ihl+(down?0:2));
    for (unsigned i=0;i<s->port_count;i++) {
        const rb28_port_t *p=&s->ports[i];
        if (frame[23]==p->protocol && port>=p->first && port<=p->last) return true;
    }
    return false;
}

// Same 20 MHz overlap model as channel_observe. A co-channel -60 dBm
// neighbour contributes 8000 points. Require a substantial improvement too.
static inline unsigned rb28_overlap(int current,int channel,int rssi)
{
    if (channel<1 || channel>14 || !current) return 0;
    int distance=current-channel;
    if (distance<0) distance=-distance;
    int strength=rssi < -99 ? 1 : rssi > 0 ? 100 : rssi+100;
    return distance<5 ? (5-distance)*strength*strength : 0;
}

static inline bool rb28_crowded(uint32_t current,uint32_t best)
{
    return current>=8000 && best*3ULL<current*2ULL;
}

static inline bool rb28_sleep(const rb28_settings_t *s, policy_time_t now, uint32_t uptime)
{
    if (!s->days || !now.date || uptime<300) return false;
    policy_rule_t window={.days=s->days,.start=s->start,.end=s->end};
    return policy_in_window(&window,now);
}

// TTL zero for a captive portal so the synthetic answer expires immediately.
static inline size_t rb29_local_answer(uint8_t *packet,size_t end,uint32_t ap_ip,
                                      uint8_t octet,uint8_t ttl)
{
    // Retain the echoed question and sanitize any EDNS OPT before moving it.
    size_t size=dns_error(packet,end,octet ? 0 : DNS_NXDOMAIN);
    packet[2]|=4;
    if (!octet || dns_read16(packet+end-4)!=1) return size;
    memmove(packet+end+16,packet+end,size-end);
    const uint8_t header[]={0xc0,12,0,1,0,1,0,0,0,ttl,0,4};
    memcpy(packet+end,header,sizeof(header));
    memcpy(packet+end+12,&ap_ip,3);
    packet[end+15]=octet;
    packet[7]=1;
    return size+16;
}

// A validated IN question in a DNS_UDP_MAX buffer. The entire home.arpa
// namespace stays local even if a name is missing or a guest asks for it.
static inline size_t rb28_local(const rb28_settings_t *s,const char *name,uint32_t ap_ip,
                                bool guest,uint8_t *packet,size_t end)
{
    if (!dns_list_matches(name,"home.arpa")) return 0;
    size_t n=strlen(name);
    const size_t suffix=sizeof(".home.arpa")-1;
    uint8_t octet=0;
    for (unsigned i=0;!guest && i<s->host_count;i++) {
        const rb28_host_t *h=&s->hosts[i];
        if (n==strlen(h->name)+suffix && !strncasecmp(name,h->name,n-suffix)) {
            octet=h->octet;
            break;
        }
    }
    return rb29_local_answer(packet,end,ap_ip,octet,60);
}
