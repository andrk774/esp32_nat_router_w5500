/* DNS relay for the universal router's Wi-Fi access point.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DNS_FILTER_DOMAINS_MAX 1024  // bytes excluding the terminating NUL

// One ASCII hostname per line. Empty lines and surrounding whitespace are OK.
bool dns_filter_validate(const char *domains);

// Start once after setting the AP address. NULL enables plain forwarding,
// "" uses the built-in list, other strings add rules to it. The list is copied.
esp_err_t dns_filter_start(uint32_t ap_ip, const char *domains);

// Both IPv4 addresses use network byte order. Zero marks the uplink offline.
// May be called before startup and whenever the selected resolver changes.
void dns_filter_upstream(uint32_t ip);

uint32_t dns_filter_blocked(void);

#ifdef __cplusplus
}
#endif
