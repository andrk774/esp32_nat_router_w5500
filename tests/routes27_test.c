#include <assert.h>
#include <stdio.h>
#include "rb27_routes.c"

static bool pending, travel, associated;
static int connect_count_test, set_count, reboots;
static esp_netif_t sta;
static esp_netif_ip_info_t info;
static wifi_config_t configured;
static struct netif ap, wan, wg;
static struct netif *chosen;
static routes_t persisted;
static size_t record_size;
static vpn_record_t records[VPNS];
static unsigned writes;
uint32_t my_ap_ip;
int32_t vpn_port, vpn_mtu, vpn_enabled, vpn_keepalive, vpn_killswitch, vpn_proto, vpn_route_all;
char *vpn_private_key,*vpn_public_key,*vpn_preshared_key,*vpn_endpoint,*vpn_address,*vpn_netmask,*vpn_dns;

void wireguard_random_bytes(void *buf, size_t size) { assert(0); }
bool rb_trial_pending(void) { return pending; }
bool rb27_safe_mode(void) { return false; }
bool rb27_travel(void) { return travel; }
bool router_wifi_primary(void) { return true; }
void rb27_reboot(void) { reboots++; }
struct netif *rb27_vpn_netif(void) { return &wg; }
bool vpn_is_connected(void) { return wg.link; }

static void *storage(const char *key,size_t size)
{
    if (!strcmp(ROUTES_KEY,key)) {
        assert(size==sizeof(persisted) || size==offsetof(routes_t,bssid));
        return &persisted;
    }
    for (unsigned i=0;i<VPNS;i++) {
        if (strcmp(key,vpn_keys[i])) continue;
        assert(size==sizeof(records[i]));
        return &records[i];
    }
    assert(0);
    return NULL;
}
bool rb27_load_record(const char *key, void *out,size_t size)
{
    if (!strcmp(key,ROUTES_KEY) && size!=record_size) return false;
    if (!strcmp(key,ROUTES_KEY)) { memcpy(out,&persisted,size); return true; }
    memcpy(out,storage(key,size),size);
    return *(uint8_t *)out!=0;
}
int rb27_save_record(const char *key,const void *data,size_t size)
{
    memcpy(storage(key,size),data,size);
    if (!strcmp(key,ROUTES_KEY)) record_size=size;
    ++writes;
    return ESP_OK;
}
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *name)
{
    assert(!strcmp(name,"WIFI_STA_DEF"));
    return &sta;
}
int esp_netif_get_ip_info(esp_netif_t *netif, esp_netif_ip_info_t *output)
{
    assert(netif==&sta);
    *output=info;
    return ESP_OK;
}
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *record) { return associated ? ESP_OK : ESP_FAIL; }
esp_err_t esp_wifi_disconnect(void) { associated=false; return ESP_OK; }
esp_err_t esp_wifi_connect(void) { ++connect_count_test; return ESP_OK; }
esp_err_t esp_wifi_set_config(int id,wifi_config_t *cfg)
{
    assert(id==WIFI_IF_STA);
    ++set_count;
    configured=*cfg;
    return ESP_OK;
}

struct netif *__real_ip4_route_src_hook(const ip4_addr_t *src,const ip4_addr_t *dest)
{
    return &wan;
}
err_t __real_ethernet_input(struct pbuf *p, struct netif *inp)
{
    ip4_addr_t local=current_src;
    // Replies generated on the router itself use regular routing.
    assert(__wrap_ip4_route_src_hook(&local,&current_dest)==&wan);
    assert(__wrap_ip4_route_src_hook(NULL,&current_dest)==&wan);
    chosen=__wrap_ip4_route_src_hook(&current_src,&current_dest);
    return ESP_OK;
}

static bool run(const char *op,const char *body)
{
    cJSON *in=cJSON_Parse(body), *out=cJSON_CreateObject();
    assert(in);
    unsigned before=writes;
    bool success=rb27_routes_action(op,in,out)==ESP_OK;
    assert(writes==before+success);
    cJSON_Delete(in);
    cJSON_Delete(out);
    if (success) {
        // Simulate fresh static storage at boot.
        if (active_file) {
            free(active_file);
            active_file=NULL;
            tunnel=(tunnel_t){0};
            vpn_private_key=vpn_public_key=vpn_preshared_key=NULL;
            vpn_endpoint=vpn_address=vpn_netmask=vpn_dns=NULL;
            vpn_enabled=vpn_proto=vpn_route_all=0;
        }
        memset(names,0,sizeof(names));
        atomic_store(&attempting,0);
        rb27_routes_load();
    }
    return success;
}

static void networks(void)
{
    // Pre-3.0 records contain the exact 653-byte prefix.
    persisted.version=1;
    strcpy(persisted.network[0].ssid,"Hotel");
    persisted.network[0].open=1;
    record_size=5+60+6*(33+64+1);
    rb27_routes_load();
    assert(!strcmp(routes.network[0].ssid,"Hotel"));
    wifi_ap_record_t record;
    rb27_routes_reconnect(&record);
    assert(connect_count_test==1 && set_count==0 && !rb27_routes_travel());
    assert(!run("wifiSave","{\"slot\":1,\"ssid\":\"Hotel\",\"password\":\"tiny\",\"open\":false}"));
    assert(!run("wifiSave","{\"slot\":1,\"ssid\":\"Hotel\",\"password\":\"notempty\",\"open\":true}"));
    assert(!run("wifiSelect","{\"slot\":3,\"automatic\":true}"));
    assert(!run("wifiSelect","{\"slot\":0,\"automatic\":true}"));
    assert(run("wifiSave","{\"slot\":1,\"ssid\":\"Hotel\",\"password\":\"\",\"open\":true}"));
    assert(persisted.version==1 && record_size==offsetof(routes_t,bssid));
    assert(!run("wifiSave","{\"slot\":5,\"ssid\":\"Hotel\",\"password\":\"\",\"open\":true}"));
    assert(!run("wifiSave","{\"slot\":5,\"ssid\":\"Phone\",\"password\":\"hotspot password\",\"open\":false,\"bssid\":\"01:00:00:00:00:01\"}"));
    assert(!run("wifiSave","{\"slot\":5,\"ssid\":\"Phone\",\"password\":\"hotspot password\",\"open\":false,\"bssid\":17}"));
    assert(run("wifiSave","{\"slot\":5,\"ssid\":\"Phone\",\"password\":\"hotspot password\",\"open\":false,\"bssid\":\"02:ab:00:11:22:33\"}"));
    assert(persisted.version==2 && record_size==sizeof(routes_t));
    assert(!rb27_routes_travel());
    travel=true;
    assert(rb27_routes_travel() && first_network()==1 && next_network(1)==5);
    travel=false;
    assert(run("wifiSelect","{\"slot\":5,\"automatic\":true}"));
    assert(!run("wifiRemove","{\"slot\":5}"));
    assert(rb27_routes_travel());
    rb27_routes_reconnect(&record);
    assert(!strcmp((char *)configured.sta.ssid,"Phone"));
    assert(!strcmp((char *)configured.sta.password,"hotspot password"));
    assert(configured.sta.threshold.authmode==WIFI_AUTH_WPA2_PSK);
    assert(configured.sta.bssid_set && !memcmp(configured.sta.bssid,"\x02\xab\x00\x11\x22\x33",6));
    rb27_routes_reconnect(&record);
    assert(!strcmp((char *)configured.sta.ssid,"Hotel") && !configured.sta.password[0]);
    assert(!configured.sta.bssid_set);
    info.ip.addr=1;
    associated=true;
    for (int i=0;i<6;i++) rb27_routes_reconnect(&record);
    assert(associated && set_count==2);
    info.ip.addr=0;
    for (int i=0;i<4;i++) rb27_routes_reconnect(&record);
    assert(!associated);
    rb27_routes_reconnect(&record);
    assert(!strcmp((char *)configured.sta.ssid,"Phone"));
    assert(run("wifiSelect","{\"slot\":1,\"automatic\":false}"));
    assert(next_network(1)==1);
    assert(run("wifiRemove","{\"slot\":5}"));
    assert(!run("wifiSelect","{\"slot\":0,\"automatic\":false,\"bssid\":\"00:00:00:00:00:00\"}"));
    assert(run("wifiSelect","{\"slot\":0,\"automatic\":false,\"bssid\":\"FE:01:02:03:04:05\"}"));
    rb30_pin_original(&configured);
    assert(configured.sta.bssid_set && configured.sta.bssid[0]==0xfe);
    assert(run("wifiSelect","{\"slot\":0,\"automatic\":false,\"bssid\":\"\"}"));
    rb30_pin_original(&configured);
    assert(!configured.sta.bssid_set);
    assert(!rb27_routes_travel());
    assert(persisted.version==1 && record_size==offsetof(routes_t,bssid));
}

static void packets(void)
{
    my_ap_ip=ap.ip.addr=inet_addr("192.168.4.1");
    current_src.addr=inet_addr("192.168.4.42");
    current_dest.addr=inet_addr("203.0.113.2");
    uint8_t frame[34]={0,0,0,0,0,0,2,3,4,5,6,7,8,0,0x45};
    struct pbuf packet={frame,sizeof(frame)};
    netif_default=&wan;
    wan.up=wan.link=true;
    wg.up=true;
    __wrap_ethernet_input(&packet,&ap);
    assert(chosen==&ap); // lwIP drops when output == input
    wg.link=true;
    __wrap_ethernet_input(&packet,&ap);
    assert(chosen==&wg);
    current_src.addr=inet_addr("192.168.4.73");
    __wrap_ethernet_input(&packet,&ap);
    assert(chosen==&wg);
    assert(__wrap_ip4_route_src_hook(&current_src,&current_dest)==&wan);
    __wrap_ethernet_input(&packet,&wan);
    assert(chosen==&wan);
    frame[11]++;
    __wrap_ethernet_input(&packet,&ap);
    assert(chosen==&wan);
    netif_default=&wg;
    __wrap_ethernet_input(&packet,&ap);
    assert(chosen==&ap);
    netif_default=&wan;
    frame[11]--;
    current_dest.addr=my_ap_ip;
    __wrap_ethernet_input(&packet,&ap);
    assert(chosen==&wan);
}

#define KEY1 "AQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQE="
#define KEY2 "AgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgI="
#define VPN(awg,allow) "{\"name\":\"Test\",\"slot\":1,\"conf\":\"[Interface]\\nPrivateKey=" KEY1 "\\nAddress=10.0.0.2/24\\nDNS=1.1.1.1\\n" awg "[Peer]\\nPublicKey=" KEY2 "\\nEndpoint=example.org:51820\\nAllowedIPs=" allow "\\n\"}"
int main(void)
{
    char *base=strdup("legacy");
    vpn_private_key=base;
    rb27_routes_load();
    networks();
    assert(vpn_private_key==base && !vpn_enabled);
    assert(!run("vpnSave",VPN("","10.0.0.0/8")));
    assert(!run("vpnSave",VPN("Jc=129\\n","0.0.0.0/0")));
    assert(!run("vpnSave",VPN("H1=2\\n","0.0.0.0/0")));
    assert(!run("vpnSave",VPN("Unknown=1\\n","0.0.0.0/0")));
    assert(!run("vpnSave",VPN("PrivateKey=invalid\\n","0.0.0.0/0")));
    assert(!run("vpnSelect","{\"slot\":1,\"clients\":[]}"));
    assert(!run("vpnSelect","{\"slot\":0,\"clients\":[\"02:03:04:05:06:07\"]}"));
    assert(run("vpnSave",VPN("","0.0.0.0/0")));
    assert(vpn_private_key==base && !vpn_enabled);
    assert(run("vpnRemove","{\"slot\":1}"));
    assert(!names[0][0]);
    char second[]=VPN("","0.0.0.0/0");
    strstr(second,"\"slot\":1")[7]='2';
    assert(run("vpnSave",second));
    assert(run("vpnSave",VPN("Jc=1\\nJmin=5\\nJmax=8\\n","0.0.0.0/0, ::/0")));
    assert(!run("vpnSelect","{\"slot\":1,\"clients\":[\"01:03:04:05:06:07\"]}"));
    assert(!run("vpnSelect","{\"slot\":1,\"clients\":[\"02:03:04:05:06:07\",\"02:03:04:05:06:07\"]}"));
    assert(run("vpnSelect","{\"slot\":1,\"clients\":[\"02:03:04:05:06:07\"]}"));
    assert(!run("vpnRemove","{\"slot\":1}"));
    assert(vpn_enabled && vpn_proto && !vpn_route_all && vpn_killswitch);
    assert(!strcmp(vpn_endpoint,"example.org") && vpn_port==51820 && !*vpn_dns);
    assert(!strcmp(vpn_netmask,"255.255.255.0") && rb27_routes_awg()->jmin==5);
    packets();
    cJSON *out=cJSON_CreateObject();
    rb27_routes_status(out);
    char *json=cJSON_PrintUnformatted(out);
    assert(strstr(json,"Test") && !strstr(json,KEY1) && !strstr(json,KEY2) &&
           !strstr(json,"password") && !strstr(json,"example.org"));
    free(json);
    cJSON_Delete(out);
    pending=true;
    assert(rb27_toggle_vpn()!=ESP_OK && !reboots);
    pending=false;
    assert(rb27_toggle_vpn()==ESP_OK && reboots==1 && pause_next==PAUSE_MAGIC);
    assert(run("vpnSelect","{\"slot\":2,\"clients\":[]}"));
    assert(vpn_enabled && !vpn_proto && vpn_route_all && !rb27_routes_awg());
    assert(!strcmp(vpn_dns,"1.1.1.1") && rb27_vpn_paused());
    assert(rb27_toggle_vpn()==ESP_OK && pause_next==0);
    assert(run("vpnSelect","{\"slot\":0,\"clients\":[]}"));
    assert(!vpn_enabled && !rb27_vpn_paused() && !active_file);
    puts("VPN profiles, client routing and travel Wi-Fi passed");
}
