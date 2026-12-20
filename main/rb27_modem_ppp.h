// Private to the WAN manager. The universal profile has one USB PPP netif.
// Install at creation, below any active-WAN counters, so a queued packet
// still checks the current registration even when Ethernet is selected.
#pragma once
#include "rb27_modem.h"

static netif_output_fn ppp_send4;
static err_t guarded_ppp4(struct netif *n, struct pbuf *p, const ip4_addr_t *addr)
{
    return rb30_mobile_link_blocked() ? ERR_RTE : ppp_send4(n,p,addr);
}
#if LWIP_IPV6
static netif_output_ip6_fn ppp_send6;
static err_t guarded_ppp6(struct netif *n, struct pbuf *p, const ip6_addr_t *addr)
{
    return rb30_mobile_link_blocked() ? ERR_RTE : ppp_send6(n,p,addr);
}
#endif

static esp_err_t rb28_guard_ppp(struct netif *n)
{
    if (!n || !n->output) return ESP_ERR_INVALID_STATE;
    if (n->output!=guarded_ppp4) {
        ppp_send4=n->output;
        n->output=guarded_ppp4;
    }
#if LWIP_IPV6
    if (n->output_ip6 && n->output_ip6!=guarded_ppp6) {
        ppp_send6=n->output_ip6;
        n->output_ip6=guarded_ppp6;
    }
#endif
    return ESP_OK;
}
