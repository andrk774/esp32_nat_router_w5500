#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rb27_sensors_core.h"

static uint8_t roms[3][8]={{0x28,5},{0x28,3},{0x28,4}};
static int active, position, read_slot, op, opcode;
static const uint8_t *reply;
static uint8_t tx[10];
static bool ow_reset(void)
{
    active=7;
    memset(tx,0,sizeof(tx));
    position=read_slot=opcode=op=0;
    return true;
}
static int bit(int i) { return (roms[i][position/8]>>(position%8))&1; }
static int ow_read_bit(void)
{
    if(reply) {
        assert(op==80 && tx[0]==0x55 && tx[9]==0xbe && !memcmp(tx+1,roms[1],8));
        int i=read_slot++;
        assert(i<72);
        return (reply[i/8]>>(i%8))&1;
    }
    assert(op==8 && opcode==0xf0 && read_slot<2 && position<64);
    int value=1;
    for(int i=0;i<3;i++) if(active&(1<<i)) value &= bit(i)^read_slot;
    ++read_slot;
    return value;
}
static void ow_write_bit(int value)
{
    if(reply) {
        assert(op<80);
        tx[op/8]|=value<<(op%8);
        ++op;
        return;
    }
    if(op<8) { opcode|=value<<op++; return; }
    assert(read_slot==2 && position<64);
    for(int i=0;i<3;i++) if(bit(i)!=value) active&=~(1<<i);
    read_slot=0;
    ++position;
}
#include "rb27_sensors_ds.h"

static void probes(void)
{
    for(int i=0;i<3;i++) roms[i][7]=ds_crc(roms[i],7);
    ds_search_t search={0};
    int found=0;
    do {
        assert(ds_search(&search));
        for(int i=0;i<3;i++) if(!memcmp(roms[i],search.rom,8)) found|=1<<i;
    } while(search.branch);
    assert(found==7);
    roms[2][7]^=1;
    search=(ds_search_t){0};
    assert(!ds_search(&search));
    uint8_t pad[]={0x91,0x01,0x4b,0x46,0x7f,0xff,0x0c,0x10,0x70};
    int16_t raw;
    reply=pad;
    assert(ds_read(roms[1],&raw) && raw==401 && read_slot==72);
    pad[0]^=1;
    assert(!ds_read(roms[1],&raw));
    reply=NULL;
    pad[0]=0x5e;
    pad[1]=0xff;
    pad[8]=ds_crc(pad,8);
    assert(ds_temperature(pad,&raw) && raw==-162);
    memset(pad,0,9);
    assert(!ds_temperature(pad,&raw));
    pad[0]=0x50;
    pad[1]=5;
    pad[4]=0x7f;
    pad[8]=ds_crc(pad,8);
    assert(!ds_temperature(pad,&raw));
}
static void dust(void)
{
    pms_t parser={0};
    uint8_t frame[32]={0x42,0x4d,0,28,0,7,0,15,0,30,0,10,0,22,1,2};
    int sum=0;
    for(int i=0;i<30;i++) sum+=frame[i];
    frame[30]=sum>>8;
    frame[31]=sum;
    uint16_t pm[3]={0};
    assert(!sensor_pm(&parser,0x42,pm));
    for(int i=0;i<32;i++) assert(sensor_pm(&parser,frame[i],pm)==(i==31));
    assert(pm[0]==10 && pm[1]==22 && pm[2]==258);
    frame[15]^=1;
    for(int i=0;i<32;i++) assert(!sensor_pm(&parser,frame[i],pm));
    frame[15]^=1;
    frame[29]=1;
    frame[31]++;
    for(int i=0;i<32;i++) assert(!sensor_pm(&parser,frame[i],pm));
    frame[29]=0;
    frame[31]--;
    for(int i=0;i<18;i++) assert(!sensor_pm(&parser,frame[i],pm));
    for(int i=0;i<32;i++) assert(sensor_pm(&parser,frame[i],pm)==(i==31));
}
int main(void)
{
    probes();
    dust();
    puts("3.1 multi-drop 1-Wire search, scratchpad validation and PMS5003 framing passed");
}
