// Exercise the real firmware callbacks and status JSON on synthetic inputs.
#include <assert.h>
#include <setjmp.h>
#include <string.h>
#include "rb27.h"
#include "rb27_sensors_core.h"
#include "rb27_sensors.h"

static sensor_cfg_t saved;
static int64_t ms;
static uint64_t reserved;
static bool trial, psram;
static int outputs, drivers, tasks, notifications, writes;
static const char *sentence;
static jmp_buf stop;
static void (*worker)(void *);
static void *worker_arg;

#define ESP_ERR_INVALID_STATE 4
#define esp_timer_get_time() (ms * 1000)
#define esp_psram_is_initialized() psram
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
#define pdMS_TO_TICKS(n) (n)
#define pdPASS 1
#define xTaskCreate(fn,name,size,arg,pri,handle) (worker=fn,worker_arg=arg,tasks++,pdPASS)
static void vTaskDelay(int ticks)
{
    ms += ticks;
    if (ms > 450) longjmp(stop,1);
}

typedef struct { int mode, pull_up_en; uint64_t pin_bit_mask; } gpio_config_t;
#define esp_rom_delay_us(x) ((void)(x))
static int gpio_set_level(int pin,int x) { assert(pin==DS_PIN); return ESP_OK; }
enum { GPIO_MODE_INPUT_OUTPUT_OD=2, GPIO_MODE_INPUT=1, GPIO_PULLUP_ENABLE=1 };
static int gpio_config(const gpio_config_t *g)
{
    if (g->pin_bit_mask==SENSOR_DS) assert(g->mode==GPIO_MODE_INPUT_OUTPUT_OD);
    else assert(g->mode == GPIO_MODE_INPUT && g->pull_up_en && (g->pin_bit_mask == SENSOR_CASE || g->pin_bit_mask == SENSOR_LEAK));
    drivers++;
    return ESP_OK;
}
static bool wet = true;
#define gpio_get_level(pin) ((pin)==CASE_PIN || ((pin)==LEAK_PIN && !wet))
typedef int uart_port_t;
typedef struct { int baud_rate, data_bits, parity, stop_bits, flow_ctrl, source_clk; } uart_config_t;
enum { UART_NUM_1=1, UART_NUM_2=2, UART_PIN_NO_CHANGE=-1, UART_DATA_8_BITS=8,
       UART_PARITY_DISABLE=0, UART_STOP_BITS_1=1, UART_HW_FLOWCTRL_DISABLE=0,
       UART_SCLK_DEFAULT=0, UART_MODE_RS485_HALF_DUPLEX=2 };
#define uart_is_driver_installed(p) false
#define uart_driver_install(p,size,tx,q,queue,flags) (++drivers,ESP_OK)
#define uart_driver_delete(p) (--drivers)
#define uart_param_config(p,c) ((c)->baud_rate == 9600 ? ESP_OK : ESP_FAIL)
#define uart_set_mode(p,m) ((p)==2 && (m)==2 ? ESP_OK : ESP_FAIL)
#define uart_flush_input(p) ESP_OK
static int uart_set_pin(int port,int tx,int rx,int rts,int cts)
{
    assert(cts == -1);
    assert(port == 1 ? tx == -1 && rx == GNSS_RX && rts == -1 :
           port == 2 && tx == RS_TX && rx == RS_RX && rts == RS_DE);
    return ESP_OK;
}
static int uart_read_bytes(int port, uint8_t *data, int size, int delay)
{
    assert(delay == 0);
    if (port == 2) {
        const uint8_t reply[] = {1,3,2,0,42,0x39,0x9b};
        assert(size >= 7);
        memcpy(data,reply,7);
        return 7;
    }
    if (saved.pms) {
        uint8_t frame[32]={0x42,0x4d,0,28,0,7,0,15,0,30,0,10,0,22,1,2};
        int sum=0;
        for(int i=0;i<30;i++) sum+=frame[i];
        frame[30]=sum>>8;
        frame[31]=sum;
        assert(size>=32);
        memcpy(data,frame,32);
        return 32;
    }
    if (!sentence || !*sentence) return 0;
    int n = strlen(sentence) > 17 ? 17 : (int)strlen(sentence);
    assert(size >= n);
    memcpy(data,sentence,n);
    sentence += n;
    return n;
}
static int uart_write_bytes(int port, const uint8_t *p, int n)
{
    assert(!trial && port == 2 && n == 8 && !memcmp(p,(uint8_t[]){1,3,0,0,0,1,0x84,10},8));
    writes++;
    return n;
}

typedef struct { const uint8_t *src_addr; } esp_now_recv_info_t;
static void (*receive_now)(const esp_now_recv_info_t *, const uint8_t *, int);
#define esp_now_init() (++drivers,ESP_OK)
#define esp_now_register_recv_cb(fn) (receive_now=fn,ESP_OK)
#define esp_now_deinit() (--drivers)
enum { BLE_GAP_EVENT_DISC_COMPLETE, BLE_GAP_EVENT_DISC, BLE_HS_FOREVER=0xffff };
struct ble_gap_event {
    int type;
    struct { struct { uint8_t val[6]; } addr; const uint8_t *data; int length_data; } disc;
};
struct ble_gap_disc_params { int passive, itvl, window; };
static int (*receive_ble)(struct ble_gap_event *, void *);
static struct { void (*sync_cb)(void); void (*reset_cb)(int); } ble_hs_cfg;
#define nimble_port_init() (++drivers,ESP_OK)
#define nimble_port_freertos_init(fn) ((void)(fn),ble_hs_cfg.sync_cb())
#define nimble_port_run() ((void)0)
#define nimble_port_freertos_deinit() ((void)0)
#define ble_hs_id_infer_auto(p,a) (*(a)=0)
static int ble_gap_disc(uint8_t addr, int duration, struct ble_gap_disc_params *opts,
                        int (*cb)(struct ble_gap_event *, void *), void *arg)
{
    assert(opts->passive && opts->window < opts->itvl && duration == BLE_HS_FOREVER);
    receive_ble = cb;
    return 0;
}

bool rb27_load_record(const char *key, void *to, size_t size)
{
    assert(!strcmp(key,"x27_sensors"));
    if (size != (saved.version==3 ? sizeof(saved) : SENSOR_V2_SIZE) || !saved.version) return false;
    memcpy(to,&saved,size);
    return true;
}
bool rb28_record_absent(const char *key) { return true; }
esp_err_t rb27_save_record(const char *key, const void *from, size_t size)
{
    assert(!strcmp(key,"x27_sensors") && size == sizeof(saved));
    memcpy(&saved,from,size);
    outputs++;
    return ESP_OK;
}
bool rb29_accessory_busy(uint64_t mask) { return (mask & reserved) != 0; }
bool rb_trial_pending(void) { return trial; }
void rb_notice(const char *message) { assert(*message); notifications++; }
#include "../main/rb27_sensors.c"

#define FIELD(key) cJSON_GetObjectItemCaseSensitive(status,key)
int main(void)
{
    rb27_sensors_init();
    assert(!drivers && !tasks && !rb29_sensor_pins());
    cJSON *in = cJSON_Parse("{\"gps\":true,\"shareGps\":true,\"contact\":true,\"rtu\":true,"
        "\"slave\":1,\"reg\":0,\"function\":3,\"espMac\":\"02:10:E0:44:55:66\","
        "\"bleMac\":\"C1:11:22:33:44:55\"}");
    cJSON *status = cJSON_CreateObject();
    assert(in && status);
    assert(rb27_sensors_action("save",in,status) == ESP_ERR_NOT_SUPPORTED && !outputs);
    psram = true;
    reserved = HW_TFT;
    assert(rb27_sensors_action("save",in,status) == ESP_ERR_INVALID_STATE && !outputs);
    reserved = 0;
    assert(rb27_sensors_action("save",in,status) == ESP_OK && outputs == 1);
    cJSON_Delete(in);
    cJSON_Delete(status);

    assert(saved.version == 3 && !saved.leak);
    saved.version=2;
    saved.leak = 1;
    reserved = HW_BUTTONS;
    rb27_sensors_init();
    assert(!drivers && !tasks && rb29_sensor_pins() == (SENSOR_LEAK|SENSOR_CASE|SENSOR_GPS|SENSOR_RTU));
    reserved = 0;
    trial = true;
    rb27_sensors_init();
    assert(drivers == 6 && tasks == 1 && !writes);
    ms = 1;
    sentence = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n";
    if (!setjmp(stop)) worker(worker_arg);
    assert(notifications == 2 && !writes);
    status = cJSON_CreateObject();
    rb27_sensors_status(status);
    assert(cJSON_IsTrue(FIELD("wet")) && cJSON_IsTrue(FIELD("leakReady")));
    assert(!FIELD("lat") && !FIELD("rtuValue") && cJSON_IsTrue(FIELD("caseOpen")));
    cJSON_Delete(status);
    trial = false;
    poll_rtu(&wired,ms);
    assert(writes == 1);
    ms += 301;
    poll_rtu(&wired,ms);

    const uint8_t ad[] = {8,0x16,0xd2,0xfc,0x40,1,99,0x2e,45};
    esp_now_recv_info_t sender = {.src_addr=saved.ble};
    struct ble_gap_event adv = {.type=BLE_GAP_EVENT_DISC, .disc={.data=ad,.length_data=sizeof ad}};
    receive_now(&sender,ad,sizeof ad);
    receive_ble(&adv,NULL);
    status = cJSON_CreateObject();
    rb27_sensors_status(status);
    assert(!FIELD("espBatteryPct") && !FIELD("bleHumidityPct"));
    assert(FIELD("rtuValue")->valueint == 42 && FIELD("speedKmh")->valueint == 41);
    assert(FIELD("lat")->valueint == 48 && FIELD("lon")->valueint == 11);
    cJSON_Delete(status);
    sender.src_addr = saved.esp;
    for (int i=0;i<6;i++) adv.disc.addr.val[5-i] = saved.ble[i];
    receive_now(&sender,ad,sizeof ad);
    receive_ble(&adv,NULL);
    status = cJSON_CreateObject();
    rb27_sensors_status(status);
    assert(FIELD("espBatteryPct")->valueint == 99 && FIELD("bleHumidityPct")->valueint == 45);
    cJSON_Delete(status);

    ms += 180001;
    status = cJSON_CreateObject();
    rb27_sensors_status(status);
    assert(!FIELD("espBatteryPct") && !FIELD("bleHumidityPct") && !FIELD("caseOpen") && !FIELD("wet") &&
           !FIELD("lat") && !FIELD("lon") && !FIELD("speedKmh") && !FIELD("rtuValue"));
    cJSON_Delete(status);
    cfg = sensor_defaults();
    cfg.version = 1;
    assert(sensor_valid(&cfg));
    cfg.leak = 1;
    assert(!sensor_valid(&cfg));
    in = cJSON_Parse("{\"gps\":false,\"shareGps\":false,\"contact\":false,\"rtu\":false,"
        "\"slave\":1,\"reg\":0,\"function\":3,\"espMac\":\"\",\"bleMac\":\"\",\"leak\":true}");
    status = cJSON_CreateObject();
    reserved = HW_RELAYS;
    assert(rb27_sensors_action("save",in,status) == ESP_ERR_INVALID_STATE);
    reserved = 0;
    assert(rb27_sensors_action("save",in,status) == ESP_OK && saved.leak);
    cJSON_ReplaceItemInObject(in,"leak",cJSON_CreateString("1"));
    assert(rb27_sensors_action("save",in,status) == ESP_ERR_INVALID_ARG);
    cJSON_Delete(in);
    cJSON_Delete(status);
    cfg=sensor_defaults();
    status=cJSON_CreateObject();
    rb27_sensors_status(status);
    cJSON_ReplaceItemInObject(status,"pms",cJSON_CreateTrue());
    cJSON_ReplaceItemInObject(status,"ds",cJSON_CreateTrue());
    cJSON_ReplaceItemInObject(status,"gps",cJSON_CreateTrue());
    assert(rb27_sensors_action("save",status,status)==ESP_ERR_INVALID_ARG);
    cJSON_ReplaceItemInObject(status,"gps",cJSON_CreateFalse());
    reserved=HW_POWER;
    assert(rb27_sensors_action("save",status,status)==ESP_ERR_INVALID_STATE);
    reserved=0;
    assert(rb27_sensors_action("save",status,status)==ESP_OK);
    cJSON_Delete(status);
    rb27_sensors_init();
    assert(pms_ready && ds_ready && !gps_ready && !rtu_ready);
    for(int i=0;i<30;i++) {
        poll_pm(&wired,ms);
        assert(!wired.pm_ms);
        ms+=1000;
    }
    poll_pm(&wired,ms);
    assert(wired.pm_ms==ms);
    wired.ds=(ds_group_t){.stamp=ms,.count=2,.raw={16,-20}};
    status=cJSON_CreateObject();
    rb27_sensors_status(status);
    assert(FIELD("pm25")->valueint==22 && cJSON_GetArraySize(FIELD("probes"))==2);
    assert(cJSON_GetObjectItem(cJSON_GetArrayItem(FIELD("probes"),1),"c")->valuedouble==-1.25);
    cJSON_DeleteItemFromObject(status,"ds");
    assert(rb27_sensors_action("save",status,status)==ESP_ERR_INVALID_ARG);
    cJSON_DeleteItemFromObject(status,"pms");
    assert(rb27_sensors_action("save",status,status)==ESP_OK && saved.ds && saved.pms);
    cJSON_Delete(status);
    ms+=10001;
    status=cJSON_CreateObject();
    rb27_sensors_status(status);
    assert(!FIELD("pm25") && !FIELD("probes"));
    cJSON_Delete(status);
    puts("Sensor driver simulation passed");
}
