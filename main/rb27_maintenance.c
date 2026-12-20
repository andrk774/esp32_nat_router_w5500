#include <stdatomic.h>
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "esp_ota_ops.h"
#include "nvs.h"
#include "rb27.h"
#include "rb27_update.h"
#include "rb27_network.h"
// Only this wiring may publish or accept the layout markers in rb28_maintenance.h.
#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_ESPTOOLPY_FLASHSIZE_16MB || !CONFIG_SPIRAM_MODE_OCT || \
    !CONFIG_ETH_PHY_SPI_W5500 || CONFIG_ETH_SPI_HOST != 1 || CONFIG_ETH_SPI_MISO_GPIO != 12 || \
    CONFIG_ETH_SPI_MOSI_GPIO != 11 || CONFIG_ETH_SPI_SCLK_GPIO != 13 || CONFIG_ETH_SPI_CS_GPIO != 14 || \
    CONFIG_ETH_SPI_INT_GPIO != 10 || CONFIG_ETH_SPI_RST_GPIO != 9
#error "Universal OTA layout 1 requires S3 16MB, octal PSRAM and the Waveshare W5500 SPI2 pin map"
#endif
#include "rb28_maintenance.h"
#include "recovery.h"
#include "web_password.h"
#include "router_control.h"

typedef struct {
    uint8_t version,day,testing,board;
} preferences_t;
// Reuse the OTA ticket. The first reserved byte was zero on 2.8.
// Only approved numeric changes are stored, never passwords or raw copies.
enum { OTA_JOB=0, SETTINGS_JOB=1 };
typedef struct {
    int64_t due;
    union {
        char tag[32];
        recovery_patch_t patch;
    };
    uint8_t plain, kind;
    uint8_t reserved[6];
} ticket_t;
_Static_assert(sizeof(ticket_t)==48, "Preserve the 2.8 OTA job layout");

static preferences_t options={.version=1,.day=1};
static ticket_t plan;  // only touched before startup and on the HTTP task
static atomic_bool pending, queued, migrate;
static _Atomic(httpd_handle_t) server;
static unsigned silicon;
static uint32_t flash;
static size_t psram;
static bool internal_ok, external_ok, heap_ok, partition_ok;
static int64_t checked;
static const char *last="idle";

unsigned rb28_billing_day(void) { return options.day; }
bool rb28_testing(void) { return options.testing!=0; }
void rb28_set_server(void *h) { atomic_store(&server,h); }
bool rb28_image_allowed(const uint8_t *data,size_t length)
{
    return flash>=16u*1024*1024 && psram>=8u*1024*1024 && partition_ok &&
           rb28_layout_ok(data,length,options.board,silicon);
}

static bool probe_memory(size_t bytes,uint32_t caps)
{
    uint32_t *p=heap_caps_malloc(bytes,caps|MALLOC_CAP_8BIT);
    bool ok=rb28_pattern(p,bytes/sizeof(*p));
    free(p);
    return ok;
}

static void selftest(void)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    silicon=chip.revision;
    psram=esp_psram_get_size();
    if (esp_flash_get_size(NULL,&flash)!=ESP_OK) flash=0;
    const esp_partition_t *next=esp_ota_get_next_update_partition(NULL);
    partition_ok=next && next->size==RB_IMAGE_MAX;
    internal_ok=probe_memory(4096,MALLOC_CAP_INTERNAL);
    external_ok=probe_memory(65536,MALLOC_CAP_SPIRAM);
    heap_ok=heap_caps_check_integrity_all(false);
    checked=esp_timer_get_time();
}

static bool valid_plan(const ticket_t *p)
{
    if (p->due<1704067200 || p->due>=4102444800LL) return false;
    if (p->kind==SETTINGS_JOB) return !p->plain && recovery_patch_valid(&p->patch);
    return p->kind==OTA_JOB && p->plain<=1 && memchr(p->tag,0,sizeof(p->tag)) &&
           rb_new_tag(p->tag,esp_app_get_description()->version) &&
           (options.testing || !strstr(p->tag,"-rc"));
}

static esp_err_t write_plan(const ticket_t *p)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open("rb_window",NVS_READWRITE,&h);
    if (err!=ESP_OK) return err;
    err=p ? nvs_set_blob(h,"job",p,sizeof(*p)) : nvs_erase_key(h,"job");
    if (!p && err==ESP_ERR_NVS_NOT_FOUND) err=ESP_OK;
    if (err==ESP_OK) err=nvs_commit(h);
    nvs_close(h);
    if (err==ESP_OK) {
        plan=p ? *p : (ticket_t){0};
        pending=p!=NULL;
    }
    return err;
}

void rb28_reset_plan(void) { write_plan(NULL); }

void rb27_maintenance_init(void)
{
    preferences_t saved;
    if (rb27_load_record("x27_maint",&saved,sizeof(saved)) && saved.version==1 &&
        saved.day && saved.day<=31 && saved.testing<=1 && saved.board<3) options=saved;
    selftest();
    migrate=recovery_has_ota_backup();
    nvs_handle_t h;
    if (nvs_open("rb_window",NVS_READONLY,&h)==ESP_OK) {
        size_t n=sizeof(plan);
        bool loaded=nvs_get_blob(h,"job",&plan,&n)==ESP_OK && n==sizeof(plan);
        nvs_close(h);
        if (loaded && valid_plan(&plan)) pending=true;
        else if (loaded) write_plan(NULL);
    }
}

// Queue on the HTTP task to use the same serialization as the manual updater.
// Consume the ticket before the download. Errors and reboots cannot cause a loop.
static void start_window(void *unused)
{
    queued=false;
    time_t now=time(NULL);
    if (rb28_mutation_paused() || rb_trial_pending() || rb27_safe_mode()) return;
    if (atomic_exchange(&migrate,false) && recovery_migrate_ota()!=ESP_OK)
        rb27_record_notice("OTA backup migration failed");
    if (!pending || now<plan.due || router_guest_active() || !is_web_password_set()) return;
    if (plan.kind==SETTINGS_JOB) {
        if (!rb29_time_synced()) return;
        ticket_t saved=plan;
        if (write_plan(NULL)!=ESP_OK) return;
        if (now>=saved.due+300) {
            last="settingsMissed";
            rb27_record_notice("Settings window missed");
        } else if (recovery_apply_patch(&saved.patch)==ESP_OK) {
            last="settingsStarted";
            rb27_reboot_after_update();
        } else {
            last="settingsFailed";
            rb27_record_notice("Scheduled settings failed or changed");
        }
        return;
    }
    if (now>=plan.due+3600) {
        if (write_plan(NULL)==ESP_OK) last="missed";
        return;
    }
    if (!rb27_outbound_allowed() || !rb_internet_ready() || !rb28_update_permitted(plan.plain) ||
        !rb30_ota_power_ok()) return;
    cJSON *body=cJSON_CreateObject(), *result=cJSON_CreateObject();
    if (body && result && cJSON_AddBoolToObject(body,"scheduled",true) &&
        cJSON_AddStringToObject(body,"tag",plan.tag) &&
        cJSON_AddBoolToObject(body,"allowUnsigned",plan.plain) && write_plan(NULL)==ESP_OK) {
        last=rb27_update_action("install",body,result)==ESP_OK ? "started" : "failed";
    }
    cJSON_Delete(body);
    cJSON_Delete(result);
}

void rb28_maintenance_tick(void)
{
    static int64_t next_check;
    int64_t now=esp_timer_get_time();
    httpd_handle_t h=atomic_load(&server);
    if (!h || (!pending && !migrate) || now<next_check || rb_trial_pending() || rb27_safe_mode()) return;
    next_check=now+30000000;
    if (!atomic_exchange(&queued,true) && httpd_queue_work(h,start_window,NULL)!=ESP_OK) queued=false;
}

void rb27_maintenance_status(cJSON *out)
{
    cJSON_AddNumberToObject(out,"day",options.day);
    cJSON_AddNumberToObject(out,"board",options.board);
    cJSON_AddBoolToObject(out,"testing",options.testing);
    cJSON_AddNumberToObject(out,"chip",silicon);
    cJSON_AddNumberToObject(out,"flash",flash);
    cJSON_AddNumberToObject(out,"psram",psram);
    cJSON_AddBoolToObject(out,"heap",heap_ok);
    cJSON_AddBoolToObject(out,"internal",internal_ok);
    cJSON_AddBoolToObject(out,"external",external_ok);
    cJSON_AddBoolToObject(out,"slot",partition_ok);
    cJSON_AddNumberToObject(out,"age",(esp_timer_get_time()-checked)/1000000);
    cJSON_AddStringToObject(out,"last",last);
    cJSON_AddStringToObject(out,"policy",rb28_update_permitted(false)?"signed":rb28_update_permitted(true)?"open":"blocked");
    cJSON_AddBoolToObject(out,"settingsClock",rb29_time_synced());
    if (pending && plan.kind==SETTINGS_JOB) {
        cJSON_AddNumberToObject(out,"settingsDue",plan.due);
        recovery_patch_rows(&plan.patch,cJSON_AddArrayToObject(out,"settingsRows"));
    } else if (pending) {
        cJSON_AddNumberToObject(out,"due",plan.due);
        cJSON_AddStringToObject(out,"tag",plan.tag);
    }
    cJSON *copies=cJSON_AddArrayToObject(out,"copies");
    if (copies) for (unsigned i=0;i<3;i++) cJSON_AddItemToArray(copies,cJSON_CreateBool(recovery_has_version(i)));
}

static int integer(const cJSON *in,const char *name,int max)
{
    const cJSON *i=cJSON_GetObjectItemCaseSensitive(in,name);
    return cJSON_IsNumber(i) && i->valueint==i->valuedouble && i->valueint>=0 && i->valueint<=max ? i->valueint : -1;
}

static esp_err_t change_settings(const cJSON *in,cJSON *out,bool preview,bool schedule)
{
    int slot=integer(in,"slot",RECOVERY_LIVE);
    const cJSON *fields=cJSON_GetObjectItemCaseSensitive(in,"fields");
    if (slot<0 || !fields) return ESP_ERR_INVALID_ARG;
    if (!preview && (pending || rb27_safe_mode())) return ESP_ERR_INVALID_STATE;
    ticket_t job={.kind=SETTINGS_JOB};
    esp_err_t err=recovery_prepare(RECOVERY_LIVE,slot,fields,out,&job.patch);
    if (err!=ESP_OK || preview) return err;
    const cJSON *revision=cJSON_GetObjectItemCaseSensitive(in,"revision");
    if (!cJSON_IsNumber(revision) || !recovery_patch_valid(&job.patch) ||
        revision->valuedouble!=cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(out,"revision"))) {
        cJSON_AddStringToObject(out,"error","Проверьте изменения ещё раз / Preview changes again");
        return ESP_ERR_INVALID_STATE;
    }
    if (schedule) {
        const cJSON *at=cJSON_GetObjectItemCaseSensitive(in,"at");
        time_t now=time(NULL);
        if (!rb29_time_synced()) return ESP_ERR_INVALID_STATE;
        if (!cJSON_IsNumber(at) || !(at->valuedouble>=now+60 && at->valuedouble<=now+30*86400))
            return ESP_ERR_INVALID_ARG;
        job.due=(int64_t)at->valuedouble;
        if (job.due!=at->valuedouble || !valid_plan(&job)) return ESP_ERR_INVALID_ARG;
        return write_plan(&job);
    }
    err=recovery_apply_patch(&job.patch);
    if (err==ESP_OK) rb27_request_reboot();
    return err;
}

esp_err_t rb27_maintenance_action(const char *op,const cJSON *in,cJSON *out)
{
    if (!strcmp(op,"check")) { selftest(); return ESP_OK; }
    bool cancel_settings=!strcmp(op,"cancelSettings");
    if (!strcmp(op,"cancel") || cancel_settings) {
        if (pending && (plan.kind==SETTINGS_JOB)!=cancel_settings)
            return ESP_ERR_INVALID_STATE;
        return write_plan(NULL);
    }
    if (!strcmp(op,"rehearse")) {
        unsigned count;
        esp_err_t result=recovery_rehearse(integer(in,"slot",2),&count);
        if (result==ESP_OK) cJSON_AddNumberToObject(out,"restored",count);
        return result;
    }
    if (!strcmp(op,"compare")) {
        recovery_patch_t unused;
        return recovery_prepare(integer(in,"from",RECOVERY_LIVE),integer(in,"slot",2),NULL,out,&unused);
    }
    if (!strcmp(op,"preview")) return change_settings(in,out,true,false);
    if (!strcmp(op,"settings")) {
        int board=integer(in,"board",2), day=integer(in,"day",31);
        const cJSON *testing=cJSON_GetObjectItemCaseSensitive(in,"testing");
        if (board<0 || day<1 || !cJSON_IsBool(testing)) return ESP_ERR_INVALID_ARG;
        if (pending) return ESP_ERR_INVALID_STATE;
        preferences_t next={1,day,cJSON_IsTrue(testing),board};
        return rb27_save_record("x27_maint",&next,sizeof(next));
    }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirmed"))) return ESP_ERR_INVALID_ARG;
    if (!strcmp(op,"applySettings")) return change_settings(in,out,false,false);
    if (!strcmp(op,"scheduleSettings")) return change_settings(in,out,false,true);
    if (!strcmp(op,"schedule")) {
        const char *tag=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"tag"));
        const cJSON *plain=cJSON_GetObjectItemCaseSensitive(in,"allowUnsigned");
        ticket_t next={.due=rb28_next_window(time(NULL),integer(in,"hour",5)),.plain=cJSON_IsTrue(plain)};
        if (!tag || strlen(tag)>=sizeof(next.tag) || !cJSON_IsBool(plain)) return ESP_ERR_INVALID_ARG;
        strcpy(next.tag,tag);
        if (rb27_safe_mode() || pending || !valid_plan(&next) || !rb28_update_permitted(next.plain)) return ESP_ERR_INVALID_STATE;
        return write_plan(&next);
    }
    bool load=!strcmp(op,"restore");
    if (load || !strcmp(op,"snapshot")) {
        int slot=integer(in,"slot",2);
        if (slot<0) return ESP_ERR_INVALID_ARG;
        if (load && pending) return ESP_ERR_INVALID_STATE;
        esp_err_t err=recovery_version(slot,load);
        if (load && err==ESP_OK) rb27_request_reboot();
        return err;
    }
    return ESP_ERR_INVALID_ARG;
}
