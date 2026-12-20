#include <assert.h>
#include <stdio.h>
#include "../main/rb30_resources.h"

int main(void)
{
    assert(rb30_keep_panel("hardware")); // never remove relay stop controls
    assert(rb30_keep_panel("family") && rb30_keep_panel("health"));
    assert(!rb30_keep_panel("network"));
    rb30_load_t load={0};
    for(int i=0;i<2;i++) assert(!rb30_pressure(&load,19000,14000));
    assert(!rb30_pressure(&load,42000,21000)); // Transient dip
    for(int i=0;i<3;i++) rb30_pressure(&load,19000,14000);
    assert(load.light && load.transitions==1);
    for(int i=0;i<11;i++) assert(rb30_pressure(&load,50000,34000));
    assert(rb30_pressure(&load,40000,9000)); // Fragmentation resets recovery
    for(int i=0;i<11;i++) assert(rb30_pressure(&load,50000,34000));
    assert(!rb30_pressure(&load,50000,34000));
    assert(rb30_pressure(&load,48000,3500)); // Smallest usable block
    assert(load.transitions==2);
    assert(rb30_pressure(&load,0,0));
    rb30_flash_t flash={0};
    rb30_record_flash(&flash,9,4097,2,8192);
    rb30_record_flash(&flash,11,UINT32_MAX-7,3,12288);
    rb30_record_flash(&flash,12,8,5,20480);
    assert(flash.writes==12 && flash.bytes==(1ULL<<32)+8 && flash.erases==5 && flash.erased==20480);
    puts("RAM guard, hysteresis and flash counter wrap passed");
}
