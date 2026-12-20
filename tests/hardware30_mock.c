// Host simulation of the real timer, config migration and gate entry points.
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "rb27.h"
#include "rb27_hardware_core.h"
#include "rb27_sensors.h"
static int64_t mock_ms;
static bool trial, no_record, offline;
static hw_config_t saved;
static size_t saved_size;
static int level[49], duty, tasks;
static uint64_t configured, sensors;
static void (*timer_cb)(void *);

#define CONFIG_ETH_SPI_MISO_GPIO 12
#define CONFIG_ETH_SPI_MOSI_GPIO 11
#define CONFIG_ETH_SPI_SCLK_GPIO 13
#define CONFIG_ETH_SPI_CS_GPIO 14
#define CONFIG_ETH_SPI_INT_GPIO 10
#define CONFIG_ETH_SPI_RST_GPIO 9
#define CONFIG_ETH_SPI_HOST 1
#define ESP_ERR_INVALID_STATE 4
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
#define pdMS_TO_TICKS(n) (n)
#define pdPASS 1
#define xTaskCreate(fn,name,size,arg,pri,handle) ((void)fn,tasks++,pdPASS)
#define vTaskDelay(n) (mock_ms+=(n))
#define vTaskDelete(x) ((void)(x))
#define esp_rom_delay_us(us) (mock_ms += (us) / 1000)
#define esp_timer_get_time() (mock_ms*1000)
#define esp_timer_start_periodic(t,us) ((us)==100000?ESP_OK:ESP_FAIL)
#define esp_timer_delete(t) ((void)t)
#define esp_wifi_get_max_tx_power(p) (*(p)=0,ESP_FAIL)
#define esp_wifi_set_max_tx_power(p) ((void)(p),ESP_FAIL)
#define esp_sntp_get_sync_status() 0
#define SNTP_SYNC_STATUS_COMPLETED 1
#define led_strip_is_active() false
#define oled_display_get_config(on,sda,scl) (*(on)=false,*(sda)=17,*(scl)=18)
#define oled_shared_i2c_bus(b) (*(b)=NULL)
#define gpio_get_level(pin) level[pin]
#define spi_bus_free(host) ((void)host)
#define SDSPI_HOST_DEFAULT() ((sdmmc_host_t){0})
#define SDSPI_DEVICE_CONFIG_DEFAULT() ((sdspi_device_config_t){0})
#define spi_bus_initialize(host,io,dma) ((void)(io),ESP_FAIL)
#define esp_vfs_fat_sdspi_mount(path,host,slot,mnt,card) ((void)(host),(void)(slot),(void)(mnt),(void)(card),ESP_FAIL)
#define i2c_master_bus_add_device(bus,c,dev) ((void)(bus),(void)(c),(void)(dev),ESP_FAIL)
#define i2c_master_transmit_receive(dev,tx,n,rx,m,t) ((void)(dev),(void)(tx),(void)(rx),ESP_FAIL)
#define i2c_master_transmit(dev,p,n,t) ((void)(dev),(void)(p),ESP_FAIL)
#define i2c_master_receive(dev,p,n,t) ((void)(dev),(void)(p),ESP_FAIL)
#define vpn_is_connected() false
#define get_sta_bytes_received() UINT64_C(0)
#define get_sta_bytes_sent() UINT64_C(0)
#define strlcpy(s,p,size) snprintf(s,size,"%s",p)
typedef void *i2c_master_bus_handle_t, *i2c_master_dev_handle_t, *esp_timer_handle_t;
typedef int wifi_ap_record_t, wifi_config_t, wg_awg_config_t, esp_netif_t;
#include "rb27_hardware_health.h"
typedef struct { struct {int sector_size,capacity;} csd; } sdmmc_card_t;
#define sdmmc_read_sectors(card,out,lba,n) ESP_FAIL
#define esp_vfs_fat_info(p,t,f) (*(t)=1024,*(f)=512,ESP_OK)
typedef struct { int low_limit,high_limit; } pcnt_unit_config_t;
typedef struct { int edge_gpio_num,level_gpio_num; } pcnt_chan_config_t;
typedef struct { int max_glitch_ns; } pcnt_glitch_filter_config_t;
typedef void *pcnt_unit_handle_t, *pcnt_channel_handle_t;
static int mock_pulses;
#define pcnt_new_unit(c,h) (assert((c)->high_limit==32767),*(h)=&mock_pulses,ESP_OK)
#define pcnt_new_channel(u,c,h) (assert((c)->edge_gpio_num==42),*(h)=&mock_pulses,ESP_OK)
#define pcnt_channel_set_edge_action(c,p,n) ESP_OK
#define pcnt_unit_set_glitch_filter(u,c) ((c)->max_glitch_ns==10000?ESP_OK:ESP_FAIL)
#define pcnt_unit_enable(u) ESP_OK
#define pcnt_unit_start(u) ESP_OK
#define pcnt_unit_disable(u) ((void)u)
#define pcnt_del_channel(c) ((void)c)
#define pcnt_del_unit(u) ((void)u)
#define pcnt_unit_clear_count(u) (mock_pulses=0,ESP_OK)
#define pcnt_unit_get_count(u,p) (*(p)=mock_pulses,ESP_OK)

#include "nvs.h"
#define PARAM_NAMESPACE "config"
static hw_history_t history;
static int commits;
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h) { *h=1; return ESP_OK; }
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key,const void *data,size_t n)
{
    assert(!trial && !strcmp(key,"x27_bat_hist") && n==sizeof(history));
    memcpy(&history,data,n);
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h) { commits++; return ESP_OK; }
void nvs_close(nvs_handle_t h) { assert(h==1); }

typedef struct { uint64_t pin_bit_mask; int mode,pull_up_en; } gpio_config_t;
typedef struct { int speed_mode, duty_resolution, timer_num, freq_hz, clk_cfg; } ledc_timer_config_t;
typedef struct { int gpio_num, speed_mode, channel, timer_sel, duty; } ledc_channel_config_t;
typedef struct { const char *name; void (*callback)(void *); } esp_timer_create_args_t;
typedef struct { int dev_addr_length, device_address, scl_speed_hz; } i2c_device_config_t;
typedef struct { int mosi_io_num,miso_io_num,sclk_io_num,quadwp_io_num,quadhd_io_num; } spi_bus_config_t;
typedef struct { int slot,max_freq_khz; } sdmmc_host_t;
typedef struct { int host_id,gpio_cs; } sdspi_device_config_t;
typedef struct { int format_if_mount_failed,max_files; } esp_vfs_fat_sdmmc_mount_config_t;
enum { SPI3_HOST=2,GPIO_MODE_OUTPUT,GPIO_MODE_INPUT,GPIO_MODE_OUTPUT_OD,GPIO_PULLUP_ENABLE,
    I2C_ADDR_BIT_LEN_7,LEDC_LOW_SPEED_MODE,LEDC_TIMER_8_BIT,LEDC_TIMER_0,LEDC_AUTO_CLK,LEDC_CHANNEL_0 };

static int led_gpio=-1, led_strip_gpio=21, antenna_gpio=-1, antenna_en_gpio=-1;
static int gpio_set_level(int pin,int on) {
    assert(pin==FAN_EN || pin==LOAD_EN);
    level[pin]=on;
    return ESP_OK;
}
static int gpio_config(const gpio_config_t *cfg) {
    if (cfg->pin_bit_mask==HW_FAN) assert(level[FAN_EN] && cfg->mode==GPIO_MODE_OUTPUT_OD);
    else assert(cfg->pin_bit_mask==HW_SHED && !level[LOAD_EN] && cfg->mode==GPIO_MODE_OUTPUT);
    configured|=cfg->pin_bit_mask;
    return ESP_OK;
}
static int esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *h) {
    timer_cb=args->callback;
    *h=NULL;
    return ESP_OK;
}
static int ledc_timer_config(const ledc_timer_config_t *t) {
    assert(t->duty_resolution==LEDC_TIMER_8_BIT && t->freq_hz==25000);
    return ESP_OK;
}
static int ledc_channel_config(const ledc_channel_config_t *c) {
    assert(c->gpio_num==FAN_EN && c->duty==256);
    duty=c->duty;
    return ESP_OK;
}
static int ledc_set_duty(int mode,int ch,int value) { duty=value; return ESP_OK; }
#define ledc_update_duty(mode,ch) (offline?ESP_FAIL:ESP_OK)
static int ledc_stop(int mode,int ch,int idle) { duty=256*idle; return ESP_OK; }
bool rb27_load_record(const char *key,void *out,size_t n) {
    if (!strcmp(key,"x27_bat_hist")) {
        assert(n==sizeof(history));
        memcpy(out,&history,n);
        return commits>0;
    }
    if (n!=saved_size) return false;
    memcpy(out,&saved,n);
    return true;
}
bool rb28_record_absent(const char *key) { return no_record; }
int rb27_save_record(const char *key,const void *data,size_t n) {
    assert(n==sizeof(saved));
    memcpy(&saved,data,n);
    saved_size=n;
    return ESP_OK;
}
bool rb_trial_pending(void) { return trial; }
bool rb27_car(void) { return false; }
bool rb27_dacha(void) { return false; }
bool rb31_pms_enabled(void) { return false; }
uint64_t rb29_sensor_pins(void) { return sensors; }
void rb27_sensors_init(void) {}
#include "rb27_hardware.c"

int main(void)
{
    assert(!rb30_ota_power_ok());
    no_record=true;
    rb30_power_init();
    rb27_hardware_init();
    assert(rb30_ota_power_ok() && !timer_cb && !tasks && !configured);
    no_record=false;
    saved=hw_defaults();
    saved.version=3;
    saved_size=HW_V3_SIZE;
    saved.fan=saved.bme=1;
    rb30_power_init();
    assert(rb30_ota_power_ok() && cfg.fan && !cfg.pwm && cfg.co2_limit==1200);
    saved_size=sizeof(saved);
    rb30_power_init();
    assert(!rb30_ota_power_ok()); // wrong size / version
    saved.version=4;
    saved_size=HW_V4_SIZE;
    saved.ups=saved.shed=saved.pwm=saved.ota_guard=1;
    rb30_power_init();
    assert(!rb30_ota_power_ok()); // configured, no monitoring
    led_gpio=LOAD_EN;
    rb27_hardware_init();
    assert(conflict && !timer_cb && !tasks && !configured);
    led_gpio=-1;
    rb27_hardware_init();
    assert(!conflict && timer_cb && tasks==1 && configured==(HW_FAN|HW_SHED));
    assert(!level[LOAD_EN] && duty==256);
    assert(rb27_hardware_pin_reserved(LOAD_EN) && rb29_accessory_busy(HW_SHED));
    readings_t v={.ups=0,.bme_ok=true,.ambient_centi=2500};
    level[UPS_LOW]=level[UPS_BAT]=1;
    for (mock_ms=10; mock_ms<=12210; mock_ms+=100) {
        v.sample_ms=mock_ms;
        poll_inputs(&v,true,mock_ms);
        publish_readings(&v);
        timer_cb(NULL);
        if (mock_ms<12010) assert(!level[LOAD_EN]);
        if (mock_ms<7010) assert(!rb30_ota_power_ok());
    }
    assert(level[LOAD_EN] && !duty && rb30_ota_power_ok());
    cJSON *status=cJSON_CreateObject();
    rb27_hardware_status(status);
    assert(cJSON_IsTrue(cJSON_GetObjectItem(status,"loadOn")) &&
           cJSON_IsTrue(cJSON_GetObjectItem(status,"otaPowerOk")) &&
           cJSON_GetObjectItem(status,"fanPct")->valueint==0);
    // A previous panel saving a subset cannot silently drop the guard.
    const char *keys[]={"co2","co2Limit","otaGuard","pwm","eink","shed"};
    for (unsigned i=0;i<sizeof(keys)/sizeof(*keys);i++) cJSON_DeleteItemFromObject(status,keys[i]);
    assert(rb27_hardware_action("save",status,NULL)==ESP_OK && saved.ota_guard && saved.pwm && saved.shed);
    cJSON_ReplaceItemInObject(status,"ups",cJSON_CreateFalse());
    assert(rb27_hardware_action("save",status,NULL)==ESP_ERR_INVALID_ARG);
    cJSON_Delete(status);
    level[UPS_BAT]=0;
    poll_inputs(&v,true,mock_ms);
    publish_readings(&v);
    assert(!rb30_ota_power_ok()); // raw mains loss immediately blocks updates
    level[UPS_LOW]=0;
    v.ambient_centi=4500;
    poll_inputs(&v,true,mock_ms);
    publish_readings(&v);
    timer_cb(NULL);
    assert(!level[LOAD_EN] && duty==256);
    mock_ms+=2000;
    timer_cb(NULL);
    assert(duty==179); // 70%
    v.bme_ok=false;
    publish_readings(&v);
    timer_cb(NULL);
    assert(duty==256);
    v.bme_ok=true;
    publish_readings(&v);
    offline=true;
    timer_cb(NULL);
    assert(pwm_fault && duty==256);
    cfg.eink=1;
    for (int pin=0;pin<49;pin++) {
        sensors=HW_PIN(pin);
        assert(pins_busy(&cfg)==hw_has_pin(hw_pins(&cfg),pin));
    }
    sensors=0;
    cfg.eink=cfg.ota_guard=0;
    cfg.tach=cfg.tf=cfg.tf_check=cfg.aging=cfg.ina=cfg.gauge=1;
    cfg.capacity_wh=20;
    offline=pwm_fault=false;
    tach_unit=init_tach();
    assert(tach_unit && hw_valid(&cfg));
    assert(append_csv(&v)==-1 && v.health==SD_MOUNT);
    for(int i=0;i<4;i++){
        mock_ms+=2000;
        v.sample_ms=mock_ms;
        publish_readings(&v);
        timer_cb(NULL);
    }
    assert(tach.valid && !tach.rpm && tach.alarm && duty==256);
    status=cJSON_CreateObject();
    rb27_hardware_status(status);
    assert(cJSON_IsTrue(cJSON_GetObjectItem(status,"fanStall")));
    assert(cJSON_GetObjectItem(status,"fanRpm")->valueint==0);
    assert(rb27_hardware_action("save",status,NULL)==ESP_OK && saved.tach && saved.aging && saved.tf_check);
    cJSON_ReplaceItemInObject(status,"ppr",cJSON_CreateNumber(257));
    assert(rb27_hardware_action("save",status,NULL)==ESP_ERR_INVALID_ARG);
    const char *extra[]={"tach","ppr","tfCheck","aging","batteryId"};
    for (int i=0;i<5;i++) cJSON_DeleteItemFromObject(status,extra[i]);
    assert(rb27_hardware_action("save",status,NULL)==ESP_OK && saved.tach && saved.aging && saved.tf_check);
    sensors=SENSOR_CASE;
    assert(rb27_hardware_action("save",status,status)==ESP_ERR_INVALID_STATE);
    cJSON_Delete(status);
    sensors=0;
    for(int i=0;i<2;i++){
        mock_ms+=2000;
        mock_pulses=120;
        v.sample_ms=mock_ms;
        publish_readings(&v);
        timer_cb(NULL);
    }
    assert(tach.rpm==1800 && !tach.alarm && duty==179);
    v.gauge_ok=v.meter_ok=true;
    v.ups=1;
    v.energy.mw=7200;
    load_history(&v);
    for(int i=0;i<=1800;i++) {
        mock_ms+=1000;
        v.sample_ms=v.low_valid_ms=mock_ms;
        v.charge_pct=90-i/90;
        v.energy.mw_ms=7200000LL*i;
        track_discharge(&v,mock_ms);
    }
    assert(commits==1 && history.mwh[0]==18000 && history.drop==20);
    v.history=(hw_history_t){0};
    load_history(&v);
    assert(v.history.drop==20);
    publish_readings(&v);
    status=cJSON_CreateObject();
    rb27_hardware_status(status);
    cJSON *entry=cJSON_GetArrayItem(cJSON_GetObjectItem(status,"batteryHistory"),0);
    assert(entry && cJSON_GetObjectItem(entry,"cycles")->valuedouble==0.2);
    assert(cJSON_GetObjectItem(entry,"wh")->valueint==18);
    assert(cJSON_GetObjectItem(status,"lossPct")->valueint==10);
    assert(!cJSON_GetObjectItem(status,"fanRpm")); // stale
    cJSON_Delete(status);
    history.points[0]=255;
    load_history(&v);
    assert(!v.history.drop);
    history.points[0]=20;
    cfg.battery_id++;
    load_history(&v);
    assert(!v.history.drop);
    puts("Hardware migration, startup isolation, live UPS gate, load and PWM simulation passed");
}
void rb_notice(const char *message) { assert(*message); }
void rb27_toggle_wan(void) { assert(false); }
int rb27_toggle_vpn(void) { return ESP_FAIL; }
int router_request(bool restart) { return ESP_FAIL; }
bool rb_internet_ready(void) { return false; }
const char *router_active_label(void) { return "off"; }
