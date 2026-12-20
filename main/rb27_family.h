#pragma once
#include "policy_core.h"
#include "rb29_portal.h"

void rb29_family_event(const uint8_t mac[6], bool joined);
void rb29_vouchers_reset(void);
void rb29_family_tick(policy_time_t now, bool checkpoint);
void rb29_family_checkpoint(void);

// The family rule and legacy policy must admit the same frame atomically.
// A denied frame consumes neither a minute nor a group's token balance.
typedef struct {
    int index;
    bool download;
    uint16_t bytes;
    uint64_t now_us;
    policy_bucket_t bucket;
} rb29_ticket_t;
void rb29_policy_enter(void);
void rb29_policy_exit(void);
bool rb29_family_active(void);
bool rb29_local_frame(const uint8_t *frame, unsigned length);
bool rb29_prepare(rb29_ticket_t *ticket, const uint8_t mac[6], bool down,
                  uint16_t bytes, uint64_t now_us);
void rb29_commit(const rb29_ticket_t *ticket);

enum { RB29_NO_DNS=-1, RB29_CAPTIVE=-2 };
int rb29_family_dns(uint32_t peer);

// Read-only diagnostics. The family lookup runs under the packet spinlock.
const char *rb30_family_reason(const uint8_t mac[6], uint64_t now_us);
const char *rb30_restriction(const uint8_t mac[6]);
const char *rb31_preview_reason(const uint8_t mac[6], policy_time_t when, const char *family);
