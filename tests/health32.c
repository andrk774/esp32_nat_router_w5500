#include <assert.h>
#include <stdio.h>
#include "../main/rb32_model.h"

static void memory(void)
{
    rb32_window_t leak={0},flat={0},cache={0},growth={0};
    for (unsigned i=0;i<18;i++) {
        unsigned now=100+60*i;
        rb32_observe(&leak,now,100*1024-1024*i);
        rb32_observe(&flat,now,100*1024+i%2*4096);
        rb32_observe(&cache,now,100*1024-(i>=8 ? 16384 : 0));
        rb32_observe(&growth,now,65536+i*256);
        if (i<10) assert(rb32_forecast(&leak).eta==-1);
    }
    rb32_estimate_t e=rb32_forecast(&leak);
    assert(e.eta==71*60 && e.rate==60*1024);
    assert(rb32_forecast(&growth).eta==-1 && rb32_growth(&growth)>0);
    assert(rb32_forecast(&flat).eta==-1 && rb32_forecast(&cache).eta==-1);
    assert(rb32_growth(&leak)==0);
    rb32_observe(&leak,100+60*18,110*1024); // recovery
    assert(rb32_forecast(&leak).eta==-1);
    rb32_observe(&leak,3000,12000); // gap
    assert(leak.n==1 && rb32_forecast(&leak).eta==0);
    for(unsigned i=1;i<12;i++) rb32_observe(&leak,3000+i*64,65536-256*i);
    assert(rb32_forecast(&leak).eta==-1); // old low reading
}

static bool sample(rb32_usb_t *s,unsigned sec,unsigned session,unsigned id,bool silent,
                   bool online,bool enabled,bool allowed)
{
    return rb32_usb_observe(s,sec,(rb32_poll_t){session,id,silent,online,online},enabled,allowed);
}

static void modem(void)
{
    rb32_usb_t u={0};
    // A modem that never came online cannot be diagnosed as hung.
    for(unsigned i=0;i<6;i++) assert(!sample(&u,i*60,1,i+1,true,false,true,true));
    assert(!sample(&u,400,1,7,false,true,true,true));
    assert(!sample(&u,460,1,8,true,false,true,true));
    assert(!sample(&u,520,1,8,true,false,true,true));
    assert(u.failures==1);
    assert(!sample(&u,580,1,9,true,false,true,true));
    assert(!sample(&u,640,1,10,false,false,true,true));
    assert(u.failures==0);
    assert(!sample(&u,660,1,20,false,true,true,true));
    for(unsigned i=0;i<4;i++) assert(!sample(&u,700+i*60,1,11+i,true,false,false,true));
    assert(u.state==RB32_HUNG && !u.cycles);
    assert(!sample(&u,950,1,15,true,false,true,false) && u.state==RB32_BLOCKED);
    assert(sample(&u,1010,1,16,true,false,true,true) && u.cycles==1);
    assert(!sample(&u,1070,1,17,true,false,true,true));
    assert(!sample(&u,1130,2,1,true,false,true,true)); // replacement
    assert(!sample(&u,1190,2,2,false,true,true,true));
    for(unsigned i=0;i<4;i++) assert(!sample(&u,1250+i*60,2,3+i,true,false,true,true));
    assert(u.state==RB32_COOLDOWN && u.cycles==1);
    assert(sample(&u,1700,2,7,true,false,true,true) && u.cycles==2);
    assert(!sample(&u,2300,2,8,true,false,true,true));
    assert(u.state==RB32_EXHAUSTED);
    assert(!sample(&u,2360,0,0,false,false,true,true) && u.state==RB32_IDLE);
    assert(u.cycles==2);
}

int main(void)
{
    memory();
    modem();
    assert(rb32_hostname("logs.example.org") && rb32_hostname("a-b.my-2.example.com"));
    const char *bad[]={"127.0.0.1","x..y","x.org/","x.org@a.org","host","x.2x",
        "a-.org","x.-a.org","x.org:443","https://x.org","a.org\r\n","x.org."};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) assert(!rb32_hostname(bad[i]));
    puts("RAM forecast, growth detection, USB session safety and diagnostic hosts passed");
}
