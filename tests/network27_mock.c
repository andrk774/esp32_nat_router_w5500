// Host-only integration checks for the HTTP, DNS relay and AP socket boundaries.
#include <assert.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "esp_err.h"
#include "rb27_network.h"

#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NO_MEM 5
#define ESP_LOGE(tag, ...) ((void)(tag))
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
#define pdMS_TO_TICKS(x) (x)
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
typedef uint32_t TickType_t;
typedef void **QueueHandle_t;
static TickType_t ticks;
static bool mini, safe;
static unsigned ddns_workers;
static TickType_t xTaskGetTickCount(void) { return ticks; }
static int64_t esp_timer_get_time(void) { return (int64_t)ticks*1000; }
static void vTaskDelay(unsigned n) { assert(false); }
static int xTaskCreate(void (*fn)(void *), const char *name, int size, void *arg, int p, void *out)
{ if (!strcmp(name,"duckdns")) ++ddns_workers; return pdPASS; }
static QueueHandle_t xQueueCreate(int n, int size) { return NULL; }
static void vQueueDelete(QueueHandle_t q) {}
static int xQueueSend(QueueHandle_t q, void *job, unsigned t)
{ assert(q && !*q); memcpy(q,job,sizeof(void *)); return pdTRUE; }
static int xQueueReceive(QueueHandle_t q, void *job, unsigned t)
{ if (!*q) return 0; memcpy(job,q,sizeof(void *)); *q=NULL; return pdTRUE; }
static uint32_t esp_random(void) { return 7; }
static void mbedtls_platform_zeroize(void *ptr, size_t n) { memset(ptr,0,n); }
static void (*sync_clock)(struct timeval *);
static void esp_sntp_set_time_sync_notification_cb(void (*cb)(struct timeval *)) { sync_clock=cb; }

typedef struct { struct { uint32_t addr; } ip, netmask; } esp_netif_ip_info_t;
typedef int esp_netif_t;
static int ap, bound, broadcast, sent;
static esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key)
{ assert(!strcmp(key,"WIFI_AP_DEF")); return &ap; }
static bool esp_netif_is_netif_up(esp_netif_t *net) { return net==&ap; }
static int esp_netif_get_netif_impl_name(esp_netif_t *net, char *name)
{ strcpy(name,"ap"); return ESP_OK; }
static int esp_netif_get_ip_info(esp_netif_t *net, esp_netif_ip_info_t *data)
{ data->ip.addr=inet_addr("192.168.9.1"); data->netmask.addr=htonl(0xffffff00); return ESP_OK; }
static int mock_socket(int family, int type, int proto)
{ assert(type==SOCK_DGRAM); return 42; }
static int mock_option(int fd, int level, int opt, const void *ptr, size_t n)
{
    if(opt==SO_BINDTODEVICE) bound=!strcmp(((struct ifreq *)ptr)->ifr_name,"ap");
    if(opt==SO_BROADCAST) broadcast=*(const int *)ptr;
    return 0;
}
static uint8_t incoming[128];
static size_t incoming_len;
static int client_rcode;
static bool local_answer;
static ssize_t mock_recv(int fd, void *data, size_t n, int flags,
                         struct sockaddr *src, socklen_t *len)
{
    struct sockaddr_in *a=(struct sockaddr_in *)src;
    assert(fd==30 && *len==sizeof(*a) && incoming_len<=n);
    a->sin_addr.s_addr=inet_addr("192.168.9.2");
    a->sin_port=htons(5000);
    memcpy(data,incoming,incoming_len);
    return incoming_len;
}
static ssize_t mock_send(int fd, const void *data, size_t n, int flags,
                         const struct sockaddr *dest, socklen_t len)
{
    const struct sockaddr_in *a=(const struct sockaddr_in *)dest;
    if(fd==30) {
        assert(a->sin_addr.s_addr==inet_addr("192.168.9.2") && a->sin_port==htons(5000));
        if (local_answer) {
            const uint8_t *answer=data;
            assert(n==incoming_len+16 && answer[7]==1);
            assert(!memcmp(answer+n-4,(uint8_t[]){192,168,9,42},4));
        } else assert(n==incoming_len);
        assert(!memcmp(data,incoming,2));
        client_rcode=((const uint8_t *)data)[3]&15;
        return n;
    }
    assert(bound && broadcast && n==102 && a->sin_port==htons(9));
    assert(a->sin_addr.s_addr==inet_addr("192.168.9.255"));
    ++sent;
    return n;
}
#define socket mock_socket
#define setsockopt mock_option
#define sendto mock_send
#define close(fd) ((void)(fd))
#define recvfrom mock_recv
#define bind(fd,a,n) ((void)(a),-1)
#define lwip_select(n,a,b,c,t) ((void)(n),(void)(t),-1)

enum { HTTP_TRANSPORT_OVER_SSL=1, HTTP_EVENT_ON_HEADER, HTTP_METHOD_GET, HTTP_METHOD_POST,
       HTTP_ADDR_TYPE_INET };
typedef struct { int event_id; const char *header_key, *header_value; } esp_http_client_event_t;
typedef struct {
    const char *host, *path, *query, *common_name, *user_agent;
    int method, timeout_ms, transport_type, addr_type;
    bool disable_auto_redirect;
    int (*event_handler)(esp_http_client_event_t *);
    int (*crt_bundle_attach)(void *);
} esp_http_client_config_t;
typedef esp_http_client_config_t *esp_http_client_handle_t;
static esp_http_client_config_t client;
static int requests, status=200, reply_len;
static bool complete=true;
static const char *media="application/dns-message";
static uint8_t reply[1300];
static int esp_crt_bundle_attach(void *cfg) { return ESP_OK; }
static esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c)
{
    assert(c->disable_auto_redirect && c->transport_type==HTTP_TRANSPORT_OVER_SSL);
    assert(c->crt_bundle_attach==esp_crt_bundle_attach && c->timeout_ms>0);
    if (c->method==HTTP_METHOD_POST) {
        assert(!strcmp(c->common_name,"cloudflare-dns.com"));
        assert(!strcmp(c->host,"1.1.1.1") && !strcmp(c->path,"/dns-query"));
    } else {
        assert(!strcmp(c->host,"www.duckdns.org") && !strcmp(c->path,"/update"));
        assert(!strcmp(c->query,"domains=home&token=01234567-89ab-cdef-0123-456789abcdef&ip="));
    }
    client=*c;
    return &client;
}
static int esp_http_client_open(esp_http_client_handle_t c,int n) { ++requests; return ESP_OK; }
static int esp_http_client_set_header(esp_http_client_handle_t c,const char *name,const char *value)
{
    assert(!strcmp(value,!strcmp(name,"Host") ? "cloudflare-dns.com" : "application/dns-message"));
    return ESP_OK;
}
static int esp_http_client_write(esp_http_client_handle_t c,const char *data,int n)
{ assert(n>=12 && !data[0] && !data[1]); return n; }
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c)
{
    esp_http_client_event_t e={HTTP_EVENT_ON_HEADER,"Content-Type",media};
    if(c->event_handler) c->event_handler(&e);
    return reply_len;
}
static int esp_http_client_get_status_code(esp_http_client_handle_t c) { return status; }
static int esp_http_client_read_response(esp_http_client_handle_t c, char *data, int capacity)
{ assert(reply_len<capacity); memcpy(data,reply,reply_len); return reply_len; }
static bool esp_http_client_is_complete_data_received(esp_http_client_handle_t c) { return complete; }
static void esp_http_client_cleanup(esp_http_client_handle_t c) {}

#include "rb27_network.c"
bool rb31_heartbeat(unsigned task) {return false;}
void rb31_recovered(unsigned task) {}
#include "dns_filter.c"
int rb29_family_dns(uint32_t peer) { return 0; }

atomic_bool rb28_paused;
int32_t vpn_enabled;
rb28_settings_t rb28_settings;
static network_settings_t stored;
bool rb27_load_record(const char *k,void *p,size_t n)
{ assert(n==sizeof(stored)); memcpy(p,&stored,n); return true; }
int rb27_save_record(const char *k,const void *p,size_t n)
{ assert(n==sizeof(stored)); memcpy(&stored,p,n); return ESP_OK; }
bool rb27_safe_mode(void){return safe;}
bool router_guest_active(void){return false;}
bool rb27_mini(void){return mini;}
bool rb_trial_pending(void){return false;}
static bool restricted;
bool rb27_dns_allowed(void) {return !restricted;}
bool rb27_outbound_allowed(void) {return !restricted;}
bool rb_internet_ready(void){return true;}
bool is_web_password_set(void){return true;}
static int action(const char *op, const char *body)
{
    cJSON *input=cJSON_Parse(body);
    assert(input);
    int code=rb27_network_action(op,input,NULL);
    cJSON_Delete(input);
    return code;
}

static void check_queue(void)
{
    // Simulate an AP query and hand the result back through the real queue logic.
    void *pending=NULL, *done=NULL;
    doh_pool_t pool={.requests=&pending,.results=&done};
    dns_relay_t relay={.listener=30,.resolver=-1,.doh=&pool,.ap_ip=inet_addr("192.168.9.1")};
    uint8_t request[]={0x12,0x34,1,0,0,1,0,0,0,0,0,0,6,'b','e','t','3','6','5',3,'c','o','m',0,0,1,0,1};
    incoming_len=sizeof(request);
    memcpy(incoming,request,incoming_len);
    int before=requests;
    handle_query(&relay);
    assert(client_rcode==DNS_NXDOMAIN && !pending && requests==before);
    assert(dns_network_stats().parental==1);
    incoming[13]='g';
    memcpy(reply,incoming,incoming_len);
    reply[0]=reply[1]=0;
    reply[2]|=0x80;
    reply_len=incoming_len;
    for (int stale=0; stale<2; ++stale) {
        handle_query(&relay);
        assert(pool.used==1 && pending);
        doh_job_t *job=NULL;
        uint8_t bytes[DNS_UDP_MAX+1];
        assert(xQueueReceive(pool.requests,&job,0));
        doh_process(job,bytes);
        assert(job->len>0 && xQueueSend(pool.results,&job,0));
        if(stale) ticks+=DOH_TIMEOUT_MS;
        doh_results(&relay);
        assert(client_rcode==(stale?DNS_SERVFAIL:0));
        assert(!pool.used && !pending && !done);
    }
    relay.doh=NULL;
    handle_query(&relay);
    assert(client_rcode==DNS_SERVFAIL && requests==before+2);
    assert(dns_network_stats().answered==1 && dns_network_stats().errors==2);
    restricted=true;
    handle_query(&relay);
    assert(client_rcode==DNS_SERVFAIL && !pending && requests==before+2);
    assert(!current_job(&(doh_job_t){.upstream=atomic_load(&upstream_ip), .started=ticks}));
    restricted=false;
    rb27_doh_close();
}

static void check_doh(void)
{
    dns_filter_upstream(1234);
    uint8_t question[]={0xab,0xcd,1,0,0,1,0,0,0,0,0,0,1,'x',0,0,1,0,1};
    doh_job_t job={.upstream=1234,.end=sizeof(question)}, copy;
    uint8_t buffer[DNS_UDP_MAX+1];
    job.len=sizeof(question);
    memcpy(job.packet,question,sizeof(question));
    memcpy(reply,question,sizeof(question));
    reply[0]=reply[1]=0;
    reply[2]|=0x80;
    reply_len=sizeof(question);
    copy=job; doh_process(&copy,buffer);
    assert(!copy.len && !requests);
    assert(!rb29_time_synced());
    sync_clock(NULL);
    assert(rb29_time_synced());
    copy=job; doh_process(&copy,buffer);
    assert(copy.len==sizeof(question) && dns_read16(copy.packet)==0xabcd && copy.packet[2]==0x81);
    status=302; copy=job; doh_process(&copy,buffer); assert(!copy.len);
    status=200; media="text/html"; copy=job; doh_process(&copy,buffer); assert(!copy.len);
    media=MIME_DNS; complete=false; copy=job; doh_process(&copy,buffer); assert(!copy.len);
    complete=true; reply[13]='z'; copy=job; doh_process(&copy,buffer); assert(!copy.len);
    reply_len=DNS_UDP_MAX+1; copy=job; doh_process(&copy,buffer); assert(!copy.len);
    int count=requests;
    ticks=DOH_TIMEOUT_MS;
    copy=job; doh_process(&copy,buffer); assert(!copy.len && requests==count);
    ticks=0; dns_filter_upstream(5678);
    copy=job; doh_process(&copy,buffer); assert(!copy.len && requests==count);
    rb27_doh_close();
}

int main(void)
{
    assert(!rb29_reopen_dns());
    dns_live=true;
    last_pass=ticks;
    assert(rb29_reopen_dns() && atomic_exchange(&reopen,false));
    ticks+=pdMS_TO_TICKS(6000);
    assert(!rb29_reopen_dns());
    ticks=0;
    rb27_network_init();
    assert(sync_clock && !rb29_time_synced()); // with no DNS or DDNS settings
    assert(action("save","{\"provider\":5,\"categories\":1,\"duckdns\":false}"));
    assert(action("save","{\"provider\":1.5,\"categories\":1,\"duckdns\":false}"));
    assert(action("save","{\"provider\":1,\"categories\":32,\"duckdns\":false}"));
    assert(!action("save","{\"provider\":1,\"categories\":3,\"duckdns\":true,\"label\":\"home\","
        "\"token\":\"01234567-89ab-cdef-0123-456789abcdef\"}"));
    safe=true;
    rb27_network_init();
    assert(rb27_doh_enabled() && !rb27_network_https_allowed() && !ddns_workers);
    safe=false;
    mini=true;
    rb27_network_init();
    assert(rb27_doh_enabled() && rb27_network_https_allowed() && !ddns_workers);
    assert(rb27_dns_categories()==3);
    cJSON *out=cJSON_CreateObject();
    rb27_network_status(out);
    char *json=cJSON_PrintUnformatted(out);
    assert(json && !strstr(json,stored.token));
    cJSON_free(json);
    cJSON_Delete(out);
    assert(!action("save","{\"provider\":1,\"categories\":3,\"duckdns\":true,\"label\":\"home\",\"token\":\"\"}"));
    assert(stored.token[0]);
    assert(action("save","{\"provider\":1,\"categories\":3,\"duckdns\":true,\"label\":\"other\",\"token\":\"\"}"));
    rb28_settings.fallback=2;
    dns_filter_upstream(1234);
    assert(!rb28_dns_candidate(1234,0));
    assert(!*rb28_dns_fallback() && relay_upstream()==1234); // DoH remains mandatory
    check_doh();
    check_queue();
    mini=false;
    rb27_network_init();
    assert(ddns_workers==1);
    memcpy(reply,"OK",2); reply_len=2; assert(duckdns_update());
    memcpy(reply,"KO",2); assert(!duckdns_update());
    assert(!action("save","{\"provider\":0,\"categories\":0,\"duckdns\":false}"));
    assert(!stored.token[0] && !stored.label[0]);
    assert(!action("wake","{\"mac\":\"02:11:22:33:44:55\"}"));
    assert(action("wake","{\"mac\":\"02:11:22:33:44:55\"}")==ESP_ERR_INVALID_STATE);
    assert(sent==1);
    rb27_network_init();
    dns_filter_upstream(1234);
    uint32_t candidate=inet_addr("9.9.9.9");
    vpn_enabled=1;
    assert(!rb28_dns_candidate(1234,0));
    vpn_enabled=0;
    assert(rb28_dns_candidate(1234,0)==candidate);
    assert(rb28_dns_candidate(1234,1)==inet_addr("8.8.8.8"));
    assert(rb28_dns_candidate(1234,2)==inet_addr("1.1.1.1"));
    assert(!rb28_dns_candidate(1234,3));
    rb28_rules_dns(1234,inet_addr("192.168.9.9"));
    assert(!*rb28_dns_fallback());
    assert(!rb28_rules_dns(4321,candidate));
    assert(!*rb28_dns_fallback());
    assert(rb28_rules_dns(1234,candidate));
    assert(rb28_dns_effective(1234)==candidate && rb28_dns_effective(4321)==4321);
    assert(!strcmp(rb28_dns_fallback(),"9.9.9.9") && relay_upstream()==candidate);
    vpn_enabled=1;
    assert(!*rb28_dns_fallback() && relay_upstream()==1234);
    vpn_enabled=0;
    rb28_rules_dns(1234,0);
    assert(!*rb28_dns_fallback() && relay_upstream()==1234);
    assert(rb28_rules_dns(1234,candidate));
    assert(rb28_dns_effective(1234)==candidate && rb28_dns_effective(4321)==4321);
    dns_filter_upstream(2345);
    assert(!*rb28_dns_fallback() && relay_upstream()==2345);
    atomic_store(&rb28_paused,true);
    dns_relay_t local={.listener=30,.resolver=-1,.ap_ip=inet_addr("192.168.9.1")};
    handle_query(&local);
    assert(client_rcode==DNS_SERVFAIL);
    const uint8_t question[]={0,1,1,0,0,1,0,0,0,0,0,0,
        3,'n','a','s',4,'h','o','m','e',4,'a','r','p','a',0,0,1,0,1};
    incoming_len=sizeof(question);
    memcpy(incoming,question,incoming_len);
    handle_query(&local);
    assert(client_rcode==DNS_NXDOMAIN);
    rb28_settings.host_count=1;
    rb28_settings.hosts[0]=(rb28_host_t){"nas",42};
    local_answer=true;
    handle_query(&local);
    assert(client_rcode==0); // LAN resolution also works while WAN traffic is paused
    puts("Network 2.7/2.8 mock transport tests passed");
}
