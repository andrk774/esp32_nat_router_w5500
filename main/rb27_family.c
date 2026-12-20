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
#include "rb_access_family.h"
#include "../components/http_server/qr/qrcodegen.h"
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
    uint32_t first, last;
    uint16_t start, end;
    uint8_t ask;
} calendar30_t;
typedef struct {
    uint16_t weekly, start, end;
    uint8_t alternate, days; // The original window applies to odd ISO weeks.
    char task[33];
} plan31_t;
typedef struct {
    uint32_t version, portal;
    char logo[LOGO_HEX+1]; // 40 x 40 one-bit logo. No markup or external URLs.
    profile29_t profile[PROFILES];
    calendar30_t calendar[PROFILES]; // v2 extension, absent on a 2.9 router
    plan31_t plan[PROFILES]; // v3 extension
} family29_t;
typedef struct {
    uint64_t bytes;
    uint32_t serial,date;
    uint16_t used,bonus;
} usage29_t;
typedef struct {
    uint16_t week;
    uint8_t done;
} quota31_t;
typedef struct {
    usage29_t daily[PROFILES];
    quota31_t quota[PROFILES];
} counters31_t;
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
typedef struct {
    voucher29_t rows[VOUCHERS]; // original unmetered format
    uint32_t cap[VOUCHERS]; // optional MiB per slot
} passes31_t;

#define FAMILY_V1_SIZE offsetof(family29_t,calendar)
_Static_assert(FAMILY_V1_SIZE==1340,"2.9 family format");
#define FAMILY_V2_SIZE offsetof(family29_t,plan)
_Static_assert(FAMILY_V2_SIZE==1468,"3.0 family format");
_Static_assert(sizeof(family29_t)==1804,"3.1 family format");
_Static_assert(sizeof(counters31_t)==224,"3.1 family counters");
_Static_assert(sizeof(passes31_t)==352,"3.1 guest vouchers");
_Static_assert(POLICY_HEADER_LEN==RB31_GUEST_MIN_FRAME,"guest minimum charge");
static family29_t family;
static usage29_t usage[PROFILES];
static quota31_t quota[PROFILES];
static runtime29_t runtime[PROFILES];
static signal29_t signals[8];
static uint8_t dns_owner[256]; // zero = no ingress record, 1..8 = group, 9 = unrestricted
typedef struct {
    policy_time_t time;
    uint16_t monday; // day number of this ISO week's Monday
    uint8_t week, previous;
} period31_t;
static period31_t current_period;
static uint32_t next_sample;
static bool bad_config,bad_usage,active,dirty,urgent,save_error;
static StaticSemaphore_t lock_storage;
static SemaphoreHandle_t usage_lock;
static struct {
    uint8_t joined[6];
    struct { uint8_t mac[6]; uint32_t deadline; uint64_t remaining; } grants[VOUCHERS];
    uint32_t peer,attempt_start,failed;
} portal;

// Request ids and decisions are transient. Only the single HTTP task
// accesses them. On reboot any old reply becomes invalid.
typedef struct {
    uint32_t date, expires;
    char id[17];
    rb30_child_state_t state;
} request30_t;
static request30_t requests[PROFILES];
typedef struct {
    uint32_t ip, seen;
    uint16_t port, local;
    uint8_t mac[6];
} flow30_t;
static flow30_t peers[12];
static bool child_page;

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

static bool valid_date(uint32_t date)
{
    static const uint8_t lengths[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned y=date/10000, m=date/100%100, d=date%100;
    return y>=2024 && y<=2099 && m>=1 && m<=12 && d>=1 &&
           d<=lengths[m]+(m==2 && y%4==0);
}

// 1999-12-27 is Monday zero. All dates in the supported range, including
// the preceding Sunday, are after 2000. Avoid time zone/DST conversions.
static unsigned january(unsigned year)
{
    unsigned n=year-2000;
    return 5+365*n+(n+3)/4;
}

static unsigned iso_start(unsigned year)
{
    unsigned jan4=january(year)+3;
    return jan4-jan4%7;
}

static unsigned week_number(unsigned monday,unsigned year)
{
    if (monday<iso_start(year)) --year;
    else if (monday>=iso_start(year+1)) ++year;
    return 1+(monday-iso_start(year))/7;
}

static period31_t period(uint32_t date,uint16_t minute)
{
    static const unsigned offsets[]={0,0,31,59,90,120,151,181,212,243,273,304,334};
    if (!valid_date(date)) return (period31_t){0};
    unsigned year=date/10000, month=date/100%100;
    unsigned day=january(year)+offsets[month]+(month>2 && year%4==0)+date%100-1;
    unsigned monday=day-day%7;
    return (period31_t){.time={date,minute,day%7},.monday=monday,
        .week=week_number(monday,year),.previous=week_number(monday-7,year)};
}

static bool valid_family(const family29_t *c)
{
    if (c->version<1 || c->version>3 || !valid_logo(c->logo)) return false;
    for (int i=0;i<PROFILES;i++) {
        const profile29_t *p=&c->profile[i];
        const calendar30_t *v=&c->calendar[i];
        const plan31_t *w=&c->plan[i];
        if (w->weekly>10080 || w->alternate>1 || w->days>127 || w->start>=1440 || w->end>=1440 ||
            ((w->weekly || w->alternate || w->task[0]) && !p->count)) return false;
        if (w->task[0]) {
            if (!p->child || !p->minutes || p->minutes>1410 || !memchr(w->task,0,sizeof(w->task)) ||
                strspn(w->task," ")==strlen(w->task)) return false;
            for (const unsigned char *s=(const unsigned char *)w->task;*s;s++)
                if (*s<32 || *s==127) return false;
        }
        if (v->ask>1 || (v->ask && (!p->count || !p->child || !p->minutes || p->minutes>1410)))
            return false;
        if ((v->first || v->last || v->start || v->end) &&
            (!p->count || !valid_date(v->first) || !valid_date(v->last) || v->last<v->first ||
             v->start>=1440 || v->end>=1440)) return false;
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

static bool load_family(family29_t *dst)
{
    if (rb27_load_record(FAMILY_KEY,dst,sizeof(*dst))) return dst->version==3;
    memset(dst,0,sizeof(*dst));
    if (rb27_load_record(FAMILY_KEY,dst,FAMILY_V2_SIZE)) return dst->version==2;
    memset(dst,0,sizeof(*dst));
    return rb27_load_record(FAMILY_KEY,dst,FAMILY_V1_SIZE) && dst->version==1;
}

static esp_err_t write29(const char *ns,const char *key,const void *data,size_t size);

void rb27_family_init(void)
{
    if (!usage_lock) usage_lock=xSemaphoreCreateMutexStatic(&lock_storage);
    memset(&family,0,sizeof(family));
    memset(&portal,0,sizeof(portal));
    memset(peers,0,sizeof(peers));
    memset(requests,0,sizeof(requests));
    child_page=false;
    memset(signals,0,sizeof(signals));
    memset(runtime,0,sizeof(runtime));
    memset(dns_owner,0,sizeof(dns_owner));
    memset(usage,0,sizeof(usage));
    memset(quota,0,sizeof(quota));
    dirty=urgent=save_error=bad_config=bad_usage=active=false;
    next_sample=30;
    current_period=(period31_t){0};
    if (rb27_safe_mode()) return; // guest activation is already inhibited in safe mode
    if (!load_family(&family) || !valid_family(&family)) {
        bad_config=!rb28_record_absent(FAMILY_KEY);
        family=(family29_t){.version=1};
    }
    // Corruption must never silently convert a voucher AP to an open Internet pass.
    active=bad_config || rb29_portal_enabled();
    if (router_guest_active()) return;
    for (unsigned i=0;i<PROFILES;i++) {
        if (family.profile[i].count) active=true;
        if (family.calendar[i].ask) child_page=true;
    }
    counters31_t saved;
    bool extended=rb27_load_record(USAGE_KEY,&saved,sizeof(saved));
    if (!active) {
        // Deleting the last profile leaves no active periodic checkpoint.
        // Drop its obsolete counters in a format older firmware can read.
        if (extended) save_error=write29(PARAM_NAMESPACE,USAGE_KEY,usage,sizeof(usage))!=ESP_OK;
        return;
    }
    if (extended) {
        memcpy(usage,saved.daily,sizeof(usage));
        memcpy(quota,saved.quota,sizeof(quota));
        // Return to the original counter format after disabling v3 rules.
        if (family.version<3) dirty=urgent=true;
    } else if (!rb27_load_record(USAGE_KEY,usage,sizeof(usage))) {
        bad_usage=!rb28_record_absent(USAGE_KEY);
        memset(usage,0,sizeof(usage));
    }
    for (unsigned i=0;i<PROFILES;i++) {
        usage29_t *u=&usage[i];
        if (u->serial!=family.profile[i].serial) {
            *u=(usage29_t){.serial=family.profile[i].serial};
            quota[i]=(quota31_t){0};
        }
        if (!extended && family.plan[i].weekly) quota[i].week=u->used;
        if (u->used>1440 || u->bonus>1440 || u->bytes>INT32_MAX*POLICY_MIB ||
            quota[i].week>10080 || quota[i].done>1) bad_usage=true;
    }
}

bool rb29_family_active(void) { return active; }
bool rb29_portal_enabled(void) { return router_guest_active() && (family.portal || bad_config); }
const char *rb29_portal_logo(void) { return rb29_portal_enabled()?family.logo:""; }

static int guest_grant(uint32_t sec,uint16_t bytes)
{
    if (!policy_valid_mac(portal.joined)) return -1;
    for (int i=0;i<VOUCHERS;i++)
        if (portal.grants[i].deadline>sec && portal.grants[i].remaining>=bytes &&
            !memcmp(portal.grants[i].mac,portal.joined,6)) return i;
    return -1;
}

static bool on_holiday(const calendar30_t *v,uint32_t date)
{
    return v->first && v->first<=date && date<=v->last;
}

static bool in_schedule(int i,period31_t when,bool holiday)
{
    const calendar30_t *v=&family.calendar[i];
    const profile29_t *p=&family.profile[i];
    const plan31_t *w=&family.plan[i];
    if (holiday) {
        policy_rule_t window={.days=127,.start=v->start,.end=v->end};
        return policy_in_window(&window,when.time);
    }
    bool even=w->alternate && !(when.week&1);
    policy_rule_t window=even ? (policy_rule_t){.days=w->days,.start=w->start,.end=w->end} :
        (policy_rule_t){.days=p->days,.start=p->start,.end=p->end};
    if (!w->alternate || when.time.weekday || !window.days)
        return policy_in_window(&window,when.time);
    // After midnight on Monday only the previous week's Sunday can spill
    // over. ISO week 53 and the following week 1 are both odd.
    bool last_even=!(when.previous&1);
    unsigned days=last_even?w->days:p->days;
    unsigned start=last_even?w->start:p->start;
    unsigned end=last_even?w->end:p->end;
    if ((days&64) && start>end && when.time.minute<end) return true;
    if (!(window.days&1)) return false;
    window.days=1;
    return policy_in_window(&window,when.time);
}

// The packet path uses the cached local period. Preview uses counters only
// from matching periods and never advances a timer or rolls over the clock.
static const char *family_block(int i,uint64_t now_us,uint16_t bytes,period31_t when,bool preview)
{
    const profile29_t *p=&family.profile[i];
    const calendar30_t *v=&family.calendar[i];
    const plan31_t *w=&family.plan[i];
    const usage29_t *u=&usage[i];
    bool timed=p->minutes || w->weekly || p->daily;
    if (bad_usage && timed) return "storage";
    bool today=u->date==when.time.date;
    if ((!when.time.date && (p->days || v->first || w->alternate || timed)) ||
        (!preview && timed && !today)) return "clock";
    bool current=!preview || (when.time.date==current_period.time.date &&
                              when.time.minute==current_period.time.minute);
    if (!current || runtime[i].minute_end<=now_us) {
        if (p->minutes && today && (u->used>=1440 || u->used>=p->minutes+u->bonus)) return "minutes";
        if (w->weekly && quota[i].week>=w->weekly &&
            (!preview || period(u->date,0).monday==when.monday)) return "weekly";
    }
    if (p->daily && today && u->bytes>p->daily*POLICY_MIB-bytes) return "data";
    bool holiday=on_holiday(v,when.time.date);
    if (!in_schedule(i,when,holiday)) return holiday?"holiday":"groupHours";
    return NULL;
}

static const char *family_reason(int i,uint64_t now_us,period31_t when,bool preview)
{
    if (bad_config) return "storage";
    if (i<0) return NULL;
    const char *block=family_block(i,now_us,1,when,preview);
    if (block) return block;
    const profile29_t *p=&family.profile[i];
    if (p->daily && usage[i].date==when.time.date && usage[i].bytes+1536>p->daily*POLICY_MIB)
        return "dataLow";
    policy_rule_t rate={.days=127,.start=p->from,.end=p->until};
    if ((p->up || p->down) && (!when.time.date || policy_in_window(&rate,when.time))) return "groupSpeed";
    return p->categories ? "dns" : NULL;
}

const char *rb30_family_reason(const uint8_t mac[6],uint64_t now_us)
{
    return family_reason(lookup(&family,mac,NULL),now_us,current_period,false);
}

// Executed with the existing packet spinlock held. No I/O, JSON or allocation.
bool rb29_prepare(rb29_ticket_t *t,const uint8_t mac[6],bool down,uint16_t bytes,uint64_t now_us)
{
    t->index=-1;
    if (bad_config) return false;
    if (router_guest_active()) {
        if (!rb29_portal_enabled()) return true;
        int slot=guest_grant(now_us/1000000,bytes);
        if (slot<0 || memcmp(portal.joined,mac,6)) return false;
        t->index=PROFILES+slot;
        t->bytes=bytes;
        return true;
    }
    int i=lookup(&family,mac,NULL);
    if (i<0) return true;
    if (family_block(i,now_us,bytes,current_period,false)) return false;
    const profile29_t *p=&family.profile[i];
    policy_rule_t window={.days=127,.start=p->from,.end=p->until};
    uint32_t rate=down?p->down:p->up;
    if (current_period.time.date && !policy_in_window(&window,current_period.time)) rate=0;
    *t=(rb29_ticket_t){i,down,bytes,now_us,runtime[i].rate[down]};
    return policy_take(&t->bucket,rate,bytes,now_us);
}

void rb29_commit(const rb29_ticket_t *t)
{
    int i=t->index;
    if (i<0) return;
    if (i>=PROFILES) {
        uint64_t *left=&portal.grants[i-PROFILES].remaining;
        if (*left!=UINT64_MAX) *left-=t->bytes;
        return;
    }
    const profile29_t *p=&family.profile[i];
    usage29_t *u=&usage[i];
    runtime[i].rate[t->download]=t->bucket;
    if (p->daily) {
        u->bytes+=t->bytes;
        if (u->bytes+1536>p->daily*POLICY_MIB) urgent=true;
        dirty=true;
    }
    uint16_t weekly=family.plan[i].weekly;
    if ((p->minutes || weekly) && runtime[i].minute_end<=t->now_us) {
        runtime[i].minute_end=t->now_us+60000000;
        if (p->minutes && ++u->used>=p->minutes+u->bonus) urgent=true;
        if (weekly && ++quota[i].week>=weekly) urgent=true;
        dirty=true;
    }
}

// Remember the station that actually sent an AP DNS question or local web
// packet. Do not trust a client-supplied MAC in a form, query or HTTP header.
bool rb29_local_frame(const uint8_t *f,unsigned len)
{
    bool home=child_page && f[23]==6;
    if (f[23]!=17 && !home && (f[23]!=6 || !rb29_portal_enabled())) return true;
    unsigned ihl=4*(f[14]&15);
    if (ihl<20 || len<14+ihl+4 || (f[20]&0x3f) || f[21]) return false;
    uint16_t port=dns_read16(f+14+ihl+2);
    bool dns=f[23]==17 && port==53;
    bool web=f[23]==6 && port==80 && rb29_portal_enabled();
    if (home) {
        // Keep the TCP tuple seen on the AP. A later frame from a different
        // MAC replaces the binding, including frames from non-members.
        flow30_t peer={.port=dns_read16(f+14+ihl),.local=port,.seen=seconds29()};
        memcpy(&peer.ip,f+26,4);
        memcpy(peer.mac,f+6,6);
        rb29_policy_enter();
        flow30_t *slot=peers;
        for (unsigned i=0;i<sizeof(peers)/sizeof(*peers);i++) {
            flow30_t *row=&peers[i];
            if (row->ip==peer.ip && row->port==peer.port && row->local==port) {
                slot=row;
                break;
            }
            if (!row->ip || (slot->ip && row->seen<slot->seen)) slot=row;
        }
        *slot=peer;
        rb29_policy_exit();
        return true;
    }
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
        if (guest_grant(now/1000000,POLICY_HEADER_LEN)<0 || peer!=portal.peer) result=RB29_CAPTIVE;
    } else {
        int owner=dns_owner[((unsigned char *)&peer)[3]];
        if (!owner || (owner<=PROFILES && family_block(owner-1,now,1,current_period,false))) result=RB29_NO_DNS;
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

static bool can_bonus(int i)
{
    const profile29_t *p=&family.profile[i];
    return !bad_usage && p->minutes && current_period.time.date && usage[i].date==current_period.time.date &&
           usage[i].bonus+p->minutes+30<=1440 &&
           (!family.plan[i].weekly || quota[i].week<family.plan[i].weekly);
}

static bool pending_request(int i,uint32_t now)
{
    const request30_t *r=&requests[i];
    return r->state==RB30_WAITING && r->date==current_period.time.date && now<r->expires && can_bonus(i);
}

// usage_lock serializes flash writers. While writing, packets continue to
// update RAM and set dirty again. Bonuses become effective only after commit.
static esp_err_t checkpoint(int bonus,bool all,bool answer,uint32_t task_date)
{
    if (router_guest_active() || !active || bad_usage || bad_config || !usage_lock)
        return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(usage_lock,pdMS_TO_TICKS(100))!=pdTRUE) return ESP_ERR_INVALID_STATE;
    counters31_t snapshot;
    uint32_t now=seconds29();
    rb29_policy_enter();
    bool save=dirty && (all || urgent);
    if (bonus>=0) save=can_bonus(bonus) && (!answer || pending_request(bonus,now));
    if (save && task_date) save=!quota[bonus].done && task_date==current_period.time.date;
    if (save) {
        memcpy(snapshot.daily,usage,sizeof(usage));
        memcpy(snapshot.quota,quota,sizeof(quota));
        if (bonus>=0) snapshot.daily[bonus].bonus+=30;
        if (task_date) snapshot.quota[bonus].done=1;
        dirty=urgent=false;
    }
    rb29_policy_exit();
    esp_err_t err=ESP_ERR_INVALID_STATE;
    if (save) {
        // A reset or restore may already have replaced these profiles.
        // Also called from a shutdown hook on the small ESP timer stack.
        family29_t *saved=malloc(sizeof(*saved));
        bool current=saved && load_family(saved) &&
                     !memcmp(saved,&family,sizeof(*saved));
        free(saved);
        if (current) err=write29(PARAM_NAMESPACE,USAGE_KEY,&snapshot,
                                 family.version==3 ? sizeof(snapshot) : sizeof(usage));
        rb29_policy_enter();
        if (err==ESP_OK && bonus>=0) {
            usage[bonus].bonus=snapshot.daily[bonus].bonus;
            if (task_date) quota[bonus].done=1;
        }
        save_error=err!=ESP_OK;
        if (save_error) dirty=true;
        rb29_policy_exit();
    }
    xSemaphoreGive(usage_lock);
    return err;
}

void rb29_family_checkpoint(void) { checkpoint(-1,true,false,0); }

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
    period31_t local=period(now.date,now.minute);
    xSemaphoreTake(usage_lock,portMAX_DELAY);
    rb29_policy_enter();
    current_period=local;
    for (int i=0;i<PROFILES;i++) {
        usage29_t *u=&usage[i];
        if (u->serial && u->date<local.time.date) {
            bool reset=quota[i].week && period(u->date,0).monday!=local.monday;
            if (u->bytes || u->used || u->bonus || quota[i].done || reset) dirty=urgent=true;
            if (reset) quota[i].week=0;
            quota[i].done=0;
            *u=(usage29_t){.serial=u->serial,.date=local.time.date};
            runtime[i].minute_end=0;
        }
    }
    rb29_policy_exit();
    xSemaphoreGive(usage_lock);
    checkpoint(-1,all,false,0);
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
    if (!joined && child_page) {
        rb29_policy_enter();
        for (unsigned i=0;i<sizeof(peers)/sizeof(*peers);i++)
            if (!memcmp(mac,peers[i].mac,6)) peers[i].ip=0;
        rb29_policy_exit();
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
static bool read_passes(passes31_t *passes)
{
    nvs_handle_t h;
    size_t n=sizeof(*passes);
    memset(passes,0,n);
    esp_err_t err=nvs_open(VOUCHER_NS,NVS_READONLY,&h);
    if (err==ESP_ERR_NVS_NOT_FOUND) return true;
    if (err!=ESP_OK) return false;
    err=nvs_get_blob(h,"v1",passes,&n);
    nvs_close(h);
    if (err==ESP_ERR_NVS_NOT_FOUND) return true;
    if (err!=ESP_OK || (n!=sizeof(*passes) && n!=sizeof(passes->rows))) return false;
    for (int i=0;i<VOUCHERS;i++) {
        if (passes->rows[i].serial!=family.portal) {
            passes->rows[i]=(voucher29_t){0};
            passes->cap[i]=0;
        }
        if (passes->rows[i].minutes>1440 || passes->cap[i]>INT32_MAX) return false;
    }
    return true;
}

static esp_err_t save_passes(const passes31_t *passes)
{
    size_t n=sizeof(passes->rows);
    for (int i=0;i<VOUCHERS;i++) if (passes->cap[i]) n=sizeof(*passes);
    return write29(VOUCHER_NS,"v1",passes,n);
}

// Version 1-M fits 16 base32 characters. The QR contains just the code,
// never a URL, Wi-Fi credentials or an automatic redemption request.
enum { QR_HEX=(21*21+3)/4, PASS_LINE=1+1+16+1+QR_HEX };
static bool code_qr(const char *code,char *hex)
{
    uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(1)], qr[sizeof(temp)];
    bool ok=qrcodegen_encodeText(code,temp,qr,qrcodegen_Ecc_MEDIUM,1,1,qrcodegen_Mask_AUTO,false);
    if (ok) {
        for (int i=0;i<QR_HEX;i++) {
            unsigned nibble=0;
            for (int j=i*4;j<i*4+4;j++)
                nibble=(nibble<<1) | (j<441 && qrcodegen_getModule(qr,j%21,j/21));
            hex[i]="0123456789abcdef"[nibble];
        }
        hex[QR_HEX]=0;
    }
    mbedtls_platform_zeroize(temp,sizeof(temp));
    mbedtls_platform_zeroize(qr,sizeof(qr));
    return ok;
}

static esp_err_t issue_pass(uint32_t minutes,uint32_t count,uint32_t cap,cJSON *out)
{
    if (!family.portal || bad_config) return ESP_ERR_INVALID_STATE;
    passes31_t passes;
    if (!read_passes(&passes)) return ESP_FAIL;
    voucher29_t *rows=passes.rows;
    uint32_t available=0;
    for (int i=0;i<VOUCHERS;i++) if (!rows[i].minutes) available++;
    if (available<count) return ESP_ERR_INVALID_STATE;
    static const char alphabet[]="23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    _Static_assert(sizeof(alphabet)==33,"voucher alphabet");
    // Flat strings are wiped by the HTTP transport after serialization.
    char batch[(PASS_LINE+1)*VOUCHERS], code[17]={0};
    esp_err_t err=ESP_FAIL;
    unsigned slot=0;
    for (unsigned i=0;i<count;i++) {
        while (rows[slot].minutes) slot++;
        voucher29_t *v=&rows[slot];
        esp_fill_random(code,16);
        for (unsigned j=0;j<16;j++) code[j]=alphabet[code[j]&31];
        if (mbedtls_sha256((const unsigned char *)code,16,v->hash,0)) goto done;
        for (unsigned j=0;j<VOUCHERS;j++)
            if (rows[j].minutes && !memcmp(v->hash,rows[j].hash,sizeof(v->hash))) goto done;
        passes.cap[slot]=cap;
        v->minutes=minutes;
        v->serial=family.portal;
        char *line=batch+i*(PASS_LINE+1);
        if (i) line[-1]='\n';
        line[0]='1'+slot;
        line[1]=line[18]=':';
        memcpy(line+2,code,16);
        if (!code_qr(code,line+19)) goto done;
    }
    // Reserve the complete response before committing the batch once.
    bool ok=count==1 ? cJSON_AddNumberToObject(out,"id",slot+1) &&
        cJSON_AddStringToObject(out,"code",code) && cJSON_AddStringToObject(out,"qr",batch+19) :
        cJSON_AddStringToObject(out,"batch",batch)!=NULL;
    err=ok ? save_passes(&passes) : ESP_ERR_NO_MEM;
    if (err!=ESP_OK) {
        cJSON *entry;
        cJSON_ArrayForEach(entry,out)
            if (cJSON_IsString(entry)) mbedtls_platform_zeroize(entry->valuestring,strlen(entry->valuestring));
        cJSON_DeleteItemFromObjectCaseSensitive(out,"code");
        cJSON_DeleteItemFromObjectCaseSensitive(out,"qr");
        cJSON_DeleteItemFromObjectCaseSensitive(out,"batch");
    }
done:
    mbedtls_platform_zeroize(batch,sizeof(batch));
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

bool rb31_guest_balance(uint32_t ip,uint64_t *remaining)
{
    if (!rb29_portal_enabled() || !ip || !remaining || bad_config) return false;
    uint32_t now=seconds29();
    rb29_policy_enter();
    int i=ip==portal.peer ? guest_grant(now,0) : -1;
    bool capped=i>=0 && portal.grants[i].remaining!=UINT64_MAX;
    if (capped) *remaining=portal.grants[i].remaining;
    rb29_policy_exit();
    return capped;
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
    // Permit replacement when the residual balance cannot carry a full
    // frame, even if a smaller frame would still fit.
    bool busy=guest_grant(sec,RB31_GUEST_FULL_FRAME)>=0;
    rb29_policy_exit();
    if (busy || mbedtls_sha256((const unsigned char *)code,16,hash,0)) return false;
    passes31_t passes;
    if (!read_passes(&passes)) return false;
    voucher29_t *rows=passes.rows;
    for (int i=0;i<VOUCHERS;i++) {
        if (!rows[i].minutes || memcmp(rows[i].hash,hash,sizeof(hash))) continue;
        uint32_t deadline=sec+rows[i].minutes*60;
        uint64_t remaining=passes.cap[i] ? passes.cap[i]*POLICY_MIB : UINT64_MAX;
        rows[i]=(voucher29_t){0};
        passes.cap[i]=0;
        if (save_passes(&passes)!=ESP_OK) return false;
        rb29_policy_enter();
        bool ok=ip==portal.peer && !memcmp(portal.joined,mac,6);
        if (ok) {
            // Each voucher occupies its original slot until guest reboot.
            // Reconnecting a station does not invalidate other paid intervals.
            for (int j=0;j<VOUCHERS;j++) if (!memcmp(portal.grants[j].mac,mac,6))
                portal.grants[j].deadline=0;
            portal.grants[i].remaining=remaining;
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

static bool calendar_read(const cJSON *body,calendar30_t *v)
{
    if (cJSON_GetObjectItemCaseSensitive(body,"ask") && !bool29(body,"ask",&v->ask)) return false;
    const cJSON *range=cJSON_GetObjectItemCaseSensitive(body,"vacation");
    if (!range) return true;
    uint32_t start,end;
    if (!cJSON_IsObject(range) || !integer29(range,"first",20991231,&v->first) || !v->first ||
        !integer29(range,"last",20991231,&v->last) ||
        !integer29(range,"start",1439,&start) || !integer29(range,"end",1439,&end)) return false;
    v->start=start;
    v->end=end;
    return true;
}

static bool plan_read(const cJSON *body,plan31_t *w)
{
    uint32_t n;
    if (cJSON_GetObjectItemCaseSensitive(body,"weekly")) {
        if (!integer29(body,"weekly",10080,&n)) return false;
        w->weekly=n;
    }
    const cJSON *even=cJSON_GetObjectItemCaseSensitive(body,"even");
    if (cJSON_IsNull(even)) {
        w->alternate=w->days=w->start=w->end=0;
    } else if (even) {
        uint32_t days,start,end;
        if (!cJSON_IsObject(even) || !integer29(even,"days",127,&days) ||
            !integer29(even,"start",1439,&start) || !integer29(even,"end",1439,&end)) return false;
        w->alternate=1;
        w->days=days;
        w->start=start;
        w->end=end;
    }
    const cJSON *task=cJSON_GetObjectItemCaseSensitive(body,"task");
    if (task) {
        const char *name=cJSON_GetStringValue(task);
        if (!name || strlen(name)>=sizeof(w->task)) return false;
        memset(w->task,0,sizeof(w->task));
        strcpy(w->task,name);
    }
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

bool rb30_child(uint32_t ip,uint16_t port,uint16_t local_port,bool ask,rb30_child_t *out)
{
    uint8_t octet=((uint8_t *)&ip)[3];
    if (!child_page || !octet || octet==255 || !port || !local_port || memcmp(&ip,&my_ap_ip,3) ||
        ip==my_ap_ip || router_guest_active() || rb27_safe_mode() || rb27_mini() ||
        rb28_temporary_wifi() || rb_trial_pending() || rb27_restart_pending()) return false;
    uint32_t now=seconds29();
    // The HTTP worker is the only writer. Limit anonymous page reads as
    // well as form submissions. Never persist this unauthenticated traffic.
    static uint32_t window;
    static uint8_t visits[256];
    if (now-window>=60) {
        memset(visits,0,sizeof(visits));
        window=now;
    }
    if (visits[octet]>=12) return false;
    ++visits[octet];
    uint8_t mac[6]={0};
    rb29_policy_enter();
    for (unsigned j=0;j<sizeof(peers)/sizeof(*peers);j++) {
        const flow30_t *peer=&peers[j];
        if (ip==peer->ip && port==peer->port && local_port==peer->local && now-peer->seen<=5) {
            memcpy(mac,peer->mac,6);
            break;
        }
    }
    int i=lookup(&family,mac,NULL);
    bool eligible=i>=0 && family.calendar[i].ask;
    bool allowed=eligible && can_bonus(i);
    uint32_t date=current_period.time.date;
    rb29_policy_exit();
    if (!eligible) return false;
    out->reason=rb30_restriction(mac);
    request30_t *r=&requests[i];
    if (date && r->date==date && now<r->expires) {
        out->state=r->state; // duplicates and repeated clicks do not extend the deadline
        return true;
    }
    out->state=allowed ? RB30_CAN_ASK : RB30_UNAVAILABLE;
    if (!ask || !allowed) return true;
    request30_t next={.state=RB30_WAITING,.expires=now+600,.date=date};
    uint8_t random[8];
    esp_fill_random(random,sizeof(random));
    for (int j=0;j<8;j++) {
        next.id[2*j]="0123456789abcdef"[random[j]>>4];
        next.id[2*j+1]="0123456789abcdef"[random[j]&15];
    }
    for (int j=0;j<PROFILES;j++) if (!strcmp(requests[j].id,next.id)) return false;
    *r=next;
    out->state=RB30_WAITING;
    return true;
}

static esp_err_t answer_request(const cJSON *body)
{
    const char *id=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body,"id"));
    uint8_t approve;
    if (!id || strlen(id)!=16 || !bool29(body,"approve",&approve) || cJSON_GetArraySize(body)!=4)
        return ESP_ERR_INVALID_ARG;
    for (int i=0;i<PROFILES;i++) {
        request30_t *r=&requests[i];
        if (strcmp(r->id,id)) continue;
        uint32_t now=seconds29();
        rb29_policy_enter();
        bool valid=pending_request(i,now);
        rb29_policy_exit();
        if (!valid) return ESP_ERR_INVALID_STATE;
        // On flash failure leave the pending request available for a retry.
        esp_err_t err=approve ? checkpoint(i,true,true,0) : ESP_OK;
        if (err==ESP_OK) r->state=approve ? RB30_GRANTED : RB30_DECLINED;
        return err;
    }
    return ESP_ERR_INVALID_STATE;
}

static esp_err_t preview(int i,const cJSON *body,cJSON *out)
{
    uint32_t date,minute;
    const profile29_t *p=&family.profile[i];
    if (!p->count || !integer29(body,"date",20991231,&date) || !valid_date(date) ||
        !integer29(body,"minute",1439,&minute)) return ESP_ERR_INVALID_ARG;
    period31_t when=period(date,minute);
    uint64_t now=esp_timer_get_time();
    rb29_policy_enter();
    const char *reason=family_reason(i,now,when,true);
    rb29_policy_exit();
    cJSON *rows=cJSON_AddArrayToObject(out,"reasons");
    if (!rows || !cJSON_AddNumberToObject(out,"week",when.week) ||
        !cJSON_AddBoolToObject(out,"holiday",on_holiday(&family.calendar[i],date)))
        return ESP_ERR_NO_MEM;
    for (unsigned j=0;j<p->count;j++) {
        const char *why=rb31_preview_reason(p->mac[j],when.time,reason);
        cJSON *value=cJSON_CreateString(why);
        if (!cJSON_AddItemToArray(rows,value)) {
            cJSON_Delete(value);
            return ESP_ERR_NO_MEM;
        }
    }
    return ESP_OK;
}

esp_err_t rb27_family_action(const char *op,const cJSON *body,cJSON *out)
{
    if (router_guest_active() || rb27_safe_mode() || rb27_mini() ||
        rb28_temporary_wifi() || rb_trial_pending()) return ESP_ERR_INVALID_STATE;
    uint32_t id;
    if (!strcmp(op,"issue")) {
        uint32_t minutes,count=1,cap=0;
        if (!integer29(body,"minutes",1440,&minutes) || !minutes ||
            (cJSON_GetObjectItemCaseSensitive(body,"count") &&
             (!integer29(body,"count",VOUCHERS,&count) || !count))) return ESP_ERR_INVALID_ARG;
        if (cJSON_GetObjectItemCaseSensitive(body,"cap") && !integer29(body,"cap",INT32_MAX,&cap))
            return ESP_ERR_INVALID_ARG;
        return issue_pass(minutes,count,cap,out);
    }
    if (!strcmp(op,"answer")) return answer_request(body);
    if (!strcmp(op,"revoke")) {
        if (!integer29(body,"id",VOUCHERS,&id) || !id) return ESP_ERR_INVALID_ARG;
        passes31_t passes;
        if (!read_passes(&passes)) return ESP_FAIL;
        passes.rows[id-1]=(voucher29_t){0};
        passes.cap[id-1]=0;
        return save_passes(&passes);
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
        if (!strcmp(op,"preview")) return preview(id-1,body,out);
        plan31_t *w=&next.plan[id-1];
        if (!strcmp(op,"bonus") || !strcmp(op,"task")) {
            uint32_t date=0;
            if (!strcmp(op,"task")) {
                const char *name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body,"task"));
                if (!w->task[0] || !name || strcmp(name,w->task) ||
                    !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body,"approve")) ||
                    !integer29(body,"date",20991231,&date) || !valid_date(date))
                    return ESP_ERR_INVALID_ARG;
            }
            esp_err_t err=checkpoint(id-1,true,false,date);
            if (err==ESP_OK && requests[id-1].state==RB30_WAITING) requests[id-1].state=RB30_GRANTED;
            return err;
        }
        // An older client cannot see v3 fields. Require an explicit
        // zero, null or empty string to turn off the corresponding rule.
        if (!strcmp(op,"remove")) *w=(plan31_t){0};
        calendar30_t *v=&next.calendar[id-1];
        *v=(calendar30_t){0};
        profile29_t *p=&next.profile[id-1];
        uint32_t serial=p->serial;
        *p=(profile29_t){0};
        if (!strcmp(op,"save")) {
            p->serial=serial ? serial : esp_random()|1u;
            if (!profile_read(body,p) || !calendar_read(body,v) || !plan_read(body,w))
                return ESP_ERR_INVALID_ARG;
        } else if (strcmp(op,"remove")) return ESP_ERR_INVALID_ARG;
    }
    next.version=1;
    for (int i=0;i<PROFILES;i++) {
        const plan31_t *w=&next.plan[i];
        if (w->weekly || w->alternate || w->task[0]) {
            next.version=3;
            break;
        }
        if (next.calendar[i].ask || next.calendar[i].first) next.version=2;
    }
    if (!valid_family(&next)) return ESP_ERR_INVALID_ARG;
    rb29_family_checkpoint();
    size_t size=next.version==1 ? FAMILY_V1_SIZE : next.version==2 ? FAMILY_V2_SIZE : sizeof(next);
    return rb27_save_record(FAMILY_KEY,&next,size);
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
    period31_t when=current_period;
    rb29_policy_exit();
    cJSON_AddBoolToObject(out,"error",error);
    cJSON_AddNumberToObject(out,"date",when.time.date);
    cJSON_AddNumberToObject(out,"minute",when.time.minute);
    cJSON *pending=cJSON_AddArrayToObject(out,"requests");
    cJSON *rows=cJSON_AddArrayToObject(out,"profiles");
    char addr[18];
    for (unsigned i=0;rows && i<PROFILES;i++) {
        const profile29_t *p=&family.profile[i];
        if (!p->count) continue;
        cJSON *r=new_row(rows);
        if (!r) break;
        const calendar30_t *v=&family.calendar[i];
        uint32_t sec=seconds29();
        rb29_policy_enter();
        usage29_t u=usage[i];
        quota31_t balance=quota[i];
        bool bonus=can_bonus(i);
        bool holiday=on_holiday(v,current_period.time.date),waiting=pending_request(i,sec);
        rb29_policy_exit();
        if (waiting && pending) {
            cJSON *q=new_row(pending);
            if (q) {
                cJSON_AddStringToObject(q,"id",requests[i].id);
                cJSON_AddNumberToObject(q,"profile",i+1);
                cJSON_AddNumberToObject(q,"minutes",30);
                cJSON_AddNumberToObject(q,"left",requests[i].expires-sec);
            }
        }
        const plan31_t *w=&family.plan[i];
        if (w->weekly) {
            cJSON_AddNumberToObject(r,"weekly",w->weekly);
            cJSON_AddNumberToObject(r,"weekUsed",balance.week);
        }
        if (w->task[0]) {
            cJSON_AddStringToObject(r,"task",w->task);
            cJSON_AddBoolToObject(r,"done",balance.done);
        }
        if (w->alternate) {
            cJSON *even=cJSON_AddObjectToObject(r,"even");
            if (even) {
                cJSON_AddNumberToObject(even,"days",w->days);
                cJSON_AddNumberToObject(even,"start",w->start);
                cJSON_AddNumberToObject(even,"end",w->end);
            }
        }
        cJSON_AddBoolToObject(r,"canBonus",bonus);
        cJSON_AddBoolToObject(r,"ask",v->ask);
        if (v->first) {
            cJSON *range=cJSON_AddObjectToObject(r,"vacation");
            if (range) {
                cJSON_AddNumberToObject(range,"first",v->first);
                cJSON_AddNumberToObject(range,"last",v->last);
                cJSON_AddNumberToObject(range,"start",v->start);
                cJSON_AddNumberToObject(range,"end",v->end);
                cJSON_AddBoolToObject(range,"active",holiday);
            }
        }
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
        cJSON *reasons=cJSON_AddArrayToObject(r,"reasons");
        for (unsigned j=0;macs && j<p->count;j++) {
            format29(addr,p->mac[j]);
            cJSON_AddItemToArray(macs,cJSON_CreateString(addr));
            if (reasons) cJSON_AddItemToArray(reasons,cJSON_CreateString(rb30_restriction(p->mac[j])));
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
        cJSON_AddStringToObject(r,"reason",rb30_restriction(s.mac));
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
    passes31_t passes;
    if (family.portal && rows && read_passes(&passes)) {
        for (int i=0;i<VOUCHERS;i++) if (passes.rows[i].minutes) {
            cJSON *r=new_row(rows);
            if (!r) break;
            cJSON_AddNumberToObject(r,"id",i+1);
            cJSON_AddNumberToObject(r,"minutes",passes.rows[i].minutes);
            if (passes.cap[i]) cJSON_AddNumberToObject(r,"cap",passes.cap[i]);
        }
    }
}
#endif
