// Pure policy tests. No radio, network interface or sockets.
#include <assert.h>
#include <stdio.h>
#include "../main/rb28_rules.h"

atomic_bool rb30_reserving;
static void access_policy(void)
{
    rb28_settings_t s = {.backup_only=1,.mac_count=1,.mac={{2,1,2,3,4,5}}};
    const uint8_t other[6]={2,1,2,3,4,6};
    assert(rb28_permitted(&s,other,false));
    assert(!rb28_permitted(&s,other,true));
    assert(rb28_permitted(&s,s.mac[0],true));
    uint8_t f[80]={[12]=8,[14]=0x45,[23]=17,[30]=192,[31]=168,[32]=4,[33]=1};
    uint32_t ip;
    memcpy(&ip,f+30,4);
    assert(!policy_frame_mac(f,false,ip)); // local administration
    memset(f+30,255,4);
    assert(!policy_frame_mac(f,false,ip)); // DHCP
    f[30]=8;
    assert(policy_frame_mac(f,false,ip)==f+6);

    s.port_count=2;
    s.ports[0]=(rb28_port_t){.protocol=17,.first=3478,.last=3481};
    s.ports[1]=(rb28_port_t){.protocol=6,.first=443,.last=443};
    f[36]=13; f[37]=150;
    assert(rb28_priority(&s,f,38,false));
    assert(!rb28_priority(&s,f,37,false));
    assert(!rb28_priority(&s,f,38,true));
    f[34]=13; f[35]=153;
    assert(rb28_priority(&s,f,38,true));
    f[35]++;
    assert(!rb28_priority(&s,f,38,true));
    f[21]=1;
    assert(!rb28_priority(&s,f,38,false));
    f[21]=0; f[23]=6;
    assert(!rb28_priority(&s,f,38,false));
    f[14]=0x46; f[40]=1; f[41]=187;
    assert(rb28_priority(&s,f,42,false));
    f[14]=0x40;
    assert(!rb28_priority(&s,f,42,false));
}

static void schedules(void)
{
    rb28_settings_t s={.days=1,.start=1380,.end=60};
    policy_time_t t={.weekday=0,.minute=1380};
    assert(!rb28_sleep(&s,t,1000));
    t.date=20260601;
    assert(!rb28_sleep(&s,t,299)); // initial recovery window
    assert(rb28_sleep(&s,t,300));
    t.weekday=1; t.minute=59;
    assert(rb28_sleep(&s,t,300));
    t.minute++;
    assert(!rb28_sleep(&s,t,300));
    s.days=0;
    t.minute=1;
    assert(!rb28_sleep(&s,t,300));
}

static void dns(void)
{
    rb28_settings_t s={.host_count=1,.hosts={{"nas",12}}};
    uint8_t packet[DNS_UDP_MAX]={0,1,1,0,0,1,0,0,0,0,0,0,
        3,'n','a','s',4,'h','o','m','e',4,'a','r','p','a',0,0,1,0,1};
    uint32_t ip;
    memcpy(&ip,(uint8_t[]){192,168,4,1},4);
    char name[254];
    size_t end=dns_query(packet,31,name);
    assert(end==31);
    assert(!rb28_local(&s,"otherhome.arpa",ip,false,packet,end));
    assert(rb28_local(&s,"nAs.HoMe.ArPa",ip,false,packet,end)==end+16);
    assert((packet[2]&0x84)==0x84 && packet[7]==1);
    assert(!memcmp(packet+end+12,(uint8_t[]){192,168,4,12},4));
    packet[7]=0;
    packet[end-3]=28;
    assert(rb28_local(&s,name,ip,false,packet,end)==end && !packet[7] && !(packet[3]&15));
    assert(rb28_local(&s,name,ip,true,packet,end)==end && (packet[3]&15)==DNS_NXDOMAIN);
    assert(rb28_local(&s,"bad.home.arpa",ip,false,packet,end)==end && (packet[3]&15)==DNS_NXDOMAIN);
    packet[2]=1;packet[3]=0;packet[11]=1;packet[end-3]=1;
    const uint8_t opt[]={0,0,41,16,0,0,0,128,0,0,0};
    memcpy(packet+end,opt,sizeof(opt));
    assert(dns_query(packet,end+sizeof(opt),name)==end);
    assert(rb28_local(&s,name,ip,false,packet,end)==end+16+sizeof(opt));
    assert(dns_read16(packet+end+17)==41 && dns_read16(packet+end+19)==DNS_UDP_MAX);
    assert(packet[end+23]==128);
}

int main(void)
{
    access_policy();
    assert(rb28_overlap(1,1,-60)==8000 && !rb28_overlap(1,6,-30));
    assert(!rb28_crowded(7999,10) && !rb28_crowded(9000,6000));
    assert(rb28_crowded(8000,2000));
    schedules();
    dns();
    puts("Rules 2.8 policy tests passed");
}
