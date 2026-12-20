#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define OLED_PAGES (OLED_HEIGHT/8)
#define FB_SIZE (OLED_WIDTH * OLED_PAGES)
#include "../components/oled_display/oled_frame.h"

int main(void)
{
    fb_clear();
    fb_set_pixel(0,0);
    fb_set_pixel(OLED_WIDTH-1,OLED_HEIGHT-1);
    fb_set_pixel(-1,0);
    fb_set_pixel(0,OLED_HEIGHT);
    fb_draw_char(1,0,'A');
    const uint8_t *packet=fb_packet();
    assert(packet[0]==0x40 && packet[1]==1 && packet[FB_SIZE]==128);
    assert(!memcmp(packet+2, &font5x7[('A'-32)*5], 5));
    assert(packet+1==framebuffer); // single buffer for drawing and transmission
    fb_clear();
    assert(fb_packet()[0]==0x40);
    for (unsigned i=1; i<=FB_SIZE; ++i) assert(packet[i]==0);
    printf("OLED %dx%d single-buffer transfer passed\n",OLED_WIDTH,OLED_HEIGHT);
}
