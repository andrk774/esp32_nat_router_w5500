#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <inttypes.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "ping/ping_sock.h"
#include "lwip/sockets.h"
#include "lwip/pbuf.h"
#include "router_runtime.h"
#include "cJSON.h"
#include "router_globals.h"
#include "router_settings.h"
#include "client_policy.h"
#include "usb_modem_uplink.h"
#include "ota_trial.h"

#define TAG "wan"
#define POINTS 60
#define DIAGNOSE 1u
#define RESTART_MODEM 2u

typedef struct {
    esp_netif_t *netif;
    esp_netif_ip_info_t info;
    uint32_t dns;
    health_t probes;
    bool up;
    int dns_ok, internet;
    atomic_int gateway_ok;
    atomic_bool ping_running;
    atomic_uint subnet, mask;
} link_t;
static link_t links[2];
static atomic_int selected_mode;
static TaskHandle_t monitor;
static bool usb_ready;
static unsigned usb_slot;
static esp_netif_t *station;
static const char *const labels[] = {"Offline","Ethernet (W5500)","Wi-Fi STA",
    "USB modem (PPP)","USB modem (RNDIS)","USB modem (ECM)"};

typedef struct { uint32_t cpu, ram, rx, tx; } point_t;
typedef struct {
    point_t history[POINTS];
    unsigned pos,count;
    uint32_t free, ip, gateway, dns;
    uint64_t rx,tx;
    int gateway_ok, dns_ok, internet, rssi;
    wan_mode_t mode;
    char operator_name[48], network[32];
} snapshot_t;
static snapshot_t snapshot = {.gateway_ok=-1,.dns_ok=-1,.internet=-1,.rssi=-999};
static portMUX_TYPE stats_lock = portMUX_INITIALIZER_UNLOCKED;

const char *router_active_label(void) { return labels[atomic_load(&selected_mode)]; }
bool router_ppp_active(void) { return atomic_load(&selected_mode) == WAN_PPP; }

// SoftAP supports only one BSS. The temporary guest BSS has a single station.
// Allow ARP, DHCP and our resolver, then public IPv4 outside both uplink LANs.
bool router_guest_allows(const struct pbuf *p)
{
    if (!router_guest_active()) return true;
    uint8_t frame[38];
    if (!p || pbuf_copy_partial(p,frame,sizeof(frame),0) < 34) return false;
    if (frame[12]!=8) return false;
    if (frame[13]==6) return true;
    if (frame[13]!=0 || frame[14]!=0x45) return false;
    uint32_t dst;
    memcpy(&dst,frame+30,4);
    if (frame[23]==17 && p->tot_len>=38 && !(frame[20]&0x3f) && !frame[21]) {
        unsigned port=frame[36]*256u+frame[37];
        if (port==67 && (dst==UINT32_MAX || dst==my_ap_ip)) return true;
        if (port==53 && dst==my_ap_ip) return true;
    }
    if (!guest_destination(ntohl(dst)) || ((dst^my_ap_ip)&htonl(0xffffff00u))==0) return false;
    for (int i=0;i<2;i++) {
        uint32_t mask=atomic_load(&links[i].mask);
        if (mask && ((dst^atomic_load(&links[i].subnet))&mask)==0) return false;
    }
    return dst!=my_ip && dst!=vpn_tunnel_ip;
}

void router_wifi_configure(void)
{
    station=esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(esp_netif_set_hostname(station,hostname));
    if (valid_static_ipv4(static_ip,subnet_mask,gateway_addr)) {
        esp_netif_ip_info_t ip = { .ip.addr=inet_addr(static_ip),
            .gw.addr=inet_addr(gateway_addr), .netmask.addr=inet_addr(subnet_mask) };
        esp_netif_dhcpc_stop(station);
        ESP_ERROR_CHECK(esp_netif_set_ip_info(station,&ip));
        esp_netif_dns_info_t dns = {0};
        dns.ip.type = ESP_IPADDR_TYPE_V4;
        dns.ip.u_addr.ip4.addr = inet_addr(ap_dns && *ap_dns ? ap_dns : "1.1.1.1");
        esp_netif_set_dns_info(station, ESP_NETIF_DNS_MAIN, &dns);
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(ap_disabled ? WIFI_MODE_STA : WIFI_MODE_APSTA));
    wifi_config_t cfg={0};
    copy_wifi_ssid(cfg.sta.ssid,router_profile.wifi_ssid);
    if (!router_profile.wifi_open)
        strlcpy((char *)cfg.sta.password,router_profile.wifi_password,sizeof(cfg.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg));
}

static void ping_result(esp_ping_handle_t ping, void *ctx)
{
    link_t *l=ctx;
    uint32_t received=0;
    esp_ping_get_profile(ping,ESP_PING_PROF_REPLY,&received,sizeof(received));
    atomic_store(&l->gateway_ok, received>0);
    esp_ping_delete_session(ping);
    atomic_store(&l->ping_running,false);
}

static void ping_gateway(link_t *l)
{
    if (!l->info.gw.addr || atomic_exchange(&l->ping_running,true)) return;
    esp_ping_config_t cfg=ESP_PING_DEFAULT_CONFIG();
    cfg.count=1;
    cfg.timeout_ms=750;
    cfg.interval_ms=1000;
    cfg.interface=esp_netif_get_netif_impl_index(l->netif);
    ip_addr_set_ip4_u32(&cfg.target_addr,l->info.gw.addr);
    esp_ping_callbacks_t cb={.cb_args=l,.on_ping_end=ping_result};
    esp_ping_handle_t ping=NULL;
    if (esp_ping_new_session(&cfg,&cb,&ping)==ESP_OK) {
        if (esp_ping_start(ping)==ESP_OK) return;
        esp_ping_delete_session(ping);
    }
    atomic_store(&l->ping_running,false);
    atomic_store(&l->gateway_ok,-1);
}

// Bind to the specific interface, including when probing an inactive uplink.
// A failed Ethernet probe must never succeed by travelling over the backup.
static int open_probe(link_t *l, int type)
{
    struct ifreq iface={0};
    if (esp_netif_get_netif_impl_name(l->netif,iface.ifr_name)!=ESP_OK) return -1;
    int fd=socket(AF_INET,type,0);
    if (fd<0) return -1;
    if (setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,&iface,sizeof(iface))<0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int dns_check(link_t *l)
{
    if (!l->dns) return -1;
    int fd=open_probe(l,SOCK_DGRAM);
    if (fd<0) return -1;
    uint8_t query[]={0,0,1,0,0,1,0,0,0,0,0,0,7,'e','x','a','m','p','l','e',3,'c','o','m',0,0,1,0,1};
    esp_fill_random(query,2);
    struct timeval tv={.tv_usec=800000};
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(53),.sin_addr.s_addr=l->dns};
    uint8_t reply[512];
    bool ok=setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv))==0 &&
        connect(fd,(struct sockaddr *)&addr,sizeof(addr))==0 &&
        send(fd,query,sizeof(query),0)==sizeof(query) &&
        recv(fd,reply,sizeof(reply),0)>=12 && !memcmp(query,reply,2) &&
        (reply[2]&0x80) && !(reply[3]&15) && (reply[6] || reply[7]);
    close(fd);
    return ok;
}

static int internet_check(link_t *l, uint32_t address)
{
    int fd=open_probe(l,SOCK_STREAM);
    if (fd<0) return -1;
    struct sockaddr_in dst={.sin_family=AF_INET,.sin_port=htons(443),.sin_addr.s_addr=address};
    int ok=0;
    if (fcntl(fd,F_SETFL,O_NONBLOCK)==0) {
        if (connect(fd,(struct sockaddr *)&dst,sizeof(dst))==0) ok=1;
        else if (errno==EINPROGRESS) {
            fd_set write_set;
            FD_ZERO(&write_set);
            FD_SET(fd,&write_set);
            struct timeval tv={.tv_usec=950000};
            if (select(fd+1,NULL,&write_set,NULL,&tv)>0) {
                int error=0;
                socklen_t len=sizeof(error);
                ok=getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&len)==0 && !error;
            }
        }
    }
    close(fd);
    return ok;
}

static void inspect(link_t *l)
{
    esp_netif_ip_info_t info={0};
    bool up=l->netif && esp_netif_is_netif_up(l->netif) &&
        esp_netif_get_ip_info(l->netif,&info)==ESP_OK && info.ip.addr;
    if (!up || !l->up || l->info.ip.addr!=info.ip.addr) {
        l->probes=(health_t){0};
        l->dns_ok=l->internet=-1;
        atomic_store(&l->gateway_ok,-1);
    }
    l->up=up;
    l->info=info;
    atomic_store(&l->subnet,info.ip.addr);
    atomic_store(&l->mask,info.netmask.addr);
    l->dns=0;
    if (up) {
        esp_netif_dns_info_t dns={0};
        if (esp_netif_get_dns_info(l->netif,ESP_NETIF_DNS_MAIN,&dns)==ESP_OK &&
            dns.ip.type==ESP_IPADDR_TYPE_V4) l->dns=dns.ip.u_addr.ip4.addr;
        if (ap_dns && *ap_dns) l->dns=inet_addr(ap_dns);
        if (!l->dns || l->dns==my_ap_ip) l->dns=inet_addr("1.1.1.1");
    }
}

static void diagnose(link_t *l)
{
    if (!l->up) return;
    ping_gateway(l);
    l->dns_ok=dns_check(l);
    l->internet=internet_check(l,inet_addr("1.1.1.1"));
    if (l->internet==0) l->internet=internet_check(l,inet_addr("8.8.8.8"));
    if (l->internet>=0) record_probe(&l->probes,l->internet==1);
}

static void sample_chart(int64_t now)
{
    static int64_t previous;
    static uint32_t idle;
    static uint64_t rx,tx;
    uint32_t current=0;
    for (int core=0;core<portNUM_PROCESSORS;core++)
        current+=ulTaskGetIdleRunTimeCounterForCore(core);
    uint64_t r=get_sta_bytes_received(),t=get_sta_bytes_sent();
    if (previous) {
        uint64_t dt=now-previous;
        uint32_t idle_percent=(uint64_t)(current-idle)*100/(dt*portNUM_PROCESSORS);
        size_t free=heap_caps_get_free_size(MALLOC_CAP_8BIT);
        size_t total=heap_caps_get_total_size(MALLOC_CAP_8BIT);
        point_t point={.cpu=idle_percent<100?100-idle_percent:0,.ram=100-free*100/total,
            .rx=r>=rx?(r-rx)*1000000/dt:0,.tx=t>=tx?(t-tx)*1000000/dt:0};
        portENTER_CRITICAL(&stats_lock);
        snapshot.history[snapshot.pos]=point;
        snapshot.pos=(snapshot.pos+1)%POINTS;
        if (snapshot.count<POINTS) snapshot.count++;
        snapshot.free=free;
        portEXIT_CRITICAL(&stats_lock);
    }
    previous=now;
    idle=current;
    rx=r;
    tx=t;
}

static void publish_status(int index)
{
    link_t *l=index>=0 ? &links[index] : NULL;
    uint64_t rx=get_sta_bytes_received(),tx=get_sta_bytes_sent();
    portENTER_CRITICAL(&stats_lock);
    snapshot.mode=atomic_load(&selected_mode);
    snapshot.ip=l?l->info.ip.addr:0;
    snapshot.gateway=l?l->info.gw.addr:0;
    snapshot.dns=l?l->dns:0;
    snapshot.gateway_ok=l?atomic_load(&l->gateway_ok):-1;
    snapshot.dns_ok=l?l->dns_ok:-1;
    snapshot.internet=l?l->internet:-1;
    snapshot.rx=rx;
    snapshot.tx=tx;
    portEXIT_CRITICAL(&stats_lock);
}

static void modem_read(void)
{
    char op[48]={0},network[32]={0};
    int rssi=-999;
    usb_modem_info(op,sizeof(op),&rssi,network,sizeof(network));
    portENTER_CRITICAL(&stats_lock);
    memcpy(snapshot.operator_name,op,sizeof(op));
    memcpy(snapshot.network,network,sizeof(network));
    snapshot.rssi=rssi;
    portEXIT_CRITICAL(&stats_lock);
}

static void monitor_task(void *arg)
{
    int active=-1;
    uint32_t commands=0, previous_ip=0, previous_dns=0;
    int64_t probe_at=0,chart_at=0,modem_at=0,reconnect_at=0;
    int64_t unhealthy_since=0,last_reset=0;
    bool backup=router_profile.backup!=WAN_NONE;
    for (;;) {
        int64_t now=esp_timer_get_time(), sec=now/1000000;
        if (now>=chart_at) {
            client_policy_tick();
            sample_chart(now);
            chart_at=now+5000000;
        }
        if (station && sec>=reconnect_at) {
            wifi_ap_record_t connected;
            if (esp_wifi_sta_get_ap_info(&connected)!=ESP_OK) esp_wifi_connect();
            reconnect_at=sec+10;
        }
        inspect(&links[0]);
        inspect(&links[1]);
        int next=preferred_link(active,links[0].up,links[1].up,links[0].probes,links[1].probes);
        link_t *l=next>=0?&links[next]:NULL;
        uint32_t ip=l?l->info.ip.addr:0, dns=l?l->dns:0;
        if (next!=active || previous_ip!=ip || previous_dns!=dns) {
            int mode=next<0?WAN_NONE:next?router_profile.backup:router_profile.mode;
            atomic_store(&selected_mode,mode);
            router_link_change(l?l->netif:NULL,ip,dns);
            // Retry after a transient default-route failure, even on an
            // unchanged DHCP lease.
            active=ap_connect ? next : -1;
            previous_ip=ap_connect ? ip : 0;
            previous_dns=dns;
        }
        publish_status(active);
        if ((commands&DIAGNOSE) || sec>=probe_at) {
            diagnose(&links[0]);
            if (backup) diagnose(&links[1]);
            probe_at=sec+(backup || router_profile.watchdog ? 15 : 60);
            publish_status(active);
        }
        if (usb_ready) {
            link_t *modem=&links[usb_slot];
            if (modem->up && modem->probes.failures<3) unhealthy_since=0;
            else if (!unhealthy_since) unhealthy_since=sec;
            bool stale=unhealthy_since && sec-unhealthy_since>=120;
            if ((commands&RESTART_MODEM) ||
                (router_profile.watchdog && stale && sec-last_reset>=180 && !ota_trial_pending())) {
                ESP_LOGI(TAG,"USB re-enumeration: %s",esp_err_to_name(usb_modem_restart()));
                last_reset=sec;
                unhealthy_since=0;
                modem_at=sec+20;
            } else if (sec>=modem_at || (commands&DIAGNOSE)) {
                modem_read();
                modem_at=sec+60;
            }
        }
        commands=0;
        xTaskNotifyWait(0,UINT32_MAX,&commands,pdMS_TO_TICKS(1000));
    }
}

void router_start(esp_netif_t *primary)
{
    links[0].netif=station ? station : primary;
    usb_slot=router_profile.backup?1:0;
    wan_mode_t mode=usb_slot ? router_profile.backup : router_profile.mode;
    if (mode>=WAN_PPP) {
        usb_modem_configure(wan_name(mode),router_profile.apn);
        esp_netif_t *usb=NULL;
        esp_err_t err=usb_modem_uplink_init(&usb);
        if (err==ESP_OK) err=usb_modem_uplink_start();
        if (err==ESP_OK) {
            links[usb_slot].netif=usb_modem_uplink_netif();
            usb_ready=links[usb_slot].netif!=NULL;
        } else ESP_LOGE(TAG,"USB modem unavailable: %s",esp_err_to_name(err));
    }
    snapshot.free=heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (xTaskCreate(monitor_task,"wan",8192,NULL,4,&monitor)!=pdPASS) {
        router_services_ok=false;
        ESP_LOGE(TAG,"Failed to start WAN manager");
    }
}

esp_err_t router_request(bool restart)
{
    if (!monitor || (restart && (!usb_ready || ota_trial_pending()))) return ESP_ERR_INVALID_STATE;
    return xTaskNotify(monitor,restart?RESTART_MODEM:DIAGNOSE,eSetBits)==pdPASS ? ESP_OK : ESP_FAIL;
}

static void result(cJSON *root, const char *key, int value)
{
    if (value<0) cJSON_AddNullToObject(root,key);
    else cJSON_AddBoolToObject(root,key,value!=0);
}

static void address(cJSON *root, const char *key, uint32_t ip)
{
    char buf[16]="";
    if (ip) inet_ntop(AF_INET,&ip,buf,sizeof(buf));
    cJSON_AddStringToObject(root,key,buf);
}

void router_wan_status(cJSON *root)
{
    snapshot_t s;
    portENTER_CRITICAL(&stats_lock);
    s=snapshot;
    portEXIT_CRITICAL(&stats_lock);
    address(root,"ip",s.ip);
    address(root,"gateway",s.gateway);
    address(root,"dns",s.dns);
    cJSON_AddBoolToObject(root,"connected",s.ip!=0);
    cJSON_AddStringToObject(root,"mode",wan_name(s.mode));
    result(root,"gatewayOk",s.gateway_ok);
    result(root,"dnsOk",s.dns_ok);
    result(root,"internet",s.internet);
    cJSON_AddStringToObject(root,"operator",s.operator_name);
    cJSON_AddStringToObject(root,"network",s.network);
    if (s.rssi==-999) cJSON_AddNullToObject(root,"rssi");
    else cJSON_AddNumberToObject(root,"rssi",s.rssi);
    cJSON_AddNumberToObject(root,"rx",s.rx);
    cJSON_AddNumberToObject(root,"tx",s.tx);
    cJSON_AddNumberToObject(root,"free",s.free);
    point_t latest=s.history[(s.pos+POINTS-1)%POINTS];
    cJSON_AddNumberToObject(root,"cpu",latest.cpu);
    cJSON_AddNumberToObject(root,"ram",latest.ram);
    cJSON *points=cJSON_AddArrayToObject(root,"history");
    for (unsigned i=0;i<s.count;i++) {
        point_t p=s.history[(s.pos+POINTS-s.count+i)%POINTS];
        cJSON *row=cJSON_CreateObject();
        if (!row) break;
        cJSON_AddItemToArray(points,row);
        cJSON_AddNumberToObject(row,"cpu",p.cpu);
        cJSON_AddNumberToObject(row,"ram",p.ram);
        cJSON_AddNumberToObject(row,"rx",p.rx);
        cJSON_AddNumberToObject(row,"tx",p.tx);
    }
}
#endif
