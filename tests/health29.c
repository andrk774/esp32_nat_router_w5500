#include <assert.h>
#include <stdio.h>
#include <arpa/inet.h>
#include "rb29_health_core.h"
int main(void) {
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
