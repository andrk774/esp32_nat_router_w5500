#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <ctype.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include "esp_attr.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "lwip/ip.h"
#include "wireguard_awg.h"
#include "router_settings.h"
#include "router_control.h"
#include "vpn_config.h"
#include "wifi_config.h"
#include "rb27.h"
#include "rb27_routes.h"

#define ROUTES_KEY "x27_routes"
enum { NETWORKS=6, CLIENTS=10 };
static const char *const vpn_keys[]={"x27_vpn1","x27_vpn2","x27_vpn3","x27_vpn4"};
#define VPNS (sizeof(vpn_keys)/sizeof(vpn_keys[0]))

typedef struct {
    char ssid[33], password[64];
    uint8_t open;
} network_t;

// Separate keys avoid rewriting several KiB of secrets for a policy change.
// Slot numbers begin at one. Zero selects the original configuration.
typedef struct {
    uint8_t version, active, preferred, automatic, count;
    uint8_t mac[CLIENTS][6];
    network_t network[NETWORKS];
    // Keep the complete version 1 prefix. Index 0 is the WAN settings SSID.
    uint8_t bssid[NETWORKS+1][6];
} routes_t;
typedef struct {
    uint8_t version;
    char name[33], conf[3073];
} vpn_record_t;
typedef struct {
    char *private_key, *public_key, *psk, *endpoint, *address, *dns;
    char mask[16];
    uint16_t port, keepalive, mtu;
    bool amnezia;
    wg_awg_config_t awg;
} tunnel_t;

static routes_t routes={.version=2};
static char names[VPNS][33];
static tunnel_t tunnel;
static vpn_record_t *active_file;
static bool broken, paused, original_enabled;
static atomic_int attempting;
static RTC_NOINIT_ATTR uint32_t pause_next;
#define PAUSE_MAGIC 0x2715ae91u

static bool label(const char *s, size_t capacity)
{
    if (!s || !*s || !memchr(s,0,capacity)) return false;
    for (;*s;s++) if ((unsigned char)*s<32 || *s==127) return false;
    return true;
}

static bool unicast(const uint8_t mac[6])
{
    return !(mac[0]&1) && memcmp(mac,"\0\0\0\0\0\0",6);
}

static bool parse_mac(const char *s, uint8_t mac[6])
{
    const char *hex="0123456789abcdef";
    if (!s || strlen(s)!=17) return false;
    for (int i=0;i<6;++i,s+=3) {
        const char *a=strchr(hex,tolower((unsigned char)s[0]));
        const char *b=strchr(hex,tolower((unsigned char)s[1]));
        if (!a || !b || (i<5 && s[2]!=':')) return false;
        mac[i]=(a-hex)*16+(b-hex);
    }
    return unicast(mac);
}

static bool valid(const routes_t *r)
{
    if (r->version!=2 || r->active>VPNS || r->count>CLIENTS ||
        r->preferred>NETWORKS || r->automatic>1 || (!r->preferred && r->automatic)) return false;
    for (int i=0;i<=NETWORKS;i++) {
        if (!memcmp(r->bssid[i],"\0\0\0\0\0\0",6)) continue;
        if (!unicast(r->bssid[i]) || (i && !r->network[i-1].ssid[0])) return false;
    }
    for (int i=0;i<r->count;++i) {
        if (!unicast(r->mac[i])) return false;
        for (int j=0;j<i;++j)
            if (!memcmp(r->mac[i],r->mac[j],6)) return false;
    }
    for (int i=0;i<NETWORKS;++i) {
        const network_t *n=&r->network[i];
        if (!n->ssid[0]) {
            if (r->preferred==i+1 || n->password[0] || n->open) return false;
            continue;
        }
        if (!label(n->ssid,sizeof(n->ssid)) || n->open>1 ||
            (n->open ? n->password[0]!=0 :
                !label(n->password,sizeof(n->password)) || strlen(n->password)<8)) return false;
        for (int j=0;j<i;++j)
            if (!strcmp(n->ssid,r->network[j].ssid)) return false;
    }
    return true;
}

static bool key_valid(const char *s)
{
    const char *alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return s && strlen(s)==44 && strspn(s,alphabet)==43 && s[43]=='=' &&
        strchr("AEIMQUYcgkosw048",s[42]) && strspn(s,"A")!=43;
}

static bool endpoint_valid(const char *s)
{
    size_t n=strlen(s);
    if (!n || n>127) return false;
    uint32_t ip;
    if (strspn(s,".0123456789")==n) return parse_ipv4(s,&ip) && valid_host(ip,0);
    for (;;) {
        size_t length=strcspn(s,".");
        if (!length || length>63 || s[0]=='-' || s[length-1]=='-') return false;
        for (size_t i=0;i<length;i++)
            if (!isalnum((unsigned char)s[i]) && s[i]!='-') return false;
        if (!s[length]) return true;
        s+=length+1;
    }
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) ++s;
    size_t n=strlen(s);
    while (n && isspace((unsigned char)s[n-1])) s[--n]=0;
    return s;
}

static bool number(const char *s, uint16_t *out)
{
    if (!*s || strlen(s)>5 || s[strspn(s,"0123456789")]) return false;
    unsigned long n=strtoul(s,NULL,10);
    if (n>UINT16_MAX) return false;
    *out=n;
    return true;
}

static bool ipv4_field(char *s, char **out, char *mask)
{
    // Use the first IPv4 entry, as in the router's original importer.
    s[strcspn(s,",")]=0;
    s=trim(s);
    if (mask) {
        uint16_t bits=32;
        char *slash=strchr(s,'/');
        if (slash) {
            *slash++=0;
            if (!number(slash,&bits) || !bits || bits>32) return false;
        }
        uint32_t m=htonl(UINT32_MAX<<(32-bits));
        if (!inet_ntop(AF_INET,&m,mask,16)) return false;
    }
    uint32_t address;
    *out=s;
    return parse_ipv4(s,&address) && valid_host(address,0);
}

// A named slot is a single-peer IPv4 Internet tunnel. Parse in place and keep
// the active buffer alive for WireGuard. Never run directives from a file.
static bool parse_conf(vpn_record_t *record, tunnel_t *v)
{
    if (record->version!=1 || !label(record->name,sizeof(record->name)) ||
        !memchr(record->conf,0,sizeof(record->conf))) return false;
    *v=(tunnel_t){.psk="",.dns="",.mtu=VPN_MTU_DEFAULT};
    wg_awg_config_init(&v->awg);
    enum {
        PRIVATE, ADDRESS, DNS, MTU, JC, JMIN, JMAX, S1, S2, S3, S4, H1, H2, H3, H4,
        I1, I2, I3, I4, I5, PUBLIC_KEY, PSK, ENDPOINT, KEEPALIVE, ALLOWED, KEY_COUNT
    };
    static const char *const keys[KEY_COUNT]={"PrivateKey","Address","DNS","MTU",
        "Jc","Jmin","Jmax","S1","S2","S3","S4","H1","H2","H3","H4",
        "I1","I2","I3","I4","I5",
        "PublicKey","PresharedKey","Endpoint","PersistentKeepalive","AllowedIPs"};
    uint16_t *awg[]={&v->awg.jc,&v->awg.jmin,&v->awg.jmax,&v->awg.s1,
        &v->awg.s2,&v->awg.s3,&v->awg.s4};
    unsigned section=0, seen=0;
    char *next=NULL;
    for (char *line=strtok_r(record->conf,"\n",&next);line;line=strtok_r(NULL,"\n",&next)) {
        line[strcspn(line,"#;")]=0;
        char *field=trim(line);
        if (!*field) continue;
        if (!section && !strcasecmp(field,"[Interface]")) { section=1; continue; }
        if (section==1 && !strcasecmp(field,"[Peer]")) { section=2; continue; }
        char *s=strchr(field,'=');
        if (!section || !s) return false;
        *s++=0;
        s=trim(s);
        field=trim(field);
        unsigned k=0;
        while (k<KEY_COUNT && strcasecmp(field,keys[k])) ++k;
        if (!*s || k==KEY_COUNT || (section==2)!=(k>=PUBLIC_KEY) ||
            (seen&(1u<<k))) return false;
        seen|=1u<<k;
        switch (k) {
        case PRIVATE: v->private_key=s; break;
        case ADDRESS: if (!ipv4_field(s,&v->address,v->mask)) return false; break;
        case DNS: if (!ipv4_field(s,&v->dns,NULL)) return false; break;
        case MTU:
            if (!number(s,&v->mtu) || v->mtu<VPN_MTU_MIN || v->mtu>VPN_MTU_MAX) return false;
            break;
        case PUBLIC_KEY: v->public_key=s; break;
        case PSK: v->psk=s; break;
        case ENDPOINT: {
            char *colon=strchr(s,':');
            if (!colon) return false;
            *colon++=0;
            if (!endpoint_valid(s) || !number(colon,&v->port) || !v->port) return false;
            v->endpoint=s;
            break;
        }
        case KEEPALIVE: if (!number(s,&v->keepalive)) return false; break;
        case ALLOWED: {
            bool all=false;
            char *pos=NULL;
            for (char *ip=strtok_r(s,",",&pos);ip;ip=strtok_r(NULL,",",&pos)) {
                ip=trim(ip);
                if (!strcmp(ip,"0.0.0.0/0")) all=true;
                else if (strcmp(ip,"::/0")) return false;
            }
            if (!all) return false;
            break;
        }
        default:
            v->amnezia=true;
            if (k<H1) {
                if (!number(s,awg[k-JC])) return false;
            } else if (k<I1) {
                if (!wg_awg_parse_range(s,&v->awg.h[k-H1])) return false;
            } else v->awg.i[k-I1]=s;
        }
    }
    return v->address && v->endpoint && (seen&(1u<<ALLOWED)) &&
        key_valid(v->private_key) && key_valid(v->public_key) &&
        (!*v->psk || key_valid(v->psk)) && v->mtu>=VPN_MTU_MIN+v->awg.s4 &&
        !wg_awg_validate(&v->awg);
}

static void install(tunnel_t *v)
{
    free(vpn_private_key); free(vpn_public_key); free(vpn_preshared_key);
    free(vpn_endpoint); free(vpn_address); free(vpn_netmask); free(vpn_dns);
    vpn_private_key=v->private_key;
    vpn_public_key=v->public_key;
    vpn_preshared_key=v->psk;
    vpn_endpoint=v->endpoint;
    vpn_address=v->address;
    vpn_netmask=v->mask;
    vpn_dns=v->dns;
    vpn_mtu=v->mtu;
    vpn_port=v->port;
    vpn_keepalive=v->keepalive;
    vpn_proto=v->amnezia;
}

void rb27_routes_load(void)
{
    bool suspend=esp_reset_reason()==ESP_RST_SW && pause_next==PAUSE_MAGIC;
    pause_next=0;
    if (rb27_safe_mode()) return;
    original_enabled=vpn_enabled!=0;
    if (!rb27_load_record(ROUTES_KEY,&routes,sizeof(routes))) {
        routes=(routes_t){0};
        if (rb27_load_record(ROUTES_KEY,&routes,offsetof(routes_t,bssid)) && routes.version==1)
            routes.version=2;
        else routes=(routes_t){.version=2};
    }
    if (!valid(&routes)) routes=(routes_t){.version=2};
    for (unsigned i=0;i<VPNS;++i) {
        vpn_record_t *r=malloc(sizeof(*r));
        if (!r) continue;
        tunnel_t parsed;
        if (rb27_load_record(vpn_keys[i],r,sizeof(*r)) && parse_conf(r,&parsed)) {
            memcpy(names[i],r->name,sizeof(r->name));
            if (routes.active==i+1) {
                active_file=r;
                tunnel=parsed;
                install(&tunnel);
                continue; // the live tunnel borrows its strings from r
            }
        }
        free(r);
    }
    if (routes.active) {
        // Missing/corrupt selected slot must never connect to a different peer.
        broken=!active_file;
        vpn_enabled=vpn_route_all=vpn_killswitch=1;
    }
    if (routes.count) {
        // Leave the WAN as lwIP's default, including the shared DNS relay.
        vpn_route_all=0;
        vpn_dns="";
    }
    paused=suspend && vpn_enabled;
}

const wg_awg_config_t *rb27_routes_awg(void)
{
    return tunnel.amnezia ? &tunnel.awg : NULL;
}

bool rb27_vpn_paused(void) { return paused || broken; }

esp_err_t rb27_toggle_vpn(void)
{
    if (!vpn_enabled || broken || rb_trial_pending() || rb27_safe_mode())
        return ESP_ERR_INVALID_STATE;
    pause_next=paused ? 0 : PAUSE_MAGIC;
    rb27_reboot();
    return ESP_OK;
}

void rb27_routes_init(void) { /* loaded before network startup */ }

static unsigned first_network(void)
{
    if (routes.preferred) return routes.preferred;
    if (rb27_travel()) {
        for (int i=0;i<NETWORKS;i++)
            if (routes.network[i].ssid[0]) return i+1;
    }
    return 0;
}

bool rb27_routes_travel(void)
{
    return !rb27_safe_mode() && (rb27_travel() || routes.preferred);
}

static unsigned next_network(unsigned previous)
{
    if (!previous || !(routes.automatic || rb27_travel())) return first_network();
    for (unsigned step=0;step<NETWORKS;step++) {
        unsigned i=(previous+step)%NETWORKS;
        if (routes.network[i].ssid[0]) return i+1;
    }
    return 0;
}

static void pin_network(wifi_config_t *cfg,unsigned slot)
{
    memcpy(cfg->sta.bssid,routes.bssid[slot],6);
    cfg->sta.bssid_set=unicast(cfg->sta.bssid);
}

void rb30_pin_original(wifi_config_t *cfg) { pin_network(cfg,0); }

// Called only by the existing WAN monitor, every ten seconds outside surveys.
// Each esp_wifi_connect performs a directed scan of one known SSID. Stay on a
// working association even when Internet probes fail behind a hotel portal.
void rb27_routes_reconnect(wifi_ap_record_t *connected)
{
    static unsigned no_lease;
    bool up=esp_wifi_sta_get_ap_info(connected)==ESP_OK;
    if (!first_network()) {
        if (!up) esp_wifi_connect();
        return;
    }
    if (up) {
        esp_netif_t *sta=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        esp_netif_ip_info_t info;
        if (sta && esp_netif_get_ip_info(sta,&info)==ESP_OK && info.ip.addr) {
            no_lease=0;
            return;
        }
        if (++no_lease<4) return;
        no_lease=0;
        esp_wifi_disconnect();
        return;
    }
    no_lease=0;
    unsigned slot=next_network(atomic_load(&attempting));
    if (!slot) return;
    const network_t *n=&routes.network[slot-1];
    wifi_config_t cfg={0};
    copy_wifi_ssid(cfg.sta.ssid,n->ssid);
    pin_network(&cfg,slot);
    if (!n->open) {
        memcpy(cfg.sta.password,n->password,strlen(n->password));
        cfg.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
        cfg.sta.pmf_cfg.capable=true;
    }
    atomic_store(&attempting,slot);
    if (esp_wifi_set_config(WIFI_IF_STA,&cfg)==ESP_OK) esp_wifi_connect();
}

#if IP_FORWARD_ALLOW_TX_ON_RX_NETIF
#error "Selective VPN requires lwIP to reject forwarding back onto the input netif"
#endif

// Both callbacks run synchronously in the lwIP core. Save the MAC decision
// only during this packet's ethernet_input call, before Ethernet is stripped.
// A DHCP lease change cannot move policy from one client to another.
static struct netif *ap_input;
static bool selected;
err_t __real_ethernet_input(struct pbuf *p, struct netif *inp);
err_t __wrap_ethernet_input(struct pbuf *p, struct netif *inp)
{
    if (!routes.count) return __real_ethernet_input(p,inp);
    struct netif *previous=ap_input;
    bool was_selected=selected;
    ap_input=NULL;
    selected=false;
    if (p->len>=14 && my_ap_ip && netif_ip4_addr(inp)->addr==my_ap_ip) {
        ap_input=inp;
        const uint8_t *src=(const uint8_t *)p->payload+6;
        for (unsigned i=0;i<routes.count;i++) {
            if (!memcmp(routes.mac[i],src,6)) {
                selected=true;
                break;
            }
        }
    }
    err_t result=__real_ethernet_input(p,inp);
    ap_input=previous;
    selected=was_selected;
    return result;
}

static bool link_ready(struct netif *n)
{
    return n && netif_is_up(n) && netif_is_link_up(n);
}

struct netif *__real_ip4_route_src_hook(const ip4_addr_t *src,const ip4_addr_t *dest);
struct netif *__wrap_ip4_route_src_hook(const ip4_addr_t *src,const ip4_addr_t *dest)
{
    // ip4_forward passes the two ip_data addresses, unlike local outputs.
    // Returning NULL would fall back to the WAN. Returning the input interface
    // makes ip4_forward drop this packet before NAPT if the tunnel is down.
    if (ap_input && src==ip4_current_src_addr() && dest==ip4_current_dest_addr() &&
        ((dest->addr^my_ap_ip)&htonl(0xffffff00u))) {
        struct netif *wg=rb27_vpn_netif();
        if (selected) return link_ready(wg) ? wg : ap_input;
        // Even a route matching WireGuard's connected subnet must not carry
        // an unselected client's traffic. The WAN stays the default here.
        struct netif *wan=netif_default;
        return wan!=wg && link_ready(wan) ? wan : ap_input;
    }
    return __real_ip4_route_src_hook(src,dest);
}

static void add_pin(cJSON *out,const char *key,const uint8_t *m)
{
    if (!unicast(m)) return;
    char mac[18];
    snprintf(mac,sizeof(mac),"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);
    cJSON_AddStringToObject(out,key,mac);
}

void rb27_routes_status(cJSON *out)
{
    cJSON_AddNumberToObject(out,"active",routes.active);
    cJSON_AddBoolToObject(out,"legacyEnabled",original_enabled);
    cJSON_AddBoolToObject(out,"up",link_ready(rb27_vpn_netif()));
    cJSON_AddBoolToObject(out,"paused",paused);
    cJSON_AddBoolToObject(out,"invalid",broken);
    cJSON_AddBoolToObject(out,"station",router_wifi_primary());
    cJSON_AddBoolToObject(out,"travel",rb27_travel());
    cJSON_AddNumberToObject(out,"preferred",routes.preferred);
    cJSON_AddNumberToObject(out,"attempting",atomic_load(&attempting));
    cJSON_AddBoolToObject(out,"automatic",routes.automatic);
    add_pin(out,"bssid",routes.bssid[0]);
    wifi_ap_record_t ap={0};
    if (router_wifi_primary() && esp_wifi_sta_get_ap_info(&ap)==ESP_OK)
        add_pin(out,"connectedBssid",ap.bssid);
    cJSON *clients=cJSON_AddArrayToObject(out,"clients");
    cJSON *vpns=cJSON_AddArrayToObject(out,"vpns");
    cJSON *networks=cJSON_AddArrayToObject(out,"networks");
    if (!clients || !vpns || !networks) return;
    for (unsigned i=0;i<routes.count;i++) {
        char mac[18];
        const uint8_t *m=routes.mac[i];
        snprintf(mac,sizeof(mac),"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);
        cJSON_AddItemToArray(clients,cJSON_CreateString(mac));
    }
    for (unsigned i=0;i<VPNS;++i)
        cJSON_AddItemToArray(vpns,cJSON_CreateString(names[i]));
    for (unsigned i=0;i<NETWORKS;++i) {
        cJSON *n=cJSON_CreateObject();
        if (!n) return;
        cJSON_AddItemToArray(networks,n);
        cJSON_AddStringToObject(n,"ssid",routes.network[i].ssid);
        cJSON_AddBoolToObject(n,"open",routes.network[i].open);
        add_pin(n,"bssid",routes.bssid[i+1]);
    }
}

static int slot_number(const cJSON *in)
{
    const cJSON *slot=cJSON_GetObjectItemCaseSensitive(in,"slot");
    if (!cJSON_IsNumber(slot) || slot->valuedouble!=slot->valueint || slot->valueint<0)
        return -1;
    return slot->valueint;
}

static bool copy_field(const cJSON *in, const char *key, char *dest, size_t size)
{
    const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,key));
    if (!s || strlen(s)>=size) return false;
    memcpy(dest,s,strlen(s)+1);
    return true;
}

static esp_err_t vpn_slot(const cJSON *in, int slot, bool remove)
{
    if (slot<1 || slot>(int)VPNS || routes.active==slot) return ESP_ERR_INVALID_ARG;
    vpn_record_t *r=calloc(1,sizeof(*r));
    if (!r) return ESP_ERR_NO_MEM;
    r->version=1;
    esp_err_t err=ESP_ERR_INVALID_ARG;
    if (!remove) {
        if (!copy_field(in,"name",r->name,sizeof(r->name)) ||
            !copy_field(in,"conf",r->conf,sizeof(r->conf))) goto done;
        tunnel_t parsed;
        if (!parse_conf(r,&parsed)) goto done;
        // Parsing tokenizes the buffer. Persist the original, validated input.
        copy_field(in,"conf",r->conf,sizeof(r->conf));
    }
    err=rb27_save_record(vpn_keys[slot-1],r,sizeof(*r));
done:
    free(r);
    return err;
}

static bool read_pin(const cJSON *in,uint8_t mac[6])
{
    const cJSON *field=cJSON_GetObjectItemCaseSensitive(in,"bssid");
    if (!field) return true;
    const char *s=cJSON_GetStringValue(field);
    if (!s) return false;
    if (*s) return parse_mac(s,mac);
    memset(mac,0,6);
    return true;
}

esp_err_t rb27_routes_action(const char *op, const cJSON *in, cJSON *out)
{
    int slot=slot_number(in);
    if (slot<0) return ESP_ERR_INVALID_ARG;
    routes_t next=routes;
    if (!strcmp(op,"vpnSave") || !strcmp(op,"vpnRemove"))
        return vpn_slot(in,slot,!strcmp(op,"vpnRemove"));
    if (!strcmp(op,"vpnSelect")) {
        const cJSON *clients=cJSON_GetObjectItemCaseSensitive(in,"clients");
        if (slot>(int)VPNS || (slot && !names[slot-1][0]) || !cJSON_IsArray(clients) ||
            cJSON_GetArraySize(clients)>CLIENTS) return ESP_ERR_INVALID_ARG;
        next.active=slot;
        next.count=0;
        memset(next.mac,0,sizeof(next.mac));
        const cJSON *entry;
        cJSON_ArrayForEach(entry,clients) {
            if (!parse_mac(cJSON_GetStringValue(entry),next.mac[next.count++]))
                return ESP_ERR_INVALID_ARG;
        }
        if (next.count && !slot && !original_enabled) return ESP_ERR_INVALID_ARG;
    } else if (!strcmp(op,"wifiSelect")) {
        const cJSON *automatic=cJSON_GetObjectItemCaseSensitive(in,"automatic");
        if (slot>NETWORKS || !cJSON_IsBool(automatic)) return ESP_ERR_INVALID_ARG;
        if (!slot && !read_pin(in,next.bssid[0])) return ESP_ERR_INVALID_ARG;
        next.preferred=slot;
        next.automatic=cJSON_IsTrue(automatic);
    } else if (!strcmp(op,"wifiSave") || !strcmp(op,"wifiRemove")) {
        if (!slot || slot>NETWORKS) return ESP_ERR_INVALID_ARG;
        network_t *n=&next.network[slot-1];
        *n=(network_t){0};
        memset(next.bssid[slot],0,6);
        if (!strcmp(op,"wifiSave")) {
            const cJSON *open=cJSON_GetObjectItemCaseSensitive(in,"open");
            if (!cJSON_IsBool(open) || !copy_field(in,"ssid",n->ssid,sizeof(n->ssid)) ||
                !n->ssid[0] || !copy_field(in,"password",n->password,sizeof(n->password)))
                return ESP_ERR_INVALID_ARG;
            n->open=cJSON_IsTrue(open);
            if (!strcmp(n->ssid,routes.network[slot-1].ssid))
                memcpy(next.bssid[slot],routes.bssid[slot],6);
            if (!read_pin(in,next.bssid[slot])) return ESP_ERR_INVALID_ARG;
        }
    } else return ESP_ERR_INVALID_ARG;
    if (!valid(&next)) return ESP_ERR_INVALID_ARG;
    // Remain readable by 2.9 until a pin is actually requested. Clearing
    // the final pin restores the old layout on the same atomic NVS write.
    for (unsigned i=0;i<=NETWORKS;i++)
        if (unicast(next.bssid[i])) return rb27_save_record(ROUTES_KEY,&next,sizeof(next));
    next.version=1;
    return rb27_save_record(ROUTES_KEY,&next,offsetof(routes_t,bssid));
}
#endif
