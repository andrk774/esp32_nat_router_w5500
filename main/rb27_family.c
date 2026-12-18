#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "rb27.h"
#include "rb27_family.h"
#include "dns_filter_core.h"
#include "router_config.h"
#include "router_control.h"
#include "wifi_config.h"

#define FAMILY_KEY "x27_family"
#define USAGE_KEY "x27_minutes"
#define VOUCHER_NS "rb_vouchers"
enum { PROFILES=8, MEMBERS=8, VOUCHERS=8, SAMPLES=20, LOGO_HEX=400 };
typedef struct {
    uint32_t serial, up, down, daily;
    uint16_t minutes, start, end, from, until;
    uint8_t child, days, categories, arrivals, notify, count;
    uint8_t mac[MEMBERS][6];
    char name[33];
} profile29_t;
typedef struct {
    uint32_t version, portal;
    char logo[LOGO_HEX+1]; // 40 x 40 one-bit logo. No markup or external URLs.
    profile29_t profile[PROFILES];
} family29_t;
typedef struct {
    uint64_t bytes;
    uint32_t serial,date;
    uint16_t used,bonus;
} usage29_t;
typedef struct {
    uint64_t minute_end;
    policy_bucket_t rate[2];
    uint32_t alerted[MEMBERS];
} runtime29_t;
typedef struct {
    uint8_t mac[6],count,next;
    int8_t samples[SAMPLES];
    uint32_t seen;
} signal29_t;
typedef struct {
    uint32_t serial;
    uint16_t minutes;
    uint8_t hash[32];
} voucher29_t;

_Static_assert(sizeof(family29_t)<1536,"family NVS budget");
static family29_t family;
static usage29_t usage[PROFILES];
static runtime29_t runtime[PROFILES];
static signal29_t signals[8];
static uint8_t dns_owner[256]; // zero = no ingress record, 1..8 = group, 9 = unrestricted
static policy_time_t clock29;
static uint32_t next_sample;
static bool bad_config,bad_usage,active,dirty,urgent,save_error;
static StaticSemaphore_t lock_storage;
static SemaphoreHandle_t usage_lock;
static struct {
    uint8_t joined[6];
    struct { uint8_t mac[6]; uint32_t deadline; } grants[VOUCHERS];
    uint32_t peer,attempt_start,failed;
} portal;

static uint32_t seconds29(void){return esp_timer_get_time()/1000000;}

static int lookup(const family29_t *config,const uint8_t mac[6],unsigned *member)
{
    for (unsigned i=0;i<PROFILES;i++) {
        const profile29_t *p=&config->profile[i];
        for (unsigned j=0;j<p->count;j++) if (!memcmp(p->mac[j],mac,6)) {
            if (member) *member=j;
            return i;
        }
    }
    return -1;
}

static bool valid_logo(const char *s)
{
    return s && (!*s || (strnlen(s,LOGO_HEX+1)==LOGO_HEX &&
        strspn(s,"0123456789abcdef")==LOGO_HEX));
}

static bool valid_family(const family29_t *c)
{
    if (c->version!=1 || !valid_logo(c->logo)) return false;
    for (int i=0;i<PROFILES;i++) {
        const profile29_t *p=&c->profile[i];
        if (p->count>MEMBERS || (!!p->count != !!p->serial)) return false;
        if (!p->count) continue;
        if (p->child>1 || p->arrivals>1 || p->notify>p->arrivals || p->days>127 ||
            p->categories>DNS_CATEGORIES || p->start>=1440 || p->end>=1440 ||
            p->from>=1440 || p->until>=1440 || p->minutes>1440 ||
            p->up>POLICY_MAX_RATE || p->down>POLICY_MAX_RATE || p->daily>INT32_MAX ||
            !p->name[0] || !memchr(p->name,0,sizeof(p->name))) return false;
        for (const unsigned char *s=(const unsigned char *)p->name;*s;s++)
            if (*s<32 || *s==127) return false;
    }
    // Check counts of every profile before iterating any untrusted MAC lists.
    for (int i=0;i<PROFILES;i++) {
        const profile29_t *p=&c->profile[i];
        for (unsigned j=0;j<p->count;j++) {
            unsigned member;
            if (!policy_valid_mac(p->mac[j]) || lookup(c,p->mac[j],&member)!=i || member!=j)
                return false;
        }
    }
    return true;
}

void rb27_family_init(void)
{
    if (!usage_lock) usage_lock=xSemaphoreCreateMutexStatic(&lock_storage);
    memset(&family,0,sizeof(family));
    memset(&portal,0,sizeof(portal));
    memset(signals,0,sizeof(signals));
    memset(runtime,0,sizeof(runtime));
    memset(dns_owner,0,sizeof(dns_owner));
    memset(usage,0,sizeof(usage));
    dirty=urgent=save_error=bad_config=bad_usage=active=false;
    next_sample=30;
    clock29=(policy_time_t){0};
    if (rb27_safe_mode()) return; // guest activation is already inhibited in safe mode
    if (!rb27_load_record(FAMILY_KEY,&family,sizeof(family)) || !valid_family(&family)) {
        bad_config=!rb28_record_absent(FAMILY_KEY);
        family=(family29_t){.version=1};
    }
    // Corruption must never silently convert a voucher AP to an open Internet pass.
    active=bad_config || rb29_portal_enabled();
    if (router_guest_active()) return;
    for (unsigned i=0;i<PROFILES;i++) if (family.profile[i].count) active=true;
    if (!active) return;
    if (!rb27_load_record(USAGE_KEY,usage,sizeof(usage))) {
        bad_usage=!rb28_record_absent(USAGE_KEY);
        memset(usage,0,sizeof(usage));
    }
    for (unsigned i=0;i<PROFILES;i++) {
        usage29_t *u=&usage[i];
        if (u->serial!=family.profile[i].serial) *u=(usage29_t){.serial=family.profile[i].serial};
        if (u->used>1440 || u->bonus>1440 || u->bytes>INT32_MAX*POLICY_MIB) bad_usage=true;
    }
}

bool rb29_family_active(void) { return active; }
bool rb29_portal_enabled(void) { return router_guest_active() && (family.portal || bad_config); }
const char *rb29_portal_logo(void) { return rb29_portal_enabled()?family.logo:""; }

static bool guest_allowed(uint32_t sec)
{
    if (!policy_valid_mac(portal.joined)) return false;
    for (int i=0;i<VOUCHERS;i++)
        if (portal.grants[i].deadline>sec && !memcmp(portal.grants[i].mac,portal.joined,6))
            return true;
    return false;
}

static bool permitted(int i,uint64_t now_us,uint16_t bytes)
{
    const profile29_t *p=&family.profile[i];
    const usage29_t *u=&usage[i];
    if ((p->minutes || p->daily) && (bad_usage || !clock29.date || u->date!=clock29.date)) return false;
    if (p->minutes && runtime[i].minute_end<=now_us &&
        (u->used>=1440 || u->used>=p->minutes+u->bonus)) return false;
    if (p->daily && u->bytes>p->daily*POLICY_MIB-bytes) return false;
    policy_rule_t window={.days=p->days,.start=p->start,.end=p->end};
    return policy_in_window(&window,clock29);
}

// Executed with the existing packet spinlock held. No I/O, JSON or allocation.
bool rb29_prepare(rb29_ticket_t *t,const uint8_t mac[6],bool down,uint16_t bytes,uint64_t now_us)
{
    t->index=-1;
    if (bad_config) return false;
    if (router_guest_active())
        return !rb29_portal_enabled() || (guest_allowed(now_us/1000000) &&
               !memcmp(portal.joined,mac,6));
    int i=lookup(&family,mac,NULL);
    if (i<0) return true;
    if (!permitted(i,now_us,bytes)) return false;
    const profile29_t *p=&family.profile[i];
    policy_rule_t window={.days=127,.start=p->from,.end=p->until};
    uint32_t rate=down?p->down:p->up;
    if (clock29.date && !policy_in_window(&window,clock29)) rate=0;
    *t=(rb29_ticket_t){i,down,bytes,now_us,runtime[i].rate[down]};
    return policy_take(&t->bucket,rate,bytes,now_us);
}

void rb29_commit(const rb29_ticket_t *t)
{
    int i=t->index;
    if (i<0) return;
    const profile29_t *p=&family.profile[i];
    usage29_t *u=&usage[i];
    runtime[i].rate[t->download]=t->bucket;
    if (p->daily) {
        u->bytes+=t->bytes;
        if (u->bytes+1536>p->daily*POLICY_MIB) urgent=true;
        dirty=true;
    }
    if (p->minutes && runtime[i].minute_end<=t->now_us) {
        runtime[i].minute_end=t->now_us+60000000;
        if (++u->used>=p->minutes+u->bonus) urgent=true;
        dirty=true;
    }
}

// Remember the station that actually sent an AP DNS question or guest HTTP
// packet. Do not trust a client-supplied MAC in a form, query or HTTP header.
bool rb29_local_frame(const uint8_t *f,unsigned len)
{
    if (f[23]!=17 && (f[23]!=6 || !rb29_portal_enabled())) return true;
    unsigned ihl=4*(f[14]&15);
    if (ihl<20 || len<14+ihl+4 || (f[20]&0x3f) || f[21]) return false;
    uint16_t port=dns_read16(f+14+ihl+2);
    bool dns=f[23]==17 && port==53;
    bool web=f[23]==6 && port==80 && rb29_portal_enabled();
    if (!web && !dns) return true;
    if (memcmp(f+26,&my_ap_ip,3) || !f[29] || f[29]==255 ||
        !memcmp(f+26,&my_ap_ip,4) || !policy_valid_mac(f+6)) return false;
    rb29_policy_enter();
    bool ok=true;
    if (router_guest_active()) {
        ok=!memcmp(f+6,portal.joined,6);
        if (ok) memcpy(&portal.peer,f+26,4);
    } else {
        int i=lookup(&family,f+6,NULL);
        dns_owner[f[29]]=i<0?PROFILES+1:i+1;
    }
    rb29_policy_exit();
    return ok;
}

int rb29_family_dns(uint32_t peer)
{
    if (!active) return 0;
    if (bad_config) return RB29_NO_DNS;
    uint64_t now=esp_timer_get_time();
    rb29_policy_enter();
    int result=0;
    if (router_guest_active()) {
        if (!guest_allowed(now/1000000) || peer!=portal.peer) result=RB29_CAPTIVE;
    } else {
        int owner=dns_owner[((unsigned char *)&peer)[3]];
        if (!owner || (owner<=PROFILES && !permitted(owner-1,now,1))) result=RB29_NO_DNS;
        else if (owner<=PROFILES) result=family.profile[owner-1].categories;
    }
    rb29_policy_exit();
    return result;
}

static esp_err_t write29(const char *ns,const char *key,const void *data,size_t size)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open(ns,NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_blob(h,key,data,size);
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    return err;
}

// usage_lock serializes flash writers. While writing, packets continue to
// update RAM and set dirty again. Bonuses become effective only after commit.
static esp_err_t checkpoint(int bonus,bool all)
{
    if (router_guest_active() || !active || bad_usage || bad_config || !usage_lock)
        return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(usage_lock,pdMS_TO_TICKS(100))!=pdTRUE) return ESP_ERR_INVALID_STATE;
    usage29_t snapshot[PROFILES];
    rb29_policy_enter();
    bool save=dirty && (all || urgent);
    if (bonus>=0) save=family.profile[bonus].minutes && clock29.date &&
        usage[bonus].date==clock29.date &&
        (usage[bonus].bonus+family.profile[bonus].minutes+30<=1440);
    if (save) {
        memcpy(snapshot,usage,sizeof(snapshot));
        if (bonus>=0) snapshot[bonus].bonus+=30;
        dirty=urgent=false;
    }
    rb29_policy_exit();
    esp_err_t err=ESP_ERR_INVALID_STATE;
    if (save) {
        // A reset or restore may already have replaced these profiles.
        // Also called from a shutdown hook on the small ESP timer stack.
        family29_t *saved=malloc(sizeof(*saved));
        bool current=saved && rb27_load_record(FAMILY_KEY,saved,sizeof(*saved)) &&
                     !memcmp(saved,&family,sizeof(*saved));
        free(saved);
        if (current) err=write29(PARAM_NAMESPACE,USAGE_KEY,snapshot,sizeof(snapshot));
        rb29_policy_enter();
        if (err==ESP_OK && bonus>=0) usage[bonus].bonus=snapshot[bonus].bonus;
        save_error=err!=ESP_OK;
        if (save_error) dirty=true;
        rb29_policy_exit();
    }
    xSemaphoreGive(usage_lock);
    return err;
}

void rb29_family_checkpoint(void) { checkpoint(-1,true); }

static void sample_signal(uint32_t sec)
{
    if (rb27_mini() || rb27_safe_mode() || rb28_temporary_wifi() || sec<next_sample) return;
    next_sample=sec+30;
    wifi_sta_list_t list;
    if (esp_wifi_ap_get_sta_list(&list)!=ESP_OK) return;
    for (unsigned i=0;i<list.num;i++) {
        const uint8_t *mac=list.sta[i].mac;
        if (!policy_valid_mac(mac) || list.sta[i].rssi>=0) continue;
        rb29_policy_enter();
        signal29_t *s=&signals[0];
        for (int j=0;j<8;j++) {
            if (!memcmp(signals[j].mac,mac,6)) { s=&signals[j]; break; }
            if (signals[j].seen<s->seen) s=&signals[j];
        }
        if (memcmp(s->mac,mac,6)) {
            *s=(signal29_t){0};
            memcpy(s->mac,mac,6);
        }
        s->samples[s->next]=list.sta[i].rssi;
        s->next=(s->next+1)%SAMPLES;
        if (s->count<SAMPLES) ++s->count;
        s->seen=sec;
        rb29_policy_exit();
    }
}

void rb29_family_tick(policy_time_t now,bool all)
{
    if (router_guest_active() || rb27_safe_mode()) return;
    sample_signal(seconds29());
    if (!active || bad_usage || bad_config) return;
    xSemaphoreTake(usage_lock,portMAX_DELAY);
    rb29_policy_enter();
    clock29=now;
    for (int i=0;i<PROFILES;i++) {
        usage29_t *u=&usage[i];
        if (u->serial && u->date<now.date) {
            if (u->bytes || u->used || u->bonus) dirty=urgent=true;
            *u=(usage29_t){.serial=u->serial,.date=now.date};
            runtime[i].minute_end=0;
        }
    }
    rb29_policy_exit();
    xSemaphoreGive(usage_lock);
    checkpoint(-1,all);
}

void rb29_family_event(const uint8_t mac[6],bool joined)
{
    if (!policy_valid_mac(mac) || rb27_safe_mode()) return;
    if (router_guest_active()) {
        rb29_policy_enter();
        if (joined) memcpy(portal.joined,mac,6);
        else if (!memcmp(portal.joined,mac,6)) memset(portal.joined,0,6);
        portal.peer=0;
        rb29_policy_exit();
        return;
    }
    if (!joined || rb27_mini() || rb28_temporary_wifi()) return;
    unsigned member;
    int i=lookup(&family,mac,&member);
    if (i<0 || !family.profile[i].arrivals) return;
    uint32_t sec=seconds29()+1;
    uint32_t *last=&runtime[i].alerted[member];
    if (*last && sec-*last<600) return;
    *last=sec;
    char msg[104];
    snprintf(msg,sizeof(msg),"Wi-Fi + %s · %02X:%02X",family.profile[i].name,mac[4],mac[5]);
    if (family.profile[i].notify) rb_notice(msg);
    else rb27_record_notice(msg);
}

void rb29_vouchers_reset(void)
{
    nvs_handle_t h;
    if (nvs_open(VOUCHER_NS,NVS_READWRITE,&h)==ESP_OK) {
        if (nvs_erase_all(h)==ESP_OK) nvs_commit(h);
        nvs_close(h);
    }
}

// Independent of settings snapshots. Restoring a backup must never revive a
// consumed voucher. Only the HTTP task issues, revokes or consumes passes.
static bool read_passes(voucher29_t rows[VOUCHERS])
{
    nvs_handle_t h;
    size_t n=sizeof(*rows)*VOUCHERS;
    memset(rows,0,n);
    esp_err_t err=nvs_open(VOUCHER_NS,NVS_READONLY,&h);
    if (err==ESP_ERR_NVS_NOT_FOUND) return true;
    if (err!=ESP_OK) return false;
    err=nvs_get_blob(h,"v1",rows,&n);
    nvs_close(h);
    if (err==ESP_ERR_NVS_NOT_FOUND) return true;
    if (err!=ESP_OK || n!=sizeof(*rows)*VOUCHERS) return false;
    for (int i=0;i<VOUCHERS;i++) {
        if (rows[i].serial!=family.portal) rows[i]=(voucher29_t){0};
        if (rows[i].minutes>1440) return false;
    }
    return true;
}

static esp_err_t issue_pass(uint32_t minutes,cJSON *out)
{
    if (!family.portal || bad_config) return ESP_ERR_INVALID_STATE;
    voucher29_t rows[VOUCHERS];
    if (!read_passes(rows)) return ESP_FAIL;
    unsigned i=0;
    while (i<VOUCHERS && rows[i].minutes) i++;
    if (i==VOUCHERS) return ESP_ERR_INVALID_STATE;
    // 16 uniformly random base-32 digits (80 bits). Never store the code.
    static const char alphabet[]="23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    _Static_assert(sizeof(alphabet)==33,"voucher alphabet");
    char code[17]={0};
    esp_fill_random(code,16);
    for (unsigned j=0;j<16;j++) code[j]=alphabet[code[j]&31];
    rows[i].minutes=minutes;
    rows[i].serial=family.portal;
    esp_err_t err=ESP_FAIL;
    if (!mbedtls_sha256((const unsigned char *)code,16,rows[i].hash,0)) {
        err=write29(VOUCHER_NS,"v1",rows,sizeof(rows));
        if (err==ESP_OK && (!cJSON_AddNumberToObject(out,"id",i+1) ||
                             !cJSON_AddStringToObject(out,"code",code))) err=ESP_ERR_NO_MEM;
    }
    mbedtls_platform_zeroize(code,sizeof(code));
    return err;
}

bool rb29_portal_peer(uint32_t ip)
{
    if (!rb29_portal_enabled() || !ip || bad_config) return false;
    rb29_policy_enter();
    bool ok=ip==portal.peer && policy_valid_mac(portal.joined);
    rb29_policy_exit();
    return ok;
}

bool rb29_redeem(const char *code,uint32_t ip)
{
    if (!code || strlen(code)!=16 || !rb29_portal_peer(ip)) return false;
    uint32_t sec=seconds29();
    if (sec-portal.attempt_start>=60) {
        portal.attempt_start=sec;
        portal.failed=0;
    }
    if (portal.failed>=5) return false;
    portal.failed++;
    uint8_t mac[6],hash[32];
    rb29_policy_enter();
    memcpy(mac,portal.joined,6);
    bool busy=guest_allowed(sec);
    rb29_policy_exit();
    if (busy || mbedtls_sha256((const unsigned char *)code,16,hash,0)) return false;
    voucher29_t rows[VOUCHERS];
    if (!read_passes(rows)) return false;
    for (int i=0;i<VOUCHERS;i++) {
        if (!rows[i].minutes || memcmp(rows[i].hash,hash,sizeof(hash))) continue;
        uint32_t deadline=sec+rows[i].minutes*60;
        rows[i]=(voucher29_t){0};
        if (write29(VOUCHER_NS,"v1",rows,sizeof(rows))!=ESP_OK) return false;
        rb29_policy_enter();
        bool ok=ip==portal.peer && !memcmp(portal.joined,mac,6);
        if (ok) {
            // Each voucher occupies its original slot until guest reboot.
            // Reconnecting a station does not invalidate other paid intervals.
            memcpy(portal.grants[i].mac,mac,6);
            portal.grants[i].deadline=deadline;
            portal.failed=0;
        }
        rb29_policy_exit();
        return ok;
    }
    return false;
}

static bool integer29(const cJSON *body,const char *key,uint32_t max,uint32_t *value)
{
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(body,key);
    if (!cJSON_IsNumber(v) || v->valueint!=v->valuedouble || v->valueint<0 ||
        (uint32_t)v->valueint>max) return false;
    *value=v->valueint;
    return true;
}

static bool bool29(const cJSON *body,const char *key,uint8_t *value)
{
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(body,key);
    if (!cJSON_IsBool(v)) return false;
    *value=cJSON_IsTrue(v);
    return true;
}

static bool profile_read(const cJSON *body,profile29_t *p)
{
    const char *name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body,"name"));
    const cJSON *macs=cJSON_GetObjectItemCaseSensitive(body,"macs");
    if (!name || strlen(name)>=sizeof(p->name) || !cJSON_IsArray(macs)) return false;
    uint32_t minutes,days,start,end,from,until,categories;
    if (!bool29(body,"child",&p->child) || !bool29(body,"arrivals",&p->arrivals) ||
        !bool29(body,"notify",&p->notify) || !integer29(body,"minutes",1440,&minutes) ||
        !integer29(body,"days",127,&days) || !integer29(body,"start",1439,&start) ||
        !integer29(body,"end",1439,&end) || !integer29(body,"from",1439,&from) ||
        !integer29(body,"until",1439,&until) || !integer29(body,"categories",DNS_CATEGORIES,&categories) ||
        !integer29(body,"daily",INT32_MAX,&p->daily) || !integer29(body,"up",POLICY_MAX_RATE,&p->up) ||
        !integer29(body,"down",POLICY_MAX_RATE,&p->down)) return false;
    p->minutes=minutes; p->start=start; p->end=end; p->days=days;
    p->from=from; p->until=until; p->categories=categories;
    strcpy(p->name,name);
    const cJSON *m;
    cJSON_ArrayForEach(m,macs) {
        if (p->count>=MEMBERS || !policy_parse_mac(cJSON_GetStringValue(m),p->mac[p->count]))
            return false;
        ++p->count;
    }
    return p->count>0;
}

esp_err_t rb27_family_action(const char *op,const cJSON *body,cJSON *out)
{
    if (router_guest_active() || rb27_safe_mode() || rb27_mini() ||
        rb28_temporary_wifi() || rb_trial_pending()) return ESP_ERR_INVALID_STATE;
    uint32_t id;
    if (!strcmp(op,"issue")) {
        uint32_t minutes;
        if (!integer29(body,"minutes",1440,&minutes) || !minutes) return ESP_ERR_INVALID_ARG;
        return issue_pass(minutes,out);
    }
    if (!strcmp(op,"revoke")) {
        if (!integer29(body,"id",VOUCHERS,&id) || !id) return ESP_ERR_INVALID_ARG;
        voucher29_t rows[VOUCHERS];
        if (!read_passes(rows)) return ESP_FAIL;
        rows[id-1]=(voucher29_t){0};
        return write29(VOUCHER_NS,"v1",rows,sizeof(rows));
    }
    family29_t next=family;
    if (!strcmp(op,"portal")) {
        uint8_t enabled;
        const char *logo=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body,"logo"));
        if (!bool29(body,"enabled",&enabled) || !valid_logo(logo)) return ESP_ERR_INVALID_ARG;
        if (!enabled) next.portal=0;
        else if (!next.portal) next.portal=esp_random()|1u;
        memset(next.logo,0,sizeof(next.logo));
        strcpy(next.logo,logo);
    } else {
        if (!integer29(body,"id",PROFILES,&id) || !id) return ESP_ERR_INVALID_ARG;
        if (!strcmp(op,"bonus")) return checkpoint(id-1,true);
        profile29_t *p=&next.profile[id-1];
        uint32_t serial=p->serial;
        *p=(profile29_t){0};
        if (!strcmp(op,"save")) {
            p->serial=serial ? serial : esp_random()|1u;
            if (!profile_read(body,p)) return ESP_ERR_INVALID_ARG;
        } else if (strcmp(op,"remove")) return ESP_ERR_INVALID_ARG;
    }
    if (!valid_family(&next)) return ESP_ERR_INVALID_ARG;
    rb29_family_checkpoint();
    return rb27_save_record(FAMILY_KEY,&next,sizeof(next));
}

static const char *vendor29(const uint8_t mac[6])
{
    // Small offline OUI sample. Locally administered addresses have no OUI.
    static const struct {uint32_t prefix;const char *vendor;} oui[]={
        {0xb827eb,"Raspberry Pi"},{0xdca632,"Raspberry Pi"},{0xe45f01,"Raspberry Pi"},
        {0x240ac4,"Espressif"},{0x30aea4,"Espressif"},{0x7cdfa1,"Espressif"},
        {0x246f28,"Espressif"},{0x84f3eb,"Espressif"},{0x3c71bf,"Espressif"},
        {0x18fe34,"Espressif"},{0x24a160,"Espressif"},{0xac67b2,"Espressif"},
        {0xf4f951,"Apple"},{0xa45e60,"Apple"},{0x001b63,"Apple"},{0x3c22fb,"Apple"},
        {0x001632,"Samsung"},{0x0017c9,"Samsung"},{0xf4428f,"Samsung"},
        {0x640980,"Xiaomi"},{0x28e31f,"Xiaomi"},{0x78da07,"Xiaomi"},
        {0x001e10,"Huawei"},{0x002568,"Huawei"},{0x286ed4,"Huawei"},
        {0x001b21,"Intel"},{0x3c970e,"Intel"},{0x001517,"Intel"},
        {0x001d0f,"TP-Link"},{0x50c7bf,"TP-Link"},{0x14cc20,"TP-Link"},
        {0x001d7e,"Cisco"},{0x001a11,"Google"},{0x44e65e,"Amazon"}
    };
    if (mac[0]&2) return "local";
    uint32_t prefix=mac[0]*65536u+mac[1]*256u+mac[2];
    for (unsigned i=0;i<sizeof(oui)/sizeof(*oui);i++)
        if (oui[i].prefix==prefix) return oui[i].vendor;
    return "";
}

static cJSON *new_row(cJSON *rows)
{
    cJSON *obj=cJSON_CreateObject();
    if (!cJSON_AddItemToArray(rows,obj)) { cJSON_Delete(obj); return NULL; }
    return obj;
}

static void format29(char addr[18],const uint8_t m[6])
{
    snprintf(addr,18,"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);
}

void rb27_family_status(cJSON *out)
{
    if (router_guest_active()) return;
    cJSON_AddBoolToObject(out,"enabled",family.portal!=0);
    cJSON_AddStringToObject(out,"logo",family.logo);
    rb29_policy_enter();
    bool error=save_error || bad_config || bad_usage;
    rb29_policy_exit();
    cJSON_AddBoolToObject(out,"error",error);
    cJSON *rows=cJSON_AddArrayToObject(out,"profiles");
    char addr[18];
    for (unsigned i=0;rows && i<PROFILES;i++) {
        const profile29_t *p=&family.profile[i];
        if (!p->count) continue;
        cJSON *r=new_row(rows);
        if (!r) break;
        rb29_policy_enter();
        usage29_t u=usage[i];
        rb29_policy_exit();
        cJSON_AddNumberToObject(r,"id",i+1);
        cJSON_AddStringToObject(r,"name",p->name);
        cJSON_AddBoolToObject(r,"child",p->child);
        cJSON_AddBoolToObject(r,"arrivals",p->arrivals);
        cJSON_AddBoolToObject(r,"notify",p->notify);
        cJSON_AddNumberToObject(r,"minutes",p->minutes);
        cJSON_AddNumberToObject(r,"used",u.used);
        cJSON_AddNumberToObject(r,"bonus",u.bonus);
        cJSON_AddNumberToObject(r,"daily",p->daily);
        cJSON_AddNumberToObject(r,"bytes",u.bytes);
        cJSON_AddNumberToObject(r,"days",p->days);
        cJSON_AddNumberToObject(r,"start",p->start);
        cJSON_AddNumberToObject(r,"end",p->end);
        cJSON_AddNumberToObject(r,"categories",p->categories);
        cJSON_AddNumberToObject(r,"from",p->from);
        cJSON_AddNumberToObject(r,"until",p->until);
        cJSON_AddNumberToObject(r,"up",p->up);
        cJSON_AddNumberToObject(r,"down",p->down);
        cJSON *macs=cJSON_AddArrayToObject(r,"macs");
        for (unsigned j=0;macs && j<p->count;j++) {
            format29(addr,p->mac[j]);
            cJSON_AddItemToArray(macs,cJSON_CreateString(addr));
        }
    }
    rows=cJSON_AddArrayToObject(out,"signals");
    uint32_t now=seconds29();
    for (int i=0;rows && i<8;i++) {
        rb29_policy_enter();
        signal29_t s=signals[i];
        rb29_policy_exit();
        if (!s.count) continue;
        cJSON *r=new_row(rows);
        if (!r) break;
        format29(addr,s.mac);
        cJSON_AddStringToObject(r,"mac",addr);
        cJSON_AddStringToObject(r,"vendor",vendor29(s.mac));
        cJSON_AddNumberToObject(r,"age",now-s.seen);
        char history[5*SAMPLES+1];
        size_t n=0;
        for (int j=0;j<s.count;j++) {
            int sample=s.samples[(s.next+SAMPLES-s.count+j)%SAMPLES];
            n+=snprintf(history+n,sizeof(history)-n,"%s%d",j?",":"",sample);
        }
        cJSON_AddStringToObject(r,"history",history);
    }
    rows=cJSON_AddArrayToObject(out,"vouchers");
    voucher29_t passes[VOUCHERS];
    if (family.portal && rows && read_passes(passes)) {
        for (int i=0;i<VOUCHERS;i++) if (passes[i].minutes) {
            cJSON *r=new_row(rows);
            if (!r) break;
            cJSON_AddNumberToObject(r,"id",i+1);
            cJSON_AddNumberToObject(r,"minutes",passes[i].minutes);
        }
    }
}
#endif
