#include <assert.h>
#include <stdio.h>
#include "../main/rb31_watch.h"
int main(void){
    rb31_ring_t ring={0};
    assert(!rb31_valid(&ring));
    for (unsigned i=1;i<=15;i++) rb31_append(&ring,(rb31_snap_t){.sec=i,.heap=100+i});
    assert(rb31_valid(&ring) && ring.count==RB31_DEPTH);
    assert(rb31_recent(&ring,0).sec==15 && rb31_recent(&ring,RB31_DEPTH-1).sec==16-RB31_DEPTH);
    ring.data[0].heap++;
    assert(!rb31_valid(&ring));
    rb31_append(&ring,(rb31_snap_t){.sec=9});
    assert(ring.count==1 && rb31_valid(&ring));
    assert(!rb31_stalled(200,0,20));
    assert(rb31_stalled(12,UINT32_MAX-10,20));
    assert(!rb31_stalled(5,UINT32_MAX-10,20));
    assert(!rb31_stalled(100,101,20));
    rb31_peer_t peers[RB31_PEERS]={0};
    uint8_t mac[6]={2,0,1,2,3,4},other[6]={2,0,1,2,3,5};
    assert(!rb31_drop(peers,mac,1));
    assert(!rb31_drop(peers,mac,120));
    assert(!rb31_drop(peers,other,170));
    assert(rb31_drop(peers,mac,300));
    assert(!rb31_drop(peers,mac,301));
    assert(!rb31_drop(peers,mac,999));
    assert(!rb31_drop(peers,other,1490));
    rb31_hist_t h={0};
    uint32_t costs[3]={40,120,111111};
    rb31_scan_add(&h,0,costs);
    assert(h.hour[0].n==0);
    rb31_scan_add(&h,480000,costs);
    costs[0]=80;
    rb31_scan_add(&h,480000,costs);
    assert(h.hour[0].n==2 && h.hour[0].sum[0]==120);
    rb31_scan_add(&h,480024,costs);
    assert(h.hour[0].n==1 && h.hour[0].sum[0]==80 && h.hour[0].sum[2]==65535);
    puts("RTC history, task deadlines, repeated disconnects and Wi-Fi hourly buckets passed");
}
