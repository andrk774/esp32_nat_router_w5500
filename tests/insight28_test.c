#include <assert.h>
#include <stdio.h>
#include "../main/insight28.h"

int main(void)
{
    // A reconnect should not spam the owner. A device marked known stays quiet.
    const uint8_t a[] = {2,3,4,5,6,7}, b[] = {2,3,4,5,6,8};
    client_book_t log = {0};
    const uint32_t t = 1750000000;
    assert(client_append(&log,a,true,false,0,30));
    assert(!client_append(&log,a,false,false,0,40));
    assert(!client_append(&log,a,true,false,0,41));
    assert(!client_append(&log,b,true,true,0,45));
    assert(log.count == 4 && log.rows[0].time == 30);
    // Backdate pre-sync events against uptime, including a join at boot.
    assert(client_sync(&log,t,60));
    assert(log.rows[0].time == t-30 && log.rows[3].time == t-15);
    assert(!client_append(&log,a,true,false,t+10,70));
    assert(client_append(&log,a,true,false,t+901,961));
    assert(!client_append(&log,a,false,false,t+905,965));
    // A full window starts 30 days ago, not at the first day of the month.
    assert(client_sync(&log,t+30*86400,1000));
    assert(log.count == 3 && log.rows[0].time == t+10);
    assert(client_sync(&log,t+30*86400+1000,2000) && !log.count);
    for(int i=0; i<200; ++i) client_append(&log,a,i%2,false,t+i,i);
    assert(log.count == 128 && log.rows[0].time == t+72);
    assert(log.rows[127].joined && log.rows[127].time == t+199);

    // Invalid, overlong or malformed names must never enter a persisted label.
    client_labels_t labels = {0};
    assert(!client_known(&labels,a));
    assert(client_set_label(&labels,a,"Телевизор",2,false));
    assert(client_known(&labels,a));
    assert(!client_set_label(&labels,a,"x\ny",1,false));
    assert(!client_set_label(&labels,a,"x\xFE",1,false));
    assert(!client_set_label(&labels,a,"",88,false));
    assert(!client_set_label(&labels,a,"0123456789012345678901234567890123456789012345678",0,false));
    assert(!strcmp(labels.entries[0].name,"Телевизор"));
    assert(client_set_label(&labels,a,"",0,false)); // Explicit trust without a custom name.
    assert(client_known(&labels,a));
    assert(client_set_label(&labels,a,"",0,true));
    assert(!client_known(&labels,a));
    assert(!client_set_label(&labels,(const uint8_t[6]){1,2}, "group",0,false));
    puts("Router client history, expiry, trust and label validation passed");
}
