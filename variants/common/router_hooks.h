#pragma once
struct pbuf;
struct netif;
int router_ip4_input(struct pbuf *packet, struct netif *incoming);
#define LWIP_HOOK_IP4_INPUT router_ip4_input
