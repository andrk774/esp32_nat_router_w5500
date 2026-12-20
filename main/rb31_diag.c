// Light-weight independent observer. The timer never touches sockets or queues.
// Each service retains exclusive ownership of its descriptors during recovery.
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
#include "esp_attr.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_eth.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_system.h"
#include "lwip/inet.h"
#include "freertos/FreeRTOS.h"
#include "rb27.h"
#include "rb_services.h"
#include "rb31_diag.h"
#include "rb31_watch.h"
#include "rb32_guard.h"

static RTC_NOINIT_ATTR rb31_ring_t recording;
static rb31_ring_t previous;
static atomic_uint beats[RB31_WORKERS],resumed[RB31_WORKERS],missed[RB31_WORKERS];
static atomic_uint now_stalled,recover;
static atomic_uint tx,tx_errors;
static atomic_int ethernet;
static bool watching;
static rb31_peer_t peers[RB31_PEERS];
static rb31_hist_t histogram;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static uint8_t plan;
static atomic_int samples[6];
static atomic_uint checked[6];

static unsigned seconds(void) {return esp_timer_get_time()/1000000;}
static void capture(void *unused)
{
    unsigned time=seconds(),mask=0;
    static const unsigned timeout[RB31_WORKERS]={15,90,10,120};
    for (unsigned i=0;i<RB31_WORKERS;i++)
        if (rb31_stalled(time,atomic_load(&beats[i]),timeout[i])) mask|=1u<<i;
    unsigned first=mask & ~atomic_exchange(&now_stalled,mask);
    if (first) {
        for (unsigned i=0;i<RB31_WORKERS;i++)
            if (first&(1u<<i)) atomic_fetch_add(&missed[i],1);
        atomic_fetch_or(&recover,first);
    }
    unsigned caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    rb31_snap_t s={time,heap_caps_get_free_size(caps),
        heap_caps_get_largest_free_block(caps),mask,atomic_load(&tx_errors)};
    rb31_append(&recording,s);
#if CONFIG_ROUTER_UNIVERSAL
    rb32_capture(s);
#endif
}

void rb31_init(void)
{
    if (esp_reset_reason()!=ESP_RST_POWERON && rb31_valid(&recording)) previous=recording;
    memset(&recording,0,sizeof(recording));
    uint8_t flags;
    if (!rb27_safe_mode() && !rb27_mini() &&
        rb27_load_record("x27_monitor",&flags,1) && flags<32) plan=flags;
    esp_timer_handle_t timer;
    const esp_timer_create_args_t config={.name="rb_observe",.callback=capture,.skip_unhandled_events=true};
    if (esp_timer_create(&config,&timer)==ESP_OK) {
        watching=esp_timer_start_periodic(timer,5000000)==ESP_OK;
        if (!watching) esp_timer_delete(timer);
    }
}

rb31_snap_t rb31_previous(void)
{
    return previous.count ? rb31_recent(&previous,0) : (rb31_snap_t){0};
}

bool rb31_heartbeat(unsigned task)
{
    atomic_store(&beats[task],seconds()+1);
    const unsigned bit=1u<<task;
    return (atomic_load(&recover)&bit) && (atomic_fetch_and(&recover,~bit)&bit);
}
void rb31_recovered(unsigned task) { atomic_fetch_add(&resumed[task],1); }

static esp_err_t (*transmit)(esp_eth_mac_t *,uint8_t *,uint32_t);
static esp_err_t counted(esp_eth_mac_t *mac,uint8_t *buf,uint32_t len)
{
    esp_err_t result=transmit(mac,buf,len);
    atomic_fetch_add(&tx,1);
    if (result!=ESP_OK) atomic_fetch_add(&tx_errors,1);
    return result;
}

void rb31_track_mac(void *arg)
{
    esp_eth_mac_t *mac=arg;
    transmit=mac->transmit;
    if (transmit) mac->transmit=counted;
}
static void link_event(void *handle,esp_event_base_t base,int32_t event,void *data)
{
    if (!data || *(esp_eth_handle_t *)data!=handle) return;
    if (event==ETHERNET_EVENT_DISCONNECTED || event==ETHERNET_EVENT_STOP) ethernet=0;
    if (event==ETHERNET_EVENT_CONNECTED) {
        eth_speed_t speed;
        eth_duplex_t duplex;
        if (esp_eth_ioctl(handle,ETH_CMD_G_SPEED,&speed)==ESP_OK &&
            esp_eth_ioctl(handle,ETH_CMD_G_DUPLEX_MODE,&duplex)==ESP_OK)
            ethernet=(speed==ETH_SPEED_100M?100:10)*(duplex==ETH_DUPLEX_FULL?1:-1);
    }
}
void rb31_ethernet(void *driver)
{
    esp_event_handler_register(ETH_EVENT,ESP_EVENT_ANY_ID,link_event,driver);
}

void rb31_scan(const uint32_t costs[3])
{
    time_t stamp=time(NULL);
    if (stamp<1704067200) return;
    uint32_t scores[3];
    for (unsigned i=0;i<3;i++) scores[i]=costs[i]/100;
    portENTER_CRITICAL(&lock);
    rb31_scan_add(&histogram,stamp/3600,scores);
    portEXIT_CRITICAL(&lock);
}
void rb31_disconnect(const uint8_t mac[6])
{
    unsigned sec=seconds();
    portENTER_CRITICAL(&lock);
    bool alert=rb31_drop(peers,mac,sec);
    portEXIT_CRITICAL(&lock);
    if (alert) rb27_record_notice("Repeated Wi-Fi disconnects");
}

// Optional probes use only these HTTPS endpoints, no credentials or redirects.
// One operation per HTTPS worker turn keeps alerts responsive.
static const char *const sites[]={"https://github.com/","https://telegram.org/","https://vk.com/"};
static const char *const servers[]={"1.1.1.1","8.8.8.8","9.9.9.9"};
static int head(unsigned index)
{
    esp_http_client_config_t cfg={
        .url=sites[index],.method=HTTP_METHOD_HEAD,.timeout_ms=4500,
        .crt_bundle_attach=esp_crt_bundle_attach,.disable_auto_redirect=true,
        .buffer_size=1024,.buffer_size_tx=512
    };
    esp_http_client_handle_t h=esp_http_client_init(&cfg);
    if (!h) return -1;
    int code=esp_http_client_perform(h)==ESP_OK ? esp_http_client_get_status_code(h) : -1;
    esp_http_client_cleanup(h);
    return code>0?code:-1;
}

void rb31_checks(void)
{
    static unsigned next[6],scan_at;
    if (!plan || rb_trial_pending() || rb30_light()) return;
    unsigned sec=seconds();
    if ((plan&16) && sec>=scan_at && sec>120)
        scan_at=sec+(rb_scan_request()==ESP_OK?3600:300);
    if (!rb27_dns_allowed() || !rb_internet_ready() || time(NULL)<1704067200) return;
    for (unsigned i=0;i<6;i++) {
        if (!(plan&(i<3?1u:(2u<<(i-3)))) || sec<next[i]) continue;
        next[i]=sec+900;
        int result=i<3 ? rb31_dns_time(inet_addr(servers[i])) : head(i-3);
        int before=atomic_exchange(&samples[i],result);
        checked[i]=seconds()+1;
        if (i>=3) {
            static const char *const failed[]={"GitHub check failed","Telegram check failed","VK check failed"};
            static const char *const restored[]={"GitHub reachable","Telegram reachable","VK reachable"};
            bool bad=result<0 || result>=500, was_bad=before<0 || before>=500;
            if (bad!=was_bad) rb27_record_notice(bad?failed[i-3]:restored[i-3]);
        }
        break;
    }
}

esp_err_t rb31_reopen(const cJSON *in)
{
    const cJSON *id=cJSON_GetObjectItemCaseSensitive(in,"task");
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirmed")) ||
        !cJSON_IsNumber(id) || id->valuedouble!=id->valueint ||
        id->valueint<0 || id->valueint>=RB31_WORKERS)
        return ESP_ERR_INVALID_ARG;
    if (!atomic_load(&beats[id->valueint])) return ESP_FAIL;
    atomic_fetch_or(&recover,1u<<id->valueint);
    return ESP_OK;
}

esp_err_t rb31_configure(const cJSON *in)
{
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(in,"flags");
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirmed")) ||
        !cJSON_IsNumber(v) || v->valuedouble!=v->valueint || v->valueint<0 || v->valueint>=32)
        return ESP_ERR_INVALID_ARG;
    uint8_t flags=v->valueint;
    return rb27_save_record("x27_monitor",&flags,1);
}

void rb31_diagnostics(cJSON *health)
{
    if (!health) return;
    cJSON *d=cJSON_AddObjectToObject(health,"monitor");
    if (!d) return;
    int link=ethernet;
    cJSON_AddNumberToObject(d,"eth",link);
    cJSON_AddNumberToObject(d,"frames",tx);
    cJSON_AddNumberToObject(d,"failed",tx_errors);
    cJSON_AddBoolToObject(d,"watching",watching);
    cJSON_AddNumberToObject(d,"flags",plan);
    cJSON_AddNumberToObject(d,"stalled",now_stalled);
    if (rb30_light()) return;
    int counts[8],values[12];
    unsigned sec=seconds();
    for (unsigned i=0;i<4;i++) {
        counts[2*i]=missed[i];
        counts[2*i+1]=resumed[i];
    }
    for (unsigned i=0;i<6;i++) {
        unsigned stamp=checked[i];
        values[2*i]=samples[i];
        values[2*i+1]=stamp && stamp<=sec+1 ? (int)(sec+1-stamp) : -1;
    }
    cJSON_AddItemToObject(d,"workers",cJSON_CreateIntArray(counts,8));
    cJSON_AddItemToObject(d,"samples",cJSON_CreateIntArray(values,12));
    cJSON *past=cJSON_AddArrayToObject(d,"previous");
    for (unsigned i=0;past && i<previous.count;i++) {
        rb31_snap_t s=rb31_recent(&previous,i);
        double row[]={s.sec,s.heap,s.largest,s.stalled,s.tx_errors};
        cJSON_AddItemToArray(past,cJSON_CreateDoubleArray(row,5));
    }
    cJSON *hours=cJSON_AddArrayToObject(d,"channels");
    time_t now=time(NULL);
    unsigned hour=now>0 ? now/3600 : 0;
    for (unsigned age=0;hours && age<24;age++) {
        portENTER_CRITICAL(&lock);
        rb31_hour_t h=histogram.hour[(hour-age)%24];
        portEXIT_CRITICAL(&lock);
        if (!h.n || h.stamp!=hour-age) continue;
        int row[]={age,h.sum[0]/h.n,h.sum[1]/h.n,h.sum[2]/h.n,h.n};
        cJSON_AddItemToArray(hours,cJSON_CreateIntArray(row,5));
    }
    cJSON *unstable=cJSON_AddArrayToObject(d,"unstable");
    for (unsigned i=0;unstable && i<RB31_PEERS;i++) {
        portENTER_CRITICAL(&lock);
        rb31_peer_t peer=peers[i];
        portEXIT_CRITICAL(&lock);
        if (peer.count>=3 && sec-peer.first<600) {
            char label[32];
            snprintf(label,sizeof(label),"%02X:%02X:%02X:%02X:%02X:%02X · %u",
                peer.mac[0],peer.mac[1],peer.mac[2],peer.mac[3],peer.mac[4],peer.mac[5],peer.count);
            cJSON_AddItemToArray(unstable,cJSON_CreateString(label));
        }
    }
}
