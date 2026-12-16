/* Per-client Internet access controls for the SoftAP. */
#pragma once

#include <stdbool.h>
#include "cJSON.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Call once before enabling the AP, then tick from a task every five seconds. */
void client_policy_init(void);
void client_policy_tick(void);

/* Caller owns the returned array. Each policy has a unicast mac, down/up in
 * kbit/s, daily/monthly in MiB (zero disables a limit), read-only dayBytes
 * and monthBytes, blocked, and a local-time Internet access window.
 * days has Monday in bit 0, Sunday in bit 6, or 0 for no schedule.
 * start/end are minutes since midnight, end exclusive. Equal times mean the
 * full selected day. Overnight windows belong to the day on which they start.
 */
cJSON *client_policy_list(void);

/* Update specified fields for one MAC, or delete its rule and usage with
 * remove=true. New policies default to unrestricted access. */
esp_err_t client_policy_set(const cJSON *obj);

/* AP Ethernet frame, including headers. The caller retains pbuf ownership. */
struct pbuf;
bool client_policy_allow(const struct pbuf *p, bool download);

#ifdef __cplusplus
}
#endif
