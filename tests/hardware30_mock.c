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
typedef int wifi_ap_record_t, wifi_config_t, wg_awg_config_t, esp_netif_t, sdmmc_card_t;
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
    puts("Hardware migration, startup isolation, live UPS gate, load and PWM simulation passed");
}
void rb_notice(const char *message) { assert(*message); }
void rb27_toggle_wan(void) { assert(false); }
int rb27_toggle_vpn(void) { return ESP_FAIL; }
int router_request(bool restart) { return ESP_FAIL; }
bool rb_internet_ready(void) { return false; }
const char *router_active_label(void) { return "off"; }
