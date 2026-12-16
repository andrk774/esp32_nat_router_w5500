#pragma once
#include <stddef.h>
#include <stdint.h>

// Build an IPv4 captive portal response in place. ap_ip is in network order.
// Returns the response length or zero for an unsupported or incomplete query.
size_t captive_dns_reply(uint8_t *buf, size_t len, size_t capacity, uint32_t ap_ip);
