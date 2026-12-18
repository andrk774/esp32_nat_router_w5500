#pragma once
#include <stdbool.h>
#include <stdint.h>

bool rb29_portal_enabled(void);
bool rb29_portal_peer(uint32_t ip);
bool rb29_redeem(const char *code, uint32_t ip);
const char *rb29_portal_logo(void);
