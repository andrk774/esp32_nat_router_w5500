#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <errno.h>
#include <time.h>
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
#include "lwip/netdb.h"
#include "lwip/ip4.h"
#include "lwip/ip.h"
#include "lwip/inet_chksum.h"
#include "lwip/pbuf.h"
#include "lwip/netif.h"
#include "esp_netif_net_stack.h"
#include "router_runtime.h"
#include "vpn_config.h"
#include "cJSON.h"
#include "router_globals.h"
#include "router_settings.h"
#include "client_policy.h"
#include "usb_modem_uplink.h"
#include "link_quality.h"
#include "rb_services.h"
#include "rb_display.h"
#include "rb27.h"
#include "rb31_diag.h"
#include "rb32_guard.h"
#include "rb27_network.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "rb29_health.h"
#include "rb27_health_probe.h"
#include "rb27_family.h"
#include "rb27_rules.h"
#include "rb27_modem.h"
#include "rb27_modem_ppp.h"
#include "rb28_rules.h"
#include "rb27_routes.h"

#define TAG "wan"
#define POINTS 60
#define DIAGNOSE 1u
#define RESTART_MODEM 2u
#define READ_MODEM 4u
#define SCAN_WIFI 8u
#define PROBES_DONE 16u
#define USB_ONLY 32u
#define SCAN_NETWORKS 12

typedef struct {
    esp_netif_t *netif;
    esp_netif_ip_info_t info;
    uint32_t dns;
    health_t probes;
    link_history_t history;
    ping_window_t pings;
    atomic_uint generation;
    unsigned ping_generation;
    bool up;
    int dns_ok, internet;
    atomic_int gateway_ok;
    atomic_bool ping_running;
    atomic_uint subnet, mask;
} link_t;
static link_t links[2];
static rb29_window_t latency_history[2];
static atomic_int jitter[2]={-1,-1},idle_ms[2]={-1,-1},load_ms[2]={-1,-1};
static atomic_int measurements[2][4],warnings[2];
static atomic_uint main_stable,failover_ms;
static atomic_bool waiting;
static stable_link_t stability;
static atomic_bool speed_busy,hold_active;
static rb29_guard_t guard;
/* Exactly one diagnostic batch at a time. The worker owns the requests
 * from DIAGNOSE until PROBES_DONE. The monitor owns all route decisions. */
typedef struct {
    esp_netif_t *netif;
    unsigned generation,route_epoch;
    uint32_t dns;
    int dns_ok, internet, latency;
    uint32_t tested_dns;
    bool active;
} probe_job_t;
static probe_job_t jobs[2];
static route_proof_t proof; // owned by the WAN monitor
static atomic_int selected_mode;
static TaskHandle_t monitor, worker;
static bool usb_ready;
static unsigned usb_slot;
static esp_netif_t *station;
static const char *const labels[] = {"Offline","Ethernet (W5500)","Wi-Fi STA",
    "USB modem (PPP)","USB modem (RNDIS)","USB modem (ECM)"};

typedef struct { uint32_t cpu, ram, rx, tx; } point_t;
typedef struct {
    char ssid[33];
    uint8_t channel;
    int8_t rssi;
} network_t;
typedef struct {
    network_t networks[SCAN_NETWORKS];
    unsigned count, channel;
    bool busy, error, crowded;
} scan_t;
typedef struct {
    route_proof_t proof;
    unsigned epoch, lease;
    point_t history[POINTS];
    unsigned pos,count;
    uint32_t free, ip, gateway, dns;
    uint64_t rx,tx;
    int gateway_ok, dns_ok, internet, rssi;
    wan_mode_t mode;
    char operator_name[48], network[32];
    link_quality_t quality[2];
    scan_t scan;
} snapshot_t;
static snapshot_t snapshot = {
    .gateway_ok=-1,.dns_ok=-1,.internet=-1,.rssi=-999,
    .quality={{.latency=-1,.loss=-1,.stability=-1,.packet_loss=-1},
              {.latency=-1,.loss=-1,.stability=-1,.packet_loss=-1}}
};
static portMUX_TYPE stats_lock = portMUX_INITIALIZER_UNLOCKED;

const char *router_active_label(void) { return labels[atomic_load(&selected_mode)]; }
bool rb27_outbound_allowed(void)
{
    int mode=atomic_load(&selected_mode);
    return mode!=WAN_NONE && ap_connect && (mode<WAN_PPP || !rb27_mobile_blocked());
}

// Clients use one shared relay. The router's own resolver remains
// available to establish a tunnel, including after a WAN change.
bool rb27_dns_allowed(void)
{
    return rb27_outbound_allowed() &&
        (!(vpn_enabled && vpn_route_all && vpn_killswitch) || vpn_is_connected());
}

bool rb27_mobile_only(void) { return atomic_load(&selected_mode)>=WAN_PPP; }
bool router_ppp_active(void) { return atomic_load(&selected_mode) == WAN_PPP; }

bool rb_internet_ready(void)
{
    portENTER_CRITICAL(&stats_lock);
    bool ready = snapshot.mode != WAN_NONE && snapshot.internet == 1 && snapshot.dns_ok == 1;
    portEXIT_CRITICAL(&stats_lock);
    return ready;
}

void rb_display_status(int *internet, int *rssi, char operator_name[48], char network[32])
{
    portENTER_CRITICAL(&stats_lock);
    *internet=snapshot.mode==WAN_NONE ? 0 : snapshot.internet;
    *rssi=snapshot.rssi;
    memcpy(operator_name,snapshot.operator_name,sizeof(snapshot.operator_name));
    memcpy(network,snapshot.network,sizeof(snapshot.network));
    portEXIT_CRITICAL(&stats_lock);
}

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
    if (dst==my_ap_ip && frame[23]==6 && p->tot_len>=38 && !(frame[20]&0x3f) && !frame[21] &&
        frame[36]==0 && frame[37]==80 && rb29_portal_enabled()) return true;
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
    if (!rb27_routes_travel() && valid_static_ipv4(static_ip,subnet_mask,gateway_addr)) {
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
    rb30_pin_original(&cfg);
    if (!router_profile.wifi_open)
        strlcpy((char *)cfg.sta.password,router_profile.wifi_password,sizeof(cfg.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg));
}

static void ping_result(esp_ping_handle_t ping, void *ctx)
{
    link_t *l=ctx;
    uint32_t sent=0,received=0;
    bool valid=esp_ping_get_profile(ping,ESP_PING_PROF_REQUEST,&sent,sizeof(sent))==ESP_OK &&
        esp_ping_get_profile(ping,ESP_PING_PROF_REPLY,&received,sizeof(received))==ESP_OK && sent==1;
    if (valid) {
        portENTER_CRITICAL(&stats_lock);
        record_ping(&l->pings,received>0);
        portEXIT_CRITICAL(&stats_lock);
    }
    atomic_store(&l->gateway_ok,valid ? received>0 : -1);
    esp_ping_delete_session(ping);
    atomic_store(&l->ping_running,false);
}

static void ping_gateway(link_t *l)
{
    if (!l->info.gw.addr || atomic_exchange(&l->ping_running,true)) return;
    /* An old asynchronous callback can finish after DHCP changes the lease. */
    if (l->ping_generation!=l->generation) {
        // We own ping_running and the previous completion has returned.
        l->pings=(ping_window_t){0};
        atomic_store(&l->gateway_ok,-1);
    }
    l->ping_generation=l->generation;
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
static int open_probe(esp_netif_t *netif, int type)
{
    struct ifreq iface={0};
    if (esp_netif_get_netif_impl_name(netif,iface.ifr_name)!=ESP_OK) return -1;
    int fd=socket(AF_INET,type,type==SOCK_RAW?IPPROTO_ICMP:0);
    if (fd<0) return -1;
    if (setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,&iface,sizeof(iface))<0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int dns_check(const probe_job_t *job)
{
    if (!job->dns) return -1;
    int fd=open_probe(job->netif,SOCK_DGRAM);
    if (fd<0) return -1;
    uint8_t query[]={0,0,1,0,0,1,0,0,0,0,0,0,7,'e','x','a','m','p','l','e',3,'c','o','m',0,0,1,0,1};
    esp_fill_random(query,2);
    struct timeval tv={.tv_usec=800000};
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(53),.sin_addr.s_addr=job->dns};
    uint8_t reply[512];
    ssize_t received;
    bool ok=setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv))==0 &&
        connect(fd,(struct sockaddr *)&addr,sizeof(addr))==0 &&
        send(fd,query,sizeof(query),0)==sizeof(query) &&
        (received=recv(fd,reply,sizeof(reply),0))>0 &&
        dns_reply_matches(reply,received,dns_read16(query),query,sizeof(query)) &&
        !(reply[2]&2) && !(reply[3]&15) && (reply[6] || reply[7]);
    close(fd);
    return ok;
}

int rb31_dns_time(uint32_t server)
{
    if (rb27_doh_enabled() || vpn_enabled || !rb27_dns_allowed()) return -3;
    esp_netif_t *iface=esp_netif_get_default_netif();
    if (!iface) return -1;
    probe_job_t job={.netif=iface,.dns=server};
    int64_t start=esp_timer_get_time();
    return dns_check(&job)==1 ? (int)((esp_timer_get_time()-start+999)/1000) : -1;
}

static int connect_probe(int fd,uint32_t address,unsigned port)
{
    struct sockaddr_in dst={.sin_family=AF_INET,.sin_port=htons(port),.sin_addr.s_addr=address};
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
    return ok;
}

static int internet_check(probe_job_t *job, uint32_t address)
{
    int fd=open_probe(job->netif,SOCK_STREAM);
    if (fd<0) return -1;
    int64_t started=esp_timer_get_time();
    int ok=connect_probe(fd,address,443);
    if (ok) job->latency=(esp_timer_get_time()-started+500)/1000;
    close(fd);
    return ok;
}

// Only one user-requested test can run at a time. The worker owns sample
// until it publishes the result and clears speed_busy.
static struct {
    unsigned i,kind,generation;
    uint32_t local;
} sample;

static bool sample_allowed(unsigned i,unsigned test)
{
    int mode=i?router_profile.backup:router_profile.mode;
    if (test==RB30_PORTAL && (mode!=WAN_WIFI || mode!=selected_mode)) return false;
    return mode!=WAN_NONE && links[i].netif && atomic_load(&links[i].subnet) &&
        rb29_test_allowed(mode>=WAN_PPP,mode==selected_mode,rb27_mobile_blocked()) &&
        !rb_trial_pending() && !rb27_safe_mode() && !router_guest_active() && !rb30_light() &&
        (test>=RB30_MTU || time(NULL)>=1704067200);
}

static bool sample_fresh(void)
{
    link_t *l=&links[sample.i];
    return l->generation==sample.generation && l->subnet==sample.local &&
        sample_allowed(sample.i,sample.kind);
}
#include "rb27_health_transfer.h"

static int tcp_sample(unsigned i)
{
    probe_job_t probe={.netif=links[i].netif};
    return internet_check(&probe,rb29_endpoint(0))==1 ? probe.latency : -1;
}

// DNS bootstrap uses the system resolver. The HTTPS stream itself cannot
// fail over and neither transfer follows redirects.
static int speed_test(int *idle,int *load)
{
    unsigned i=sample.i;
    bool upload=sample.kind==RB30_UPLOAD;
    struct ifreq iface={0};
    if (esp_netif_get_netif_impl_name(links[i].netif,iface.ifr_name)!=ESP_OK) return -2;
    esp_http_client_config_t cfg={
        .url=upload ? "https://speed.cloudflare.com/__up" :
            "https://speed.cloudflare.com/__down?bytes=524288",
        .method=upload ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .crt_bundle_attach=esp_crt_bundle_attach,.timeout_ms=6000,
        .disable_auto_redirect=true,.if_name=&iface,.addr_type=HTTP_ADDR_TYPE_INET
    };
    if (!upload) *idle=tcp_sample(i);
    int result=-2;
    esp_http_client_handle_t c=esp_http_client_init(&cfg);
    int64_t deadline=esp_timer_get_time()+30000000;
    if (c && sample_fresh() && esp_http_client_open(c,upload ? RB30_UPLOAD_BYTES : 0)==ESP_OK) {
        if (upload) result=rb30_upload(c,deadline);
        else if (esp_http_client_fetch_headers(c)>=0 && esp_http_client_get_status_code(c)==200) {
            char block[1024];
            int64_t start=esp_timer_get_time(),pause=0;
            int total=0;
            while (total<524288 && sample_fresh() && esp_timer_get_time()<deadline) {
                int n=esp_http_client_read(c,block,524288-total<1024?524288-total:1024);
                if (n<=0) break;
                total+=n;
                if (!pause && total>=65536) {
                    int64_t t=esp_timer_get_time();
                    *load=tcp_sample(i);
                    pause=esp_timer_get_time()-t;
                }
            }
            int64_t elapsed=esp_timer_get_time()-start-pause;
            if (total==524288 && elapsed>0) result=(int)(8000LL*total/elapsed);
        }
    }
    if (c) esp_http_client_cleanup(c);
    return result;
}

static bool public_server(uint32_t addr)
{
    if (!guest_destination(ntohl(addr)) || !((addr^my_ap_ip)&htonl(0xffffff00u)) ||
        addr==vpn_tunnel_ip) return false;
    for (unsigned i=0;i<2;i++) {
        uint32_t mask=links[i].mask;
        if (mask && !((addr^links[i].subnet)&mask)) return false;
    }
    return true;
}

// One small HTTP status check, even when the clock is not synchronized.
// No redirects, credentials, cookies or returned HTML.
static int portal_test(void)
{
    static const char request[]="GET /generate_204 HTTP/1.1\r\n"
        "Host: connectivitycheck.gstatic.com\r\nConnection: close\r\n\r\n";
    struct addrinfo *res=NULL,hints={.ai_family=AF_INET,.ai_socktype=SOCK_STREAM};
    if (getaddrinfo("connectivitycheck.gstatic.com",NULL,&hints,&res)!=0 || !res) return -2;
    uint32_t server=((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    if (!public_server(server) || !sample_fresh()) return -2;
    int fd=open_probe(links[sample.i].netif,SOCK_STREAM);
    if (fd<0) return -2;
    char prefix[13];
    unsigned n=0;
    if (connect_probe(fd,server,80) && sample_fresh() &&
        send(fd,request,sizeof(request)-1,0)==sizeof(request)-1) {
        int64_t end=esp_timer_get_time()+3000000;
        while (n<sizeof(prefix)) {
            int64_t left=end-esp_timer_get_time();
            if (left<=0) break;
            struct timeval tv={.tv_sec=left/1000000,.tv_usec=left%1000000};
            fd_set read_set;
            FD_ZERO(&read_set);
            FD_SET(fd,&read_set);
            if (select(fd+1,&read_set,NULL,NULL,&tv)<=0) break;
            int count=recv(fd,prefix+n,sizeof(prefix)-n,0);
            if (count<=0) break;
            n+=count;
        }
    }
    close(fd);
    return rb30_portal_code(prefix,n);
}

// ESP-IDF's socket API lacks IP_MTU_DISCOVER. Build only an ICMP echo
// for the saved first check address, capped at the outgoing netif's MTU.
// lwIP's local ip4_output_if can fragment even a DF packet above this MTU.
static esp_err_t send_echo(void *arg)
{
    rb30_echo_t *e=arg;
    struct netif *n=esp_netif_get_netif_impl(links[sample.i].netif);
    if (!n || !netif_is_up(n) || !netif_is_link_up(n) ||
        netif_ip4_addr(n)->addr!=sample.local || n->mtu<RB30_ECHO_MIN) return ESP_FAIL;
    if (e->bytes>n->mtu) e->bytes=n->mtu;
    struct pbuf *p=pbuf_alloc(PBUF_LINK,e->bytes,PBUF_RAM);
    if (!p) return ESP_ERR_NO_MEM;
    uint8_t *data=p->payload;
    rb30_echo(data,e->bytes,sample.local,e->server,e->token);
    uint16_t sum=inet_chksum(data,20);
    memcpy(data+10,&sum,2);
    sum=inet_chksum(data+20,e->bytes-20);
    memcpy(data+22,&sum,2);
    err_t err=ip4_output_if(p,netif_ip4_addr(n),LWIP_IP_HDRINCL,0,0,0,n);
    pbuf_free(p);
    return err==ERR_OK ? ESP_OK : ESP_FAIL;
}

static int echo_once(int fd,rb30_echo_t *e)
{
    e->token=esp_random();
    if (!sample_fresh() || esp_netif_tcpip_exec(send_echo,e)!=ESP_OK) return -1;
    uint8_t packet[RB30_ECHO_MAX];
    int64_t end=esp_timer_get_time()+750000;
    while (esp_timer_get_time()<end) {
        int n=recv(fd,packet,sizeof(packet),0);
        if (n<0) {
            if (errno==EAGAIN || errno==EWOULDBLOCK) continue;
            return -1;
        }
        if (rb30_echo_reply(packet,n,e->bytes,sample.local,e->server,e->token) &&
            !inet_chksum(packet+20,e->bytes-20)) return 1;
    }
    return 0;
}

static int mtu_test(void)
{
    rb30_echo_t echo={.server=rb29_endpoint(0)};
    if (!public_server(echo.server)) return -2;
    int fd=open_probe(links[sample.i].netif,SOCK_RAW);
    if (fd<0) return -2;
    struct timeval tv={.tv_usec=150000};
    int result=-2;
    if (!setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv)))
        result=rb30_estimate_mtu(fd,&echo,echo_once);
    close(fd);
    return result;
}

static void load_test(void *arg)
{
    int result=-2,idle=-1,load=-1;
    if (sample_fresh()) {
        if (sample.kind==RB30_MTU) result=mtu_test();
        else if (sample.kind==RB30_PORTAL) result=portal_test();
        else result=speed_test(&idle,&load);
    }
    if (!sample_fresh()) result=-2;
    portENTER_CRITICAL(&stats_lock);
    if (sample.generation==links[sample.i].generation) {
        measurements[sample.i][sample.kind]=result;
        if (sample.kind==RB30_DOWNLOAD) {
            idle_ms[sample.i]=idle;
            load_ms[sample.i]=load;
        }
    }
    portEXIT_CRITICAL(&stats_lock);
    speed_busy=false;
    vTaskDelete(NULL);
}

esp_err_t rb30_wan_test(unsigned slot,unsigned test)
{
    if (slot>1 || test>RB30_PORTAL) return ESP_ERR_INVALID_ARG;
    if (!sample_allowed(slot,test) || atomic_exchange(&speed_busy,true))
        return ESP_ERR_INVALID_STATE;
    sample.i=slot;
    sample.kind=test;
    portENTER_CRITICAL(&stats_lock);
    sample.generation=links[slot].generation;
    sample.local=links[slot].subnet;
    measurements[slot][test]=-1;
    portEXIT_CRITICAL(&stats_lock);
    if (xTaskCreate(load_test,"rb_load",12288,NULL,2,NULL)!=pdPASS) {
        portENTER_CRITICAL(&stats_lock);
        if (sample.generation==links[slot].generation) measurements[slot][test]=-2;
        portEXIT_CRITICAL(&stats_lock);
        speed_busy=false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t rb29_speed(unsigned slot) { return rb30_wan_test(slot,RB30_DOWNLOAD); }

void rb29_wan_status(cJSON *out, bool service)
{
    uint32_t a=atomic_load(&links[0].subnet),b=atomic_load(&links[1].subnet);
    uint32_t ma=atomic_load(&links[0].mask),mb=atomic_load(&links[1].mask);
    uint32_t lan=htonl(0xffffff00u);
    cJSON_AddBoolToObject(out,"conflict",rb29_overlap(a,ma,b,mb) ||
        rb29_overlap(a,ma,my_ap_ip,lan) || rb29_overlap(b,mb,my_ap_ip,lan));
    cJSON_AddBoolToObject(out,"flap",hold_active);
    cJSON_AddBoolToObject(out,"waiting",waiting);
    cJSON_AddNumberToObject(out,"stableSeconds",main_stable);
    cJSON_AddNumberToObject(out,"failoverMs",failover_ms);
    unsigned slot=router_profile.backup && selected_mode==router_profile.backup;
    cJSON_AddNumberToObject(out,"jitter",jitter[slot]);
    cJSON_AddNumberToObject(out,"baselineMs",idle_ms[slot]);
    cJSON_AddNumberToObject(out,"loadMs",load_ms[slot]);
    if (service) return;
    cJSON *rows=cJSON_AddArrayToObject(out,"links");
    for (unsigned i=0;i<2;i++) {
        int mode=i?router_profile.backup:router_profile.mode;
        if (mode==WAN_NONE) continue;
        cJSON *r=cJSON_CreateObject();
        if (!r || !cJSON_AddItemToArray(rows,r)) { cJSON_Delete(r); break; }
        cJSON_AddStringToObject(r,"mode",wan_name(mode));
        cJSON_AddBoolToObject(r,"cgnat",rb29_cgnat(i?b:a));
        cJSON_AddBoolToObject(r,"ready",!speed_busy && sample_allowed(i,RB30_DOWNLOAD));
        cJSON_AddBoolToObject(r,"mtuReady",!speed_busy && sample_allowed(i,RB30_MTU));
        cJSON_AddNumberToObject(r,"warning",warnings[i]);
        cJSON_AddNumberToObject(r,"kbps",measurements[i][RB30_DOWNLOAD]);
        cJSON_AddNumberToObject(r,"upload",measurements[i][RB30_UPLOAD]);
        cJSON_AddNumberToObject(r,"mtu",measurements[i][RB30_MTU]);
        if (mode==WAN_WIFI) {
            cJSON_AddBoolToObject(r,"portalReady",!speed_busy && sample_allowed(i,RB30_PORTAL));
            cJSON_AddNumberToObject(r,"portal",measurements[i][RB30_PORTAL]);
        }
        cJSON_AddNumberToObject(r,"idle",idle_ms[i]);
        cJSON_AddNumberToObject(r,"load",load_ms[i]);
        cJSON_AddNumberToObject(r,"jitter",jitter[i]);
    }
}

static bool inspect(link_t *l)
{
    esp_netif_ip_info_t info={0};
    bool up=l->netif && esp_netif_is_netif_up(l->netif) &&
        esp_netif_get_ip_info(l->netif,&info)==ESP_OK && info.ip.addr;
    uint32_t old_dns=l->dns;
    l->dns=0;
    if (up) {
        esp_netif_dns_info_t dns={0};
        if (esp_netif_get_dns_info(l->netif,ESP_NETIF_DNS_MAIN,&dns)==ESP_OK &&
            dns.ip.type==ESP_IPADDR_TYPE_V4) l->dns=dns.ip.u_addr.ip4.addr;
        if (ap_dns && *ap_dns) l->dns=inet_addr(ap_dns);
        if (!l->dns || l->dns==my_ap_ip) l->dns=inet_addr("1.1.1.1");
    }
    bool changed=l->up!=up || l->info.ip.addr!=info.ip.addr || l->info.netmask.addr!=info.netmask.addr ||
        l->info.gw.addr!=info.gw.addr || l->dns!=old_dns;
    if (changed) {
        l->probes=(health_t){0};
        quality_reconnect(&l->history);
        int slot=(int)(l-links);
        if (!slot) stability=(stable_link_t){0};
        warnings[slot]=0;
        portENTER_CRITICAL(&stats_lock);
        ++l->generation;
        atomic_store(&l->subnet,info.ip.addr);
        atomic_store(&l->mask,info.netmask.addr);
        for (int test=0;test<=RB30_PORTAL;test++) measurements[slot][test]=0;
        portEXIT_CRITICAL(&stats_lock);
        idle_ms[slot]=load_ms[slot]=-1;
        latency_history[slot].n=0;
        jitter[slot]=-1;
        l->dns_ok=l->internet=-1;
        atomic_store(&l->gateway_ok,-1);
    }
    l->up=up;
    l->info=info;
    return changed && up;
}

static void diagnose(probe_job_t *job)
{
    if (!job->netif) return;
    job->dns_ok=dns_check(job);
    if (job->active && job->dns_ok==0) {
        probe_job_t test=*job;
        for (unsigned i=0;i<3;i++) {
            test.dns=rb28_dns_candidate(job->dns,i);
            if (!test.dns) break;
            if (test.dns!=job->dns && dns_check(&test)==1) {
                job->tested_dns=test.dns;
                break;
            }
        }
    }
    job->internet=internet_check(job,rb29_endpoint(0));
    if (job->internet==0) job->internet=internet_check(job,rb29_endpoint(1));
}

static bool accept_probes(int selected,unsigned epoch,int64_t now)
{
    static int64_t warn_after[2];
    bool verified=false;
    for (int i=0;i<2;i++) {
        link_t *l=&links[i];
        const probe_job_t *job=&jobs[i];
        if (!job->netif || l->generation!=job->generation) continue;
        bool active=i==selected && job->active && job->route_epoch==epoch && l->netif==ethNetif;
        bool fallback=active && job->dns_ok>=0 && rb28_rules_dns(l->dns,job->tested_dns);
        l->dns_ok=fallback ? 1 : job->dns_ok;
        l->internet=job->internet;
        if (l->internet>=0) record_probe(&l->probes,l->internet==1);
        quality_probe(&l->history,l->internet,l->dns_ok,job->latency);
        bool ok=l->internet==1 && l->dns_ok==1;
        if (!i && job->route_epoch==epoch) stable_sample(&stability,now,ok);
        if (active) {
            verified=ok;
            route_result(&proof,epoch,l->generation,now,ok);
        }
        int alert=quality_warning(&l->history);
        if (alert && !warnings[i] && now>=warn_after[i]) {
            warn_after[i]=now+300000000;
            rb_notice(i ? "Резервный WAN · ухудшение связи" : "Основной WAN · ухудшение связи");
        }
        warnings[i]=alert;
        if (job->internet==1) {
            rb29_observe(&latency_history[i],job->latency);
            jitter[i]=rb29_jitter(&latency_history[i]);
        }
    }
    return verified;
}

static int link_state(const link_t *l)
{
    if (!l || !l->up) return RB_LINK_DOWN;
    if (l->internet==0) return RB_INTERNET_DOWN;
    if (l->dns_ok==0) return RB_DNS_DOWN;
    return l->internet>0 && l->dns_ok>0 ? RB_OK : RB_UNKNOWN;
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

static void publish_status(int index, unsigned epoch, const link_quality_t quality[2], bool tick)
{
    link_t *l=index>=0 ? &links[index] : NULL;
    uint64_t rx=get_sta_bytes_received(),tx=get_sta_bytes_sent();
    wan_mode_t mode=atomic_load(&selected_mode);
    uint32_t resolver=l ? rb28_dns_effective(l->dns) : 0;
    portENTER_CRITICAL(&stats_lock);
    snapshot.mode=mode;
    snapshot.epoch=epoch;
    snapshot.lease=l ? l->generation : 0;
    snapshot.proof=proof;
    memcpy(snapshot.quality,quality,sizeof(snapshot.quality));
    for (int i=0;i<2;i++)
        if (links[i].up && links[i].ping_generation==links[i].generation)
            snapshot.quality[i].packet_loss=packet_loss(&links[i].pings);
    snapshot.ip=l?l->info.ip.addr:0;
    snapshot.gateway=l?l->info.gw.addr:0;
    snapshot.dns=resolver;
    snapshot.gateway_ok=l && l->ping_generation==l->generation ? atomic_load(&l->gateway_ok) : -1;
    snapshot.dns_ok=l?l->dns_ok:-1;
    snapshot.internet=l?l->internet:-1;
    int rssi=snapshot.rssi;
    snapshot.rx=rx;
    snapshot.tx=tx;
    portEXIT_CRITICAL(&stats_lock);
    if (tick) { rb27_tick(rssi); rb_monitor_tick(mode,link_state(l),rx,tx); }
}

static atomic_bool modem_link_up;

static void modem_read(void)
{
    char op[48]={0},network[32]={0};
    int rssi=-999;
    usb_modem_info(op,sizeof(op),&rssi,network,sizeof(network));
    rb32_usb_check(modem_link_up);
    portENTER_CRITICAL(&stats_lock);
    memcpy(snapshot.operator_name,op,sizeof(op));
    memcpy(snapshot.network,network,sizeof(network));
    snapshot.rssi=rssi;
    portEXIT_CRITICAL(&stats_lock);
}

static esp_err_t read_scan(scan_t *scan)
{
    uint16_t count=0;
    channel_load_t load={0};
    uint8_t current=0;
    wifi_second_chan_t secondary;
    esp_wifi_get_channel(&current,&secondary);
    uint32_t cost=0;
    esp_err_t err=esp_wifi_scan_get_ap_num(&count);
    if (err!=ESP_OK) return err;
    /* Score every result but keep only the strongest few for the dashboard.
     * The driver releases one record at a time, avoiding a second large list. */
    for (uint16_t i=0;i<count;i++) {
        wifi_ap_record_t ap;
        err=esp_wifi_scan_get_ap_record(&ap);
        if (err!=ESP_OK) return err;
        channel_observe(&load,ap.primary,ap.rssi);
        cost+=rb28_overlap(current,ap.primary,ap.rssi);
        if (ap.second==WIFI_SECOND_CHAN_ABOVE || ap.second==WIFI_SECOND_CHAN_BELOW) {
            int adjacent=ap.primary+(ap.second==WIFI_SECOND_CHAN_ABOVE ? 4 : -4);
            channel_observe(&load,adjacent,ap.rssi);
            cost+=rb28_overlap(current,adjacent,ap.rssi);
        }
        unsigned pos=0;
        while (pos<scan->count && scan->networks[pos].rssi>=ap.rssi) ++pos;
        if (pos==SCAN_NETWORKS) continue;
        if (scan->count<SCAN_NETWORKS) ++scan->count;
        for (unsigned j=scan->count-1;j>pos;--j) scan->networks[j]=scan->networks[j-1];
        network_t *n=&scan->networks[pos];
        n->channel=ap.primary;
        n->rssi=ap.rssi;
        scan_ssid(n->ssid,ap.ssid);
    }
    wifi_country_t country;
    err=esp_wifi_get_country(&country);
    if (err!=ESP_OK) return err;
    rb31_scan(load.cost);
    scan->channel=best_channel(&load,country.schan,country.nchan,current);
    scan->crowded=scan->channel && rb28_crowded(cost,load.cost[(scan->channel-1)/5]);
    return ESP_OK;
}

static void scan_channels(void)
{
    scan_t scan={0};
    wifi_mode_t mode;
    esp_err_t err=esp_wifi_get_mode(&mode);
    /* The driver needs a STA interface to scan. Leave the AP running and
     * never change station configuration or disconnect a Wi-Fi uplink. */
    bool temporary=err==ESP_OK && mode==WIFI_MODE_AP;
    if (temporary) err=esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err==ESP_OK) {
        wifi_scan_config_t config={
            .show_hidden=true,.scan_type=WIFI_SCAN_TYPE_PASSIVE,
            .scan_time.passive=115,.home_chan_dwell_time=60
        };
        err=esp_wifi_scan_start(&config,true);
        if (err==ESP_OK) {
            err=read_scan(&scan);
            if (err!=ESP_OK) esp_wifi_clear_ap_list();
        } else if (err==ESP_ERR_WIFI_TIMEOUT) {
            esp_wifi_scan_stop();
            esp_wifi_clear_ap_list();
        }
        if (temporary && esp_wifi_set_mode(WIFI_MODE_AP)!=ESP_OK) err=ESP_FAIL;
    }
    rb28_rules_channel(err==ESP_OK && scan.crowded ? scan.channel : 0);
    if (err!=ESP_OK) {
        ESP_LOGW(TAG,"Channel scan failed: %s",esp_err_to_name(err));
        scan=(scan_t){.error=true};
    }
    portENTER_CRITICAL(&stats_lock);
    snapshot.scan=scan;
    portEXIT_CRITICAL(&stats_lock);
}

/* Keep blocking DNS, TCP, radio and modem operations off the one-second
 * monitor loop so even two unreachable uplinks cannot stall failover. */
static void background_task(void *arg)
{
    for (;;) {
        uint32_t commands=0;
        if (rb31_heartbeat(RB31_IO)) {
            // Socket probes are single-use. Ask the owner for fresh jobs.
            xTaskNotify(monitor,DIAGNOSE,eSetBits);
            rb31_recovered(RB31_IO);
        }
        xTaskNotifyWait(0,UINT32_MAX,&commands,pdMS_TO_TICKS(10000));
        if (commands&SCAN_WIFI) scan_channels();
        if (commands&DIAGNOSE) {
            for (unsigned i=0;i<2;i++) {
                if (usb_ready && i==usb_slot && rb30_mobile_link_blocked()) jobs[i].netif=NULL;
                else diagnose(&jobs[i]);
            }
            xTaskNotify(monitor,PROBES_DONE,eSetBits);
        }
        if ((commands&RESTART_MODEM) && !rb_trial_pending() && !rb30_mobile_link_blocked()) {
            esp_err_t err=usb_modem_restart(!(commands&USB_ONLY));
            ESP_LOGI(TAG,"USB re-enumeration: %s",esp_err_to_name(err));
        } else if (commands&READ_MODEM) modem_read();
    }
}

static void monitor_task(void *arg)
{
    int active=-1;
    uint32_t commands=0, previous_ip=0, previous_dns=0;
    int64_t probe_at=0,chart_at=0,modem_at=0,reconnect_at=0;
    int64_t last_tick=-1,switched_at=0;
    unsigned route_epoch=0;
    failover_t failover={0};
    bool backup=router_profile.backup!=WAN_NONE;
    bool probing=false;
    for (;;) {
        int64_t now=esp_timer_get_time(), sec=now/1000000;
        if (rb31_heartbeat(RB31_WAN)) {
            probe_at=chart_at=modem_at=reconnect_at=0;
            rb31_recovered(RB31_WAN);
        }
        bool tick=sec!=last_tick;
        last_tick=sec;
        uint32_t work=commands&SCAN_WIFI;
        if (now>=chart_at) {
            client_policy_tick();
            sample_chart(now);
            chart_at=now+5000000;
        }
        if (station && sec>=reconnect_at) {
            portENTER_CRITICAL(&stats_lock);
            bool scanning=snapshot.scan.busy;
            portEXIT_CRITICAL(&stats_lock);
            if (!scanning) {
                wifi_ap_record_t connected;
                rb27_routes_reconnect(&connected);
                reconnect_at=sec+10;
            }
        }
        for (int i=0;i<2;i++)
            if (inspect(&links[i])) probe_at=0;
        bool verified=false;
        if (commands&PROBES_DONE) {
            verified=accept_probes(active,route_epoch,now);
            probing=false;
        }
        link_quality_t quality[2];
        for (int i=0;i<2;i++) {
            link_t *link=&links[i];
            if (tick) {
                int state=link_state(link);
                quality_observe(&link->history,state==RB_UNKNOWN ? -1 : state==RB_OK);
            }
            quality[i]=quality_read(&link->history,link->up);
        }
        int old_active=active;
        bool smart=rb_smart_enabled();
        int preference=rb27_preference();
        if (backup) {
            bool failed=!links[0].up || links[0].internet==0 || (smart && links[0].dns_ok==0);
            failover_observe(&failover,now,active,failed,verified,preference==1);
            failover_ms=failover.ms;
        }
        int next=backup && smart ? smart_link(active,quality,sec-switched_at) :
            preferred_link(active,links[0].up,links[1].up,links[0].probes,links[1].probes);
        // While the clock is pending, allow the same restricted bootstrap
        // path for USB probes, recovery and SNTP. Clients stay blocked.
        health_t a=smart?quality[0].service:links[0].probes;
        health_t b=smart?quality[1].service:links[1].probes;
        bool limited=rb30_mobile_link_blocked();
        next=select_route(next,preference,backup,router_profile.mode<WAN_PPP,
            links[0].up && a.failures<3,links[1].up && b.failures<3,
            limited);
        bool forced=limited || preference==0 || !links[1].up || b.failures>=3 ||
                    backup_service_failed(quality);
        bool defer=wait_for_main(&stability,now,rb30_failback_minutes(),active,next,forced);
        if (defer) next=active;
        waiting=defer;
        main_stable=stable_seconds(&stability,now);
        // Hold only discretionary changes. A failed link, a mobile cutoff
        // or a manual selection always takes precedence over hysteresis.
        if (active>=0 && next>=0 && active!=next) {
            int current=active?router_profile.backup:router_profile.mode;
            bool healthy=links[active].up && link_state(&links[active])==RB_OK &&
                         (current<WAN_PPP || !rb30_mobile_link_blocked());
            if (rb29_hold(&guard,sec,true,healthy,preference>=0)) next=active;
        }
        hold_active=sec<guard.until;
        link_t *l=next>=0?&links[next]:NULL;
        uint32_t ip=l?l->info.ip.addr:0, dns=l?l->dns:0;
        if (next!=active || previous_ip!=ip || previous_dns!=dns) {
            int mode=next<0?WAN_NONE:next?router_profile.backup:router_profile.mode;
            atomic_store(&selected_mode,mode);
            router_link_change(l?l->netif:NULL,ip,dns);
            // Retry after a transient default-route failure, even on an
            // unchanged DHCP lease.
            if (!ap_connect) atomic_store(&selected_mode,WAN_NONE);
            if (next!=active) switched_at=sec;
            active=ap_connect ? next : -1;
            if (old_active!=active) {
                ++route_epoch;
                probe_at=0;
                if (active==1) stability=(stable_link_t){0};
            }
            previous_ip=ap_connect ? ip : 0;
            previous_dns=dns;
        }
        publish_status(active,route_epoch,quality,tick || active!=old_active);
        if (!probing && ((commands&DIAGNOSE) || sec>=probe_at)) {
            for (int i=0;i<2;i++) {
                link_t *link=&links[i];
                jobs[i]=(probe_job_t){.netif=link->up?link->netif:NULL,
                    .dns=link->dns,.generation=link->generation,.active=i==active,.route_epoch=route_epoch};
                if (usb_ready && i==usb_slot && rb30_mobile_link_blocked()) jobs[i].netif=NULL;
                if (jobs[i].netif) ping_gateway(link);
            }
            probing=true;
            work|=DIAGNOSE;
            probe_at=sec+(backup || router_profile.watchdog || rb27_industrial() ? 15 : 60);
        }
        if (usb_ready) {
            link_t *modem=&links[usb_slot];
            modem_link_up=modem->up;
            rb27_modem_link(modem->up,modem->internet,modem->dns_ok);
            // An opted-in PPP guard owns automatic supply switching even
            // during detach. Keep manual restarts and USB-only APN retries.
            bool guarded=rb32_power_enabled() &&
                (router_profile.backup ? router_profile.backup : router_profile.mode)==WAN_PPP;
            if (rb27_modem_restart_due(sec,modem->up && modem->probes.failures<3,
                    (router_profile.watchdog || rb27_industrial()) && !guarded,
                    commands&RESTART_MODEM)) {
                work|=RESTART_MODEM;
                if (guarded && !(commands&RESTART_MODEM)) work|=USB_ONLY;
                modem_at=sec+20;
            } else if (sec>=modem_at || rb27_modem_poll_due(sec) || (commands&DIAGNOSE)) {
                work|=READ_MODEM;
                modem_at=sec+60;
            }
        }
        if (work) xTaskNotify(worker,work,eSetBits);
        commands=0;
        int64_t remaining=(sec+1)*1000000-esp_timer_get_time();
        TickType_t delay=remaining>0 ? pdMS_TO_TICKS(remaining/1000)+1 : 0;
        xTaskNotifyWait(0,UINT32_MAX,&commands,delay);
    }
}

static esp_err_t guard_ppp_output(void *ctx)
{
    return rb28_guard_ppp(esp_netif_get_netif_impl(ctx));
}

void router_start(esp_netif_t *primary)
{
    links[0].netif=station ? station : primary;
    usb_slot=router_profile.backup?1:0;
    wan_mode_t mode=usb_slot ? router_profile.backup : router_profile.mode;
    if (!rb27_safe_mode() && mode>=WAN_PPP) {
        usb_modem_configure(wan_name(mode),router_profile.apn);
        esp_netif_t *usb=NULL;
        esp_err_t err=usb_modem_uplink_init(&usb);
        if (err==ESP_OK) err=usb_modem_uplink_start();
        if (err==ESP_OK) {
            usb=usb_modem_uplink_netif();
            if (mode==WAN_PPP) err=esp_netif_tcpip_exec(guard_ppp_output,usb);
        }
        if (err==ESP_OK) {
            links[usb_slot].netif=usb;
            usb_ready=usb!=NULL;
        } else ESP_LOGE(TAG,"USB modem unavailable: %s",esp_err_to_name(err));
    }
    snapshot.free=heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (xTaskCreate(background_task,"wan_io",8192,NULL,3,&worker)!=pdPASS ||
        xTaskCreate(monitor_task,"wan",8192,NULL,4,&monitor)!=pdPASS) {
        if (worker) vTaskDelete(worker);
        router_services_ok=false;
        ESP_LOGE(TAG,"Failed to start WAN manager");
    }
}

esp_err_t router_request(bool restart)
{
    if (!monitor || (restart && (!usb_ready || rb_trial_pending() || rb27_mobile_blocked() || rb27_modem_busy() || rb27_safe_mode()))) return ESP_ERR_INVALID_STATE;
    return xTaskNotify(monitor,restart?RESTART_MODEM:DIAGNOSE,eSetBits)==pdPASS ? ESP_OK : ESP_FAIL;
}

esp_err_t rb_scan_request(void)
{
    if (!monitor || (!station && ap_disabled)) return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&stats_lock);
    bool busy=snapshot.scan.busy;
    if (!busy) snapshot.scan=(scan_t){.busy=true};
    portEXIT_CRITICAL(&stats_lock);
    if (busy) return ESP_ERR_INVALID_STATE;
    if (xTaskNotify(monitor,SCAN_WIFI,eSetBits)==pdPASS) return ESP_OK;
    portENTER_CRITICAL(&stats_lock);
    snapshot.scan=(scan_t){.error=true};
    portEXIT_CRITICAL(&stats_lock);
    return ESP_FAIL;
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

static void metric(cJSON *row, const char *key, int value)
{
    if (value<0) cJSON_AddNullToObject(row,key);
    else cJSON_AddNumberToObject(row,key,value);
}

static void quality_status(cJSON *root, const link_quality_t quality[2])
{
    cJSON *items=cJSON_AddArrayToObject(root,"quality");
    if (!items) return;
    for (int i=0;i<2;i++) {
        wan_mode_t mode=i ? router_profile.backup : router_profile.mode;
        if (mode==WAN_NONE) continue;
        cJSON *row=cJSON_CreateObject();
        if (!row) break;
        cJSON_AddItemToArray(items,row);
        cJSON_AddStringToObject(row,"mode",wan_name(mode));
        metric(row,"latency",quality[i].latency);
        metric(row,"loss",quality[i].packet_loss);
        metric(row,"failedChecks",quality[i].loss);
        metric(row,"stability",quality[i].stability);
        cJSON_AddNumberToObject(row,"samples",quality[i].samples);
        cJSON_AddBoolToObject(row,"up",quality[i].up);
    }
}

static void scan_status(cJSON *root, const scan_t *scan)
{
    cJSON *item=cJSON_AddObjectToObject(root,"wifiScan");
    if (!item) return;
    cJSON_AddBoolToObject(item,"busy",scan->busy);
    cJSON_AddBoolToObject(item,"error",scan->error);
    cJSON_AddNumberToObject(item,"channel",scan->channel);
    cJSON *items=cJSON_AddArrayToObject(item,"networks");
    if (!items) return;
    for (unsigned i=0;i<scan->count;i++) {
        const network_t *n=&scan->networks[i];
        cJSON *row=cJSON_CreateObject();
        if (!row) break;
        cJSON_AddItemToArray(items,row);
        cJSON_AddStringToObject(row,"ssid",n->ssid);
        cJSON_AddNumberToObject(row,"channel",n->channel);
        cJSON_AddNumberToObject(row,"rssi",n->rssi);
    }
}

void router_wan_public(cJSON *root, bool observer)
{
    portENTER_CRITICAL(&stats_lock);
    int mode=snapshot.mode, gw=snapshot.gateway_ok, dns=snapshot.dns_ok;
    int net=snapshot.internet, rssi=snapshot.rssi;
    uint64_t rx=snapshot.rx, tx=snapshot.tx;
    portEXIT_CRITICAL(&stats_lock);
    cJSON_AddStringToObject(root,"mode",wan_name(mode));
    result(root,"gatewayOk",gw);
    result(root,"dnsOk",dns);
    result(root,"internet",net);
    if (observer) {
        if (rssi==-999) cJSON_AddNullToObject(root,"rssi");
        else cJSON_AddNumberToObject(root,"rssi",rssi);
        cJSON_AddNumberToObject(root,"rx",rx);
        cJSON_AddNumberToObject(root,"tx",tx);
    }
}

void router_wan_status(cJSON *root, bool service)
{
    snapshot_t s;
    portENTER_CRITICAL(&stats_lock);
    s=snapshot;
    portEXIT_CRITICAL(&stats_lock);
    cJSON_AddStringToObject(root,"mode",wan_name(s.mode));
    result(root,"internet",s.internet);
    cJSON_AddBoolToObject(root,"wanVerified",s.ip && s.internet==1 && s.dns_ok==1 &&
        route_fresh(&s.proof,s.epoch,s.lease,esp_timer_get_time()));
    quality_status(root,s.quality);
    if (s.rssi==-999) cJSON_AddNullToObject(root,"rssi");
    else cJSON_AddNumberToObject(root,"rssi",s.rssi);
    if (service) return;
    address(root,"ip",s.ip);
    address(root,"gateway",s.gateway);
    address(root,"dns",s.dns);
    cJSON_AddBoolToObject(root,"connected",s.ip!=0);
    result(root,"gatewayOk",s.gateway_ok);
    result(root,"dnsOk",s.dns_ok);
    scan_status(root,&s.scan);
    cJSON_AddStringToObject(root,"operator",s.operator_name);
    cJSON_AddStringToObject(root,"network",s.network);
    cJSON_AddNumberToObject(root,"rx",s.rx);
    cJSON_AddNumberToObject(root,"tx",s.tx);
    cJSON_AddNumberToObject(root,"free",s.free);
    point_t latest=s.history[(s.pos+POINTS-1)%POINTS];
    cJSON_AddNumberToObject(root,"cpu",latest.cpu);
    cJSON_AddNumberToObject(root,"ram",latest.ram);
    cJSON *points=cJSON_AddArrayToObject(root,"history");
    if (!points) return;
    if (rb30_light() && s.count>3) s.count=3;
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
