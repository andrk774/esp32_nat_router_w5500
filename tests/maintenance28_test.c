#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../main/rb28_maintenance.h"

int main(void)
{
    uint8_t image[1024]={[0]=0xe9,[3]=0x40,[12]=9,[15]=2,[17]=4};
    assert(!rb28_layout_ok(image,sizeof(image),0,2));
    strcpy((char *)image+300,rb_layouts[1]);
    assert(rb28_layout_ok(image,sizeof(image),1,2));
    assert(!rb28_layout_ok(image,sizeof(image),0,2));
    assert(!rb28_layout_ok(image,sizeof(image),1,1));
    assert(!rb28_layout_ok(image,sizeof(image),1,5));
    assert(!rb28_layout_ok(image,320,1,3));
    strcpy((char *)image+300,rb_layouts[2]);
    assert(!rb28_layout_ok(image,sizeof(image),1,3));
    assert(rb28_layout_ok(image,sizeof(image),2,3));
    image[3]=0x30;
    assert(!rb28_layout_ok(image,sizeof(image),2,3));

    uint32_t ram[1024];
    assert(!rb28_pattern(NULL,1024) && rb28_pattern(ram,1024));
    assert(!setenv("TZ","UTC0",1));
    tzset();
    time_t midnight=1735689600;
    assert(rb28_next_window(midnight,1)==midnight+3600);
    assert(rb28_next_window(midnight,0)==midnight+86400);
    assert(!rb28_next_window(midnight,6) && !rb28_next_window(0,1));
    assert(!setenv("TZ","EST5EDT,M3.2.0,M11.1.0",1));
    tzset();
    struct tm eve={.tm_year=125,.tm_mon=2,.tm_mday=8,.tm_hour=21,.tm_isdst=-1};
    assert(!rb28_next_window(mktime(&eve),2));
    puts("Board, chip revisions, RAM and maintenance window tests passed");
}
