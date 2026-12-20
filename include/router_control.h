#pragma once
#include <stdbool.h>
#include "esp_err.h"

#if CONFIG_ROUTER_UNIVERSAL
typedef struct cJSON cJSON;
struct pbuf;
bool router_guest_allows(const struct pbuf *p);
bool router_guest_active(void);
bool router_usb_primary(void);
bool router_ppp_active(void);
bool router_wifi_primary(void);
const char *router_active_label(void);
const char *router_guest_password(void);
cJSON *router_status(bool service);
esp_err_t router_action(const cJSON *body, bool *reboot);
#endif
