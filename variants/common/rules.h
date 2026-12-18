#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char ap_ssid[33];
    char ap_key[64];
    char wan_ssid[33];
    char wan_key[64];
} router_profile_t;

bool profile_valid(const router_profile_t *profile, bool wifi_wan);
// Parameters and return value in host byte order. Zero means invalid WAN.
uint32_t lan_gateway(uint32_t wan, uint32_t mask);
unsigned retry_seconds(unsigned previous);

// Validate the first contiguous buffer before the stack performs NAPT.
bool ipv4_allowed(const uint8_t *packet, unsigned length, uint32_t local, bool lan, bool ready);
