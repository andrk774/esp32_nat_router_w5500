#include <assert.h>
#include <stdio.h>
#include <arpa/inet.h>
#include "rb29_health_core.h"
#include "../main/rb27_health_probe.h"
#include <limits.h>

typedef int esp_http_client_handle_t;
static int sent,code,limit;
static int64_t now;
static int64_t esp_timer_get_time(void){ return now; }
static bool sample_fresh(void){ return sent<limit; }
static int esp_http_client_write(int c,const char *bytes,int size){
    assert(c==1 && size>0 && size<=1024 && sent+size<=262144);
    for (int i=0;i<size;i++) assert(!bytes[i]);
    sent+=size;
    now+=1000;
    return size;
}
static int esp_http_client_fetch_headers(int c){ return c==1 ? 0 : -1; }
static int esp_http_client_get_status_code(int c){ return c==1 ? code : 0; }
#include "../main/rb27_health_transfer.h"

static void check_upload(void) {
    limit=INT_MAX;
    code=200;
    assert(rb30_upload(1,30000000)==8192 && sent==262144);
    code=302;sent=0;
    assert(rb30_upload(1,30000000)==-2);
    limit=2000;code=200;sent=0;
    assert(rb30_upload(1,30000000)==-2 && sent==2048);
    limit=INT_MAX;sent=0;
    assert(rb30_upload(1,now+5000)==-2 && sent==5120);
}

static unsigned calls,ceiling,candidate;
static bool lossy;
static int mock_echo(int fd,rb30_echo_t *e) {
    assert(fd==17 && ++calls<=18);
    assert(e->bytes>=1280 && e->bytes<=1500);
    if (e->bytes>ceiling) e->bytes=ceiling;
    return e->bytes<=candidate && (!lossy || !(calls%2));
}
static void check_path_mtu(void) {
    rb30_echo_t echo={0};
    for (ceiling=1280;ceiling<=1500;ceiling+=11) {
        for (candidate=1279;candidate<=1500;candidate++) {
            lossy=(candidate%2)==0;
            calls=0;
            int estimate=rb30_estimate_mtu(17,&echo,mock_echo);
            assert(estimate==(candidate<1280 ? -2 : (int)(candidate>ceiling ? ceiling : candidate)));
        }
    }
}

static void check_probe(void) {
    assert(rb30_portal_code("HTTP/1.1 204 ",13)==1);
    assert(rb30_portal_code("HTTP/1.0 302 ",13)==2);
    assert(rb30_portal_code("HTTP/1.1 511 ",13)==2);
    assert(rb30_portal_code("HTTP/1.1 200 ",13)==2);
    assert(rb30_portal_code("HTTP/1.1 500 ",13)==-2);
    assert(rb30_portal_code("HTTP/1.1 2048",13)==-2);
    assert(rb30_portal_code("HTTP/1.1 20",11)==-2);
    assert(rb30_portal_code("HTTP/1.1 204\r",13)==1);
    uint32_t src=inet_addr("192.168.3.41"),dst=inet_addr("1.1.1.1");
    uint8_t pkt[1500]={0};
    rb30_echo(pkt,1500,src,dst,12345);
    assert(pkt[0]==0x45 && pkt[6]==0x40 && pkt[8]==64);
    assert(pkt[20]==8 && !pkt[21] && !memcmp(pkt+12,&src,4) && !memcmp(pkt+16,&dst,4));
    assert(!rb30_echo_reply(pkt,1500,1500,src,dst,12345));
    pkt[20]=0;
    memcpy(pkt+12,&dst,4);
    memcpy(pkt+16,&src,4);
    assert(rb30_echo_reply(pkt,1500,1500,src,dst,12345));
    assert(!rb30_echo_reply(pkt,1500,1500,src,dst,1));
    assert(!rb30_echo_reply(pkt,1500,1492,src,dst,12345));
    assert(!rb30_echo_reply(pkt,10,1500,src,dst,12345));
    assert(!rb30_echo_reply(pkt,1500,1500,src,src,12345));
    pkt[6]=0x20;
    assert(!rb30_echo_reply(pkt,1500,1500,src,dst,12345));
}
int main(void) {
    check_probe();
    check_upload();
    check_path_mtu();
    assert(rb29_overlap(inet_addr("192.168.1.1"),inet_addr("255.255.255.0"),
           inet_addr("192.168.3.1"),inet_addr("255.255.0.0")));
    assert(!rb29_overlap(1,0,3,0));
    assert(!rb29_overlap(inet_addr("10.2.1.1"),inet_addr("255.255.255.0"),
           inet_addr("10.2.0.1"),inet_addr("255.255.255.0")));
    assert(rb29_cgnat(inet_addr("100.64.0.0")) && rb29_cgnat(inet_addr("100.127.255.255")));
    assert(!rb29_cgnat(inet_addr("100.128.0.0")));
    assert(rb29_target("1.1.1.1") && !rb29_target("127.0.0.1") && !rb29_target("0.0.0.0") &&
       !rb29_target("224.1.2.3") && !rb29_target("192.168.4.2") && !rb29_target("10.1"));
    assert(rb29_test_allowed(false,false,true));
    assert(!rb29_test_allowed(true,false,false));
    assert(!rb29_test_allowed(true,true,true));
    assert(rb29_test_allowed(true,true,false));
    rb29_guard_t g={0};
    for(int i=1;i<=4;i++) assert(!rb29_hold(&g,i*5,true,true,false));
    assert(rb29_hold(&g,26,true,true,false));
    assert(!rb29_hold(&g,32,true,false,false));
    assert(!rb29_hold(&g,39,true,true,true));
    assert(!rb29_hold(&g,400,true,true,false));
    rb29_window_t w={0};
    assert(rb29_jitter(&w)==-1);
    for(unsigned i=0;i<16;i++) rb29_observe(&w,12+4*(i%2));
    assert(rb29_jitter(&w)==4);
    assert(!rb29_leak(&w));
    for(unsigned i=0;i<12;i++) rb29_observe(&w,100000-i*1000);
    assert(rb29_leak(&w));
    rb29_observe(&w,120000);
    assert(!rb29_leak(&w));
    assert(rb29_migrate(inet_addr("192.168.4.96"),inet_addr("192.168.4.1"),inet_addr("10.0.0.1"))==inet_addr("10.0.0.96"));
    assert(rb29_migrate(0,0,0)==0);
    assert(rb29_migrate(inet_addr("192.168.4.96"),inet_addr("192.168.4.1"),inet_addr("10.0.0.96"))==UINT32_MAX);
    assert(rb29_migrate(inet_addr("192.168.1.96"),inet_addr("192.168.4.1"),inet_addr("10.0.0.1"))==UINT32_MAX);
    puts("Health, DHCP, stability, probe and overlap tests passed");
}
