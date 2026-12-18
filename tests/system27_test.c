#include <assert.h>
#include <stdio.h>
#include "rb27_rules.h"
#include "../main/policy_core.h"

int main(void)
{
    policy_priority_t p={0};
    policy_time_t clock={0};
    policy_slot_t slot={0};
    slot.record.rule.blocked=1;
    assert(!policy_admit(&slot,clock,true,1500,1,&p,10,true));
    assert(!p.last_us);
    assert(policy_admit(NULL,clock,false,1500,2,&p,10,true));
    assert(!policy_admit(&slot,clock,true,1500,3,&p,10,false));
    slot.record.rule.blocked=0;
    assert(policy_admit(&slot,clock,true,1500,4,&p,10,false));
    assert(!policy_admit(&slot,clock,true,1500,5,&p,10,false));
    assert(slot.record.day_bytes==1500);
    assert(policy_admit(&slot,clock,false,1500,6,&p,10,false));
    assert(!policy_admit(&slot,clock,false,1500,7,&p,10,false));
    assert(policy_admit(&slot,clock,false,1500,2000003,&p,10,false));
    assert(policy_admit(&slot,clock,false,1500,2000004,&p,10,false));
    slot.record.rule.daily=1;
    slot.record.day_bytes=POLICY_MIB-1;
    assert(!policy_admit(&slot,clock,false,1500,2000005,&p,10,true));
    assert(slot.urgent && p.last_us==2);
    login_limits_t table={0};
    for (int i=0;i<5;i++) login_slot(&table,"192.168.4.4",5+i)->failed++;
    assert(login_slot(&table,"192.168.4.4",64)->failed==5);
    assert(!login_slot(&table,"192.168.4.9",64)->failed);
    assert(!login_slot(&table,"192.168.4.4",65)->failed);
    unsigned failures=0;
    for (int i=1;i<=3;i++) { failures=boot_failures(failures,true); assert(failures==(unsigned)i); }
    assert(!boot_failures(failures,false));
    assert(!limit_reached(false,5,9000000));
    assert(!limit_reached(true,0,9000000));
    assert(!limit_reached(true,4,4194303));
    assert(limit_reached(true,4,4194304));
    assert(limit_reached(true,65536,1ULL<<36));
    assert(select_route(1,1,true,true,true,true,true)==0);
    assert(select_route(1,1,true,true,false,true,true)==-1);
    assert(select_route(0,-1,false,false,true,false,true)==-1);
    assert(select_route(0,-1,false,true,true,false,true)==0);
    assert(select_route(0,1,true,true,true,true,false)==1);
    assert(select_route(0,1,true,true,true,false,false)==0);
    assert(select_route(1,-1,true,true,true,true,false)==1);
    puts("Login, crash recovery, mobile cutoff and manual uplink preference passed");
}
