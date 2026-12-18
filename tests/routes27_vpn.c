// Host-only WireGuard lifecycle test. No real DNS, sockets, tasks or keys.
#include <arpa/inet.h>
#include <netdb.h>
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_err.h"

typedef int err_t;
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef struct { uint32_t addr; } ip_addr_t;
struct pbuf { int unused; };
struct netif { void *state; ip_addr_t ip_addr; bool up, link; u16_t mtu; };
typedef struct { const char *key; } esp_netif_t;
static struct netif base, *netif_default=&base;
static esp_netif_t first={"ETH_DEF"}, second={"MODEM"};
esp_netif_t *ethNetif=&first;
static int task_count, adds, removes, registered, lookups, frees, peer_removes;
static bool in_core;
enum { PASS, DNS_FAIL, ANY_ADDRESS, REJECT, BAD_INDEX, REPLACE, DOWN, CONNECT_FAIL, DNS_LATE };
static int scenario;
#define ERR_OK 0
#define IPADDR4_INIT_BYTES(a,b,c,d) {0}
#define ip_2_ip4(x) (x)
#define inet_addr_to_ip4addr(dst,src) ((dst)->addr=(src)->s_addr)
#define ip_addr_isany(p) (!(p)->addr)
#define IP4_ADDR_ANY4 NULL
#define netif_is_up(n) ((n)->up)
#define netif_is_link_up(n) ((n)->link)
#define netif_set_default(n) (netif_default=(n))
#define netif_set_ipaddr(n,ip) ((n)->ip_addr.addr=0)
#define netif_set_up(n) ((n)->up=true)
#define netif_set_addr(n,ip,mask,gw) do { (n)->ip_addr=*(ip); (void)(mask); (void)(gw); } while(0)
#define ipaddr_aton(ip,addr) inet_pton(AF_INET,ip,addr)
#define ip_input(p,inp) ERR_OK
#define ESP_LOGI(tag,...) ((void)(tag))
#define ESP_LOGE(tag,...) ((void)(tag))
#define ESP_LOGW(tag,...) ((void)(tag))
#define IRAM_ATTR
#define pdPASS 1
#define xTaskCreate(...) (++task_count,pdPASS)
#define vTaskDelete(x) ((void)0)
#define vTaskDelay(x) ((void)0)
#define esp_sntp_enabled() true
#define esp_sntp_setoperatingmode(x) ((void)0)
#define esp_sntp_setservername(x,y) ((void)0)
#define esp_sntp_init() ((void)0)
#define esp_netif_get_ifkey(n) ((n)->key)
#define mbedtls_base64_decode(...) (-1)

#include "wireguardif.h"
#include "vpn_config.h"
int32_t vpn_port=51820,vpn_keepalive,vpn_enabled=1,vpn_proto,vpn_mtu=1420,vpn_route_all=1;
char *vpn_address="10.0.0.2", *vpn_netmask=NULL, *vpn_private_key="mock";
char *vpn_public_key="mock", *vpn_preshared_key=NULL, *vpn_endpoint="test.invalid";
static const char *added_key;
bool vpn_connected;
uint32_t vpn_tunnel_ip;
uint16_t ap_mss_clamp, ap_pmtu;
int esp_netif_tcpip_exec(esp_err_t (*fn)(void *),void *arg)
{
    assert(!in_core);
    in_core=true;
    int err=fn(arg);
    in_core=false;
    return err;
}
#define getaddrinfo mock_resolve
#define freeaddrinfo mock_free
static int mock_resolve(const char *h,const char *port,const struct addrinfo *q,struct addrinfo **res)
{
    static struct sockaddr_in addr;
    static struct addrinfo answer;
    assert(!in_core && !registered);
    ++lookups;
    if (scenario==DNS_FAIL) return EAI_AGAIN;
    if (scenario==DNS_LATE) {
        scenario=PASS;
        return EAI_AGAIN;
    }
    if (scenario==REPLACE || scenario==DOWN) {
        vpn_disconnect();
        if (scenario==REPLACE) {
            ethNetif=&second;
            assert(!vpn_connect_task_start()); // the current task must retry
        }
        scenario=PASS;
    }
    addr.sin_addr.s_addr=scenario==ANY_ADDRESS ? 0 : inet_addr("192.0.2.10");
    answer.ai_family=AF_INET;
    answer.ai_addr=(struct sockaddr *)&addr;
    *res=&answer;
    return 0;
}
static void mock_free(struct addrinfo *addr) { assert(addr); }
static struct netif *netif_add(struct netif *n,void *a,void *b,void *c,void *arg,
        err_t (*init)(struct netif *),err_t (*input)(struct pbuf *,struct netif *))
{
    assert(in_core && !registered && lookups>adds);
    ++adds;
    registered=1;
    n->state=arg;
    added_key=((struct wireguardif_init_data *)arg)->netif_key;
    return n;
}
static void netif_remove(struct netif *n)
{
    assert(in_core && registered && !vpn_is_connected());
    registered=0;
    n->link=n->up=false;
    ++removes;
}
#include "esp_wireguard.c"
#undef TAG
#include "vpn_manager.c"

void wireguard_random_bytes(void *buf,size_t n) { assert(0); }
esp_err_t wireguard_platform_init(void) { assert(!in_core); return ESP_OK; }
int wireguardif_init(struct netif *n) { return ERR_OK; }
int wireguardif_add_peer(struct netif *n,struct wireguardif_peer *p,u8_t *index)
{
    assert(in_core && wg_ctx.netif==n);
    if (scenario==REJECT) return -1;
    if (scenario!=BAD_INDEX) *index=0;
    return ERR_OK;
}
int wireguardif_connect(struct netif *n,u8_t index)
{
    assert(in_core && index==0);
    if (scenario==CONNECT_FAIL) return -1;
    n->link=true;
    return ERR_OK;
}
int wireguardif_disconnect(struct netif *n,u8_t index)
{
    assert(in_core && index==0);
    return ERR_OK;
}
int wireguardif_remove_peer(struct netif *n,u8_t index)
{
    assert(in_core && index==0);
    ++peer_removes;
    return ERR_OK;
}
void wireguardif_shutdown(struct netif *n) { assert(in_core); }
void wireguardif_fini(struct netif *n)
{
    assert(in_core && !registered);
    n->state=NULL;
    ++frees;
}
int wireguardif_peer_is_up(struct netif *n,u8_t i,ip_addr_t *a,u16_t *p) { assert(0); }
int get_config_param_int(char *name,int *out) { return ESP_FAIL; }
int get_config_param_str(char *name,char **out) { return ESP_FAIL; }
int delete_portmap_tab(void) { assert(in_core); return ESP_OK; }
int apply_portmap_tab(void) { assert(in_core); return ESP_OK; }
const wg_awg_config_t *rb27_routes_awg(void) { return NULL; }
bool rb27_vpn_paused(void) { return false; }

static void attempt(int mode)
{
    scenario=mode;
    assert(vpn_connect_task_start());
    vpn_connect_task(NULL);
    assert(!vpn_connect_pending);
}
int main(void)
{
    attempt(DNS_FAIL);
    assert(!wg_ctx.netif && !adds && !vpn_connected && lookups==3);
    attempt(ANY_ADDRESS);
    assert(!adds && lookups==4);
    attempt(REJECT);
    assert(!vpn_connected && adds==1 && !registered && frees==1 && !peer_removes);
    attempt(BAD_INDEX);
    assert(!vpn_connected && adds==2 && !registered && frees==2 && !peer_removes);
    attempt(CONNECT_FAIL);
    assert(!vpn_connected && adds==3 && !registered && frees==3 && peer_removes==1);
    attempt(DOWN);
    assert(!vpn_connected && adds==3);
    int before=lookups;
    attempt(REPLACE);
    assert(lookups==before+2 && added_key==second.key && adds==4 && task_count==7);
    assert(vpn_is_connected() && netif_default==wg_ctx.netif);
    vpn_disconnect();
    assert(!vpn_is_connected() && !wg_ctx.netif && netif_default==&base);
    before=lookups;
    attempt(DNS_LATE);
    assert(vpn_is_connected() && lookups==before+2);
    vpn_disconnect();
    assert(adds==removes && adds==frees);
    puts("VPN resolution, WAN switch, rollback and reconnect passed");
}
