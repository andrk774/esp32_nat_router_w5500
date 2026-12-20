#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rb27_hardware_health.h"
#include "rb27_hardware_sd.h"
#include "rb27_sensors_core.h"

static void config(void)
{
    hw_config_t c=hw_defaults();
    assert(c.version==5 && HW_V4_SIZE==50 && hw_valid(&c) && !hw_pins(&c));
    assert(!c.tach && !c.aging && !c.tf_check && c.ppr==2);
    c.tach=1;
    assert(!hw_valid(&c));
    c.fan=c.bme=1;
    assert(hw_valid(&c) && hw_pins(&c)==(HW_I2C|HW_FAN|SENSOR_CASE));
    c.buttons=1;
    assert(!hw_valid(&c));
    c.buttons=0;
    c.eink=1;
    assert(!hw_valid(&c));
    c.eink=0;
    c.tf_check=1;
    assert(!hw_valid(&c));
    c.tf=c.aging=c.gauge=c.ups=c.ina=1;
    assert(!hw_valid(&c));
    c.capacity_wh=20;
    assert(hw_valid(&c));
    c.ppr=0;
    assert(!hw_valid(&c));
    c.ppr=5;
    assert(!hw_valid(&c));
    sensor_cfg_t s=sensor_defaults();
    assert(s.version==3 && SENSOR_V2_SIZE==22 && !s.ds && !s.pms);
    s.ds=s.pms=1;
    assert(sensor_valid(&s) && sensor_pins(&s)==(HW_POWER|SENSOR_GPS));
    s.gps=1;
    assert(!sensor_valid(&s));
    s.gps=0;
    s.version=2;
    assert(!sensor_valid(&s));
}

static void cooling(void)
{
    hw_tach_t t={0};
    hw_tach_sample(&t,100,0,2,false);
    hw_tach_sample(&t,2100,120,2,false);
    assert(t.rpm==1800 && t.valid && !t.alarm);
    hw_tach_sample(&t,4100,0,2,false);
    hw_tach_sample(&t,6100,0,2,false);
    assert(t.valid && !t.rpm && !t.alarm);
    hw_tach_sample(&t,8100,0,2,true);
    hw_tach_sample(&t,10100,0,2,true);
    assert(!t.alarm);
    hw_tach_sample(&t,12100,0,2,true);
    assert(t.alarm);
    hw_tach_sample(&t,14100,120,4,true);
    assert(t.alarm && t.rpm==900);
    hw_tach_sample(&t,16100,120,4,true);
    assert(!t.alarm);
    hw_tach_sample(&t,22100,0,2,true);
    assert(!t.valid && !t.alarm);
    hw_tach_sample(&t,24100,-1,2,true);
    assert(!t.valid);
}

static void aging(void)
{
    hw_history_t h={0};
    hw_discharge_t d={0};
    const uint64_t mwh=3600000;
    for (int i=0;i<=1800;++i) {
        bool added=hw_discharge(&d,&h,1000+i*1000,true,95-i/90,i*2*mwh,20);
        assert(added==(i==1800));
    }
    assert(h.drop==20 && h.mwh[0]==18000 && hw_health_pct(&h,20)==90);
    hw_discharge(&d,&h,1803000,true,55,6000*mwh,20); // gap
    assert(h.drop==20);
    hw_discharge(&d,&h,1804000,false,55,6000*mwh,20);
    assert(!d.start);
    for(int i=0;i<=1800;i++)
        hw_discharge(&d,&h,1805000+i*1000,true,60-i/90,6000*mwh+i*mwh,20);
    assert(h.drop==40 && h.mwh[0]==9000 && h.mwh[1]==18000);
    assert(h.points[0]==20 && h.points[1]==20 && !h.points[2]);
    assert(!hw_discharge(&d,&h,3606000,true,20,22000*mwh,20)); // SOC jump
    assert(!hw_discharge(&d,&h,3607000,true,23,22000*mwh,20)); // charging
    assert(h.drop==40);
}

static uint8_t info[512], boot[512], fat[512], mirror[512], mbr[512];
static bool fail;
static bool sector(void *ctx,uint32_t lba,uint8_t *out)
{
    (void)ctx;
    uint8_t *p=lba==0?mbr:lba==2048?boot:lba==2049?info:lba==2080?fat:lba==3104?mirror:NULL;
    if (!p || fail) return false;
    memcpy(out,p,512);
    return true;
}
static void storage(void)
{
    mbr[510]=boot[510]=0x55;
    mbr[511]=boot[511]=0xaa;
    mbr[450]=0x0c;
    mbr[455]=8; // start 2048
    mbr[460]=2; // 131072 sectors
    boot[0]=0xeb;
    boot[12]=2;
    boot[13]=1;
    boot[14]=32;
    boot[16]=2;
    boot[21]=0xf8;
    boot[34]=2;
    boot[37]=4; // 1024 sectors per FAT
    boot[44]=2;
    memset(fat,0xff,12);
    fat[0]=0xf8;
    memcpy(mirror,fat,sizeof(fat));
    assert(hw_fat_check(sector,NULL,140000)==SD_OK);
    boot[48]=1; // optional FSInfo
    assert(hw_fat_check(sector,NULL,140000)==SD_LAYOUT);
    memcpy(info,"RRaA",4);
    memcpy(info+484,"rrAa",4);
    info[510]=0x55;
    info[511]=0xaa;
    assert(hw_fat_check(sector,NULL,140000)==SD_OK);
    info[490]=5; // implausible free cluster count
    assert(hw_fat_check(sector,NULL,140000)==SD_LAYOUT);
    info[490]=0;
    assert(hw_fat_check(sector,NULL,131072)==SD_LAYOUT);
    boot[13]=3;
    assert(hw_fat_check(sector,NULL,140000)==SD_LAYOUT);
    boot[13]=1;
    mirror[100]=1;
    assert(hw_fat_check(sector,NULL,140000)==SD_MIRROR);
    mirror[100]=0;
    fat[7]=0x07;
    assert(hw_fat_check(sector,NULL,140000)==SD_DIRTY);
    fat[7]=0xff;
    fail=true;
    assert(hw_fat_check(sector,NULL,140000)==SD_READ);
    FILE *fp=tmpfile();
    assert(fp && fputs("head\nlog\n",fp)>=0);
    assert(hw_tail_ok(fp,"log\n",4));
    assert(!hw_tail_ok(fp,"mismatch\n",9));
    assert(!hw_tail_ok(fp,"bad\n",4));
    fclose(fp);
}
int main(void)
{
    config();
    cooling();
    aging();
    storage();
    puts("3.1 GPIO, fan feedback, discharge history and FAT32 checks passed");
}
