#pragma once
#include <stdbool.h>
#include <stdint.h>

bool rb29_portal_enabled(void);
bool rb29_portal_peer(uint32_t ip);
enum { RB31_GUEST_MIN_FRAME=34, RB31_GUEST_FULL_FRAME=1536 };
// Only the current station may view its limited voucher's remaining bytes.
bool rb31_guest_balance(uint32_t ip, uint64_t *remaining);
bool rb29_redeem(const char *code, uint32_t ip);
const char *rb29_portal_logo(void);
