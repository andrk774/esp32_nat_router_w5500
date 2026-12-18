#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef int err_t;
typedef struct { uint32_t addr; } ip4_addr_t;
struct netif { ip4_addr_t ip; bool up, link; };
struct pbuf { void *payload; unsigned len; };
static ip4_addr_t current_src, current_dest;
static struct netif *netif_default;
#define netif_ip4_addr(n) (&(n)->ip)
#define netif_is_link_up(n) ((n)->link)
#define netif_is_up(n) ((n)->up)
#define ip4_current_src_addr() (&current_src)
#define ip4_current_dest_addr() (&current_dest)
