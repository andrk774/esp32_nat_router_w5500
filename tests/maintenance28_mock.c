// Exercise the actual job scheduler across restarts, a lost WAN and storage errors.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nvs.h"
#include "rb27.h"
#define CONFIG_IDF_TARGET_ESP32S3 1
#define CONFIG_ESPTOOLPY_FLASHSIZE_16MB 1
#define CONFIG_SPIRAM_MODE_OCT 1
#define CONFIG_ETH_PHY_SPI_W5500 1
#define CONFIG_ETH_SPI_HOST 1
#define CONFIG_ETH_SPI_MISO_GPIO 12
#define CONFIG_ETH_SPI_MOSI_GPIO 11
#define CONFIG_ETH_SPI_SCLK_GPIO 13
#define CONFIG_ETH_SPI_CS_GPIO 14
#define CONFIG_ETH_SPI_INT_GPIO 10
#define CONFIG_ETH_SPI_RST_GPIO 9
#define ESP_ERR_INVALID_STATE 4
#define NVS_READONLY 0
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_SPIRAM 2
#define heap_caps_malloc(n,flags) malloc(n)
#define heap_caps_check_integrity_all(x) true
#define esp_flash_get_size(f,ptr) (*(ptr)=16777216,ESP_OK)
#define esp_psram_get_size() 8388608
typedef struct {unsigned revision;} esp_chip_info_t;
typedef struct {unsigned size;} esp_partition_t;
typedef void *httpd_handle_t;
static const esp_partition_t dest={4194304};
static const struct {char version[16];} app={"2.8.0-rc1"};
#define esp_app_get_description() (&app)
#define esp_chip_info(ptr) ((ptr)->revision=1)
#define esp_ota_get_next_update_partition(x) (&dest)

static time_t wall=1797638400;
static int64_t monotonic;
static bool fail_erase, online, restarting, trial, trial_supported=true;
static unsigned attempts;
static void (*work)(void*);
static uint8_t storage[128];
static size_t stored;
#define time(ptr) wall
#define esp_timer_get_time() monotonic
static int httpd_queue_work(void *h,void (*fn)(void*),void *arg) {
    assert(h && !work && !arg);
    work=fn;
    return ESP_OK;
}
int nvs_open(const char *ns,int mode,int *h) {
    assert(!strcmp(ns,"rb_window"));
    *h=1;
    return ESP_OK;
}
void nvs_close(int h) {}
int nvs_commit(int h) {return ESP_OK;}
int nvs_erase_key(int h,const char *key) {
    if (fail_erase) return ESP_FAIL;
    if (!stored) return ESP_ERR_NVS_NOT_FOUND;
    stored=0;
    return ESP_OK;
}
static int nvs_set_blob(int h,const char *key,const void *data,size_t n) {
    assert(n<=sizeof(storage) && !strcmp(key,"job"));
    memcpy(storage,data,n);
    stored=n;
    return ESP_OK;
}
static int nvs_get_blob(int h,const char *key,void *out,size_t *n) {
    if (!stored) return ESP_ERR_NVS_NOT_FOUND;
    assert(stored<=*n && !strcmp(key,"job"));
    memcpy(out,storage,stored);
    *n=stored;
    return ESP_OK;
}
bool rb27_safe_mode(void) {return false;}
bool rb28_mutation_paused(void) {return restarting;}
bool rb_trial_pending(void) {return trial;}
bool router_guest_active(void) {return false;}
bool rb27_outbound_allowed(void) {return true;}
bool rb_internet_ready(void) {return online;}
bool is_web_password_set(void) {return true;}
bool rb28_update_permitted(bool plain) {return plain && trial_supported;}
bool rb27_load_record(const char *key,void *data,size_t n) {return false;}
int rb27_save_record(const char *key,const void *data,size_t n) {return ESP_FAIL;}
bool recovery_has_ota_backup(void) {return false;}
int recovery_migrate_ota(void) {abort();}
bool recovery_has_version(unsigned i) {return false;}
int recovery_version(unsigned i,bool load) {return ESP_FAIL;}
void rb27_request_reboot(void) {abort();}
void rb27_record_notice(const char *msg) {abort();}
int rb27_update_action(const char *op,const cJSON *body,cJSON *out) {
    assert(!stored && !strcmp(op,"install") && online && !restarting);
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(body,"tag")),"v2.8.0"));
    assert(cJSON_IsTrue(cJSON_GetObjectItem(body,"scheduled")));
    assert(cJSON_IsTrue(cJSON_GetObjectItem(body,"allowUnsigned")));
    attempts++;
    return ESP_FAIL; // no implicit retry
}
#include "../main/rb27_maintenance.c"
static void pump(void) {
    monotonic+=31000000;
    rb28_maintenance_tick();
    if (work) {
        void (*fn)(void*)=work;
        work=NULL;
        fn(NULL);
    }
}
int main(void) {
    setenv("TZ","UTC0",1);
    tzset();
    rb27_maintenance_init();
    rb28_set_server(storage);
    cJSON *in=cJSON_Parse("{\"tag\":\"v2.8.0\",\"hour\":3,\"allowUnsigned\":true,\"confirmed\":true}");
    assert(in);
    trial_supported=false;
    assert(rb27_maintenance_action("schedule",in,NULL)!=ESP_OK && !stored);
    trial_supported=true;
    assert(rb27_maintenance_action("schedule",in,NULL)==ESP_OK && pending && stored);
    time_t due=plan.due;
    pending=false;
    plan=(ticket_t){0};
    rb27_maintenance_init();
    assert(pending && due==plan.due && due>wall);
    wall=due;
    pump(); // WAN down
    online=true;
    trial=true;
    pump();
    trial=false;
    restarting=true;
    pump();
    restarting=false;
    fail_erase=true;
    pump();
    assert(!attempts && pending && stored);
    fail_erase=false;
    pump();
    assert(attempts==1 && !pending && !stored && !strcmp(last,"failed"));
    rb27_maintenance_init();
    pump();
    assert(attempts==1 && !pending);
    assert(rb27_maintenance_action("schedule",in,NULL)==ESP_OK);
    wall=plan.due+3600;
    pump();
    assert(attempts==1 && !pending && !stored && !strcmp(last,"missed"));
    assert(rb27_maintenance_action("schedule",in,NULL)==ESP_OK);
    assert(rb27_maintenance_action("cancel",NULL,NULL)==ESP_OK && !pending && !stored);
    cJSON_Delete(in);
    puts("Night update persistence, restart, offline, missed window and single attempt passed");
}
