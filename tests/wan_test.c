#include <assert.h>
#include <stdio.h>
#include "../main/router_logic.h"
int main(void) {
    uint8_t dhcp[28]={[0]=0x45,[9]=17,[16]=255,[17]=255,[18]=255,[19]=255,[21]=68,[23]=67};
    assert(dhcp_broadcast(dhcp,sizeof(dhcp)));
    assert(!dhcp_broadcast(dhcp,27));
    dhcp[23]=53;
    assert(!dhcp_broadcast(dhcp,sizeof(dhcp)));
    dhcp[23]=67;
    dhcp[19]=10;
    assert(!dhcp_broadcast(dhcp,sizeof(dhcp)));
    for (int m = WAN_ETH; m <= WAN_ECM; ++m)
        assert(wan_parse(wan_name(m)) == (wan_mode_t)m);
    assert(!wan_config_valid(wan_parse("other"), WAN_NONE));
    assert(!wan_config_valid(WAN_WIFI, WAN_PPP));
    assert(!wan_config_valid(WAN_ETH, WAN_WIFI));
    assert(wan_config_valid(WAN_ETH, WAN_RNDIS));
    assert(wan_config_valid(WAN_ECM, WAN_NONE));
    health_t a = {0}, b = {0};
    assert(preferred_link(-1, false, false, a, b) == -1);
    assert(preferred_link(0, false, true, a, b) == 1);
    record_probe(&b, true);
    for (int i=1; i<=3; ++i) {
        record_probe(&a, false);
        assert(preferred_link(0, true, true, a, b) == (i==3 ? 1 : 0));
    }
    assert(preferred_link(0, true, true, a, a) == 0);
    for (int i=1; i<=3; ++i) {
        record_probe(&a, true);
        assert(preferred_link(1, true, true, a, b) == (i==3 ? 0 : 1));
    }
    assert(preferred_link(1, true, false, a, b)==0);
    for (int i=0; i<300; ++i) record_probe(&a, false);
    assert(a.failures == 255 && a.success == 0);
    assert(!guest_destination(0xc0a80401));
    assert(!guest_destination(0x0a000002));
    assert(!guest_destination(0xac1fffff));
    assert(!guest_destination(0x64400001));
    assert(!guest_destination(0x7f000001));
    assert(!guest_destination(0xe0000001));
    assert(guest_destination(0x08080808));
    assert(guest_destination(0x01010101));
    puts("WAN selection and guest addressing passed");
}
