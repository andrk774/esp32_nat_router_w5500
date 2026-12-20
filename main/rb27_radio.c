#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdio.h>
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "rb27.h"
#include "rb27_modem.h"
#include "rb28_rules.h"
#include "router_runtime.h"
#include "telemetry_core.h"
#include "usb_modem_uplink.h"
#include "modem29_parse.h"

// Policy goes through the normal settings trial. Usage and reservations
// share the telemetry namespace and must never request a reboot.
#define PLANS_KEY "x27_plans"
#define ACCOUNT_KEY "sim29"
enum { DAY_PACK, NIGHT_PACK, PACK_COUNT };
enum { MAX_RATE=100000000, MAX_MIB=10000000 };
typedef struct {
    uint32_t pack[PACK_COUNT], rate; // MiB, kopecks per GiB
} plan_t;
typedef struct {
    uint8_t version, slot, start, end, rollover, automatic;
    char phone[17];
    plan_t plans[2];
    uint32_t budget; // kopecks, combined ceiling across both SIMs
    modem30_profile_t profile[2];
    uint8_t reserve[2]; // percent of each active day/night pack
} options_t;
_Static_assert(offsetof(options_t,budget)==48,"Keep the 2.9 x27_plans prefix");
typedef struct {
    uint64_t total, pending, used[PACK_COUNT], carry[PACK_COUNT];
    uint32_t credits;
} bill_t;
typedef struct {
    uint32_t at, kopecks, slot;
} credit_t;
typedef struct {
    uint32_t version, cycle, switched, last_sms;
    bill_t sim[2];
    credit_t credits[6];
    uint64_t unassigned; // pending the first reliable QDSIM result
} accounts_t;
_Static_assert(offsetof(accounts_t,unassigned)==200,"Keep the 2.9 sim29 prefix");
static options_t options;
static accounts_t accounts;
static SemaphoreHandle_t radio_lock;
static bool dirty, resetting, invalid_record, write_error, config_error;

atomic_bool rb30_reserving;
enum { SPEND_OPEN, SPEND_WAITING, SPEND_DENIED };
static atomic_int spend_state;
static bool had_clock;
bool rb30_spend_denied(void) { return atomic_load(&spend_state)==SPEND_DENIED; }
bool rb30_spend_blocked(void) { return atomic_load(&spend_state)!=SPEND_OPEN; }
bool rb30_reserve_enabled(void) { return options.reserve[0] || options.reserve[1]; }

static bool valid_options(const options_t *opt)
{
    if (opt->version!=2 || opt->budget>MAX_RATE || opt->slot<1 || opt->slot>2 || opt->start>23 || opt->end>23 ||
        opt->rollover>1 || opt->automatic>1 || opt->phone[16]) return false;
    if (*opt->phone && (*opt->phone!='+' || opt->phone[1]=='0' || strlen(opt->phone)<9 ||
                        strspn(opt->phone+1,"0123456789")!=strlen(opt->phone)-1)) return false;
    for (int i=0;i<2;i++) {
        const plan_t *p=&opt->plans[i];
        const modem30_profile_t *profile=&opt->profile[i];
        if (p->pack[0]>MAX_MIB || p->pack[1]>MAX_MIB || p->rate>MAX_RATE ||
            (opt->budget && !p->rate) || opt->reserve[i]>100 ||
            (opt->reserve[i] && !p->pack[0] && (!p->pack[1] || opt->start==opt->end)) ||
            profile->mode>PROFILE30_AUTO ||
            (profile->mode==PROFILE30_MANUAL ? !modem30_valid_apn(profile->apn) :
                                              profile->apn[0]!=0)) return false;
    }
    return !opt->automatic || (opt->plans[0].pack[0] && opt->plans[1].pack[0]);
}

// Never spend a paid action based on inconsistent counters, even when
// the blob itself can be read. Keep the damaged record for diagnosis.
static bool valid_accounts(const accounts_t *a)
{
    if (a->version!=2 || a->switched>a->cycle ||
        (a->cycle && (a->cycle<2024*12 || a->cycle>10000*12))) return false;
    if (a->last_sms>1 && a->last_sms<1704067200) return false;
    for (int i=0;i<2;i++) {
        const bill_t *b=&a->sim[i];
        if (b->pending>b->total || a->unassigned>UINT64_MAX-b->total) return false;
        uint64_t accounted=b->total-b->pending;
        for (int j=0;j<PACK_COUNT;j++) {
            if (b->used[j]>accounted || b->carry[j]>((uint64_t)MAX_MIB<<20)) return false;
            accounted-=b->used[j];
        }
    }
    for (unsigned i=0;i<sizeof(a->credits)/sizeof(*a->credits);i++) {
        const credit_t *c=&a->credits[i];
        if (c->kopecks && (c->slot<1 || c->slot>2 || c->kopecks>MAX_RATE || c->at<1704067200))
            return false;
    }
    return true;
}

static bool persist(void)
{
    if (resetting || invalid_record) return false;
    if (!dirty) return true;
    nvs_handle_t h;
    esp_err_t err=nvs_open("rb_stats",NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_blob(h,ACCOUNT_KEY,&accounts,sizeof(accounts));
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    dirty=write_error=err!=ESP_OK;
    return !dirty;
}

void rb29_radio_checkpoint(void)
{
    if (radio_lock && xSemaphoreTake(radio_lock,pdMS_TO_TICKS(100))==pdTRUE) {
        persist();
        xSemaphoreGive(radio_lock);
    }
}

void rb29_radio_reset(void)
{
    if (!radio_lock) return;
    xSemaphoreTake(radio_lock,portMAX_DELAY);
    resetting=true; // rb_monitor_reset erases the whole namespace next
    xSemaphoreGive(radio_lock);
}

static uint32_t period_for(telemetry_clock_t now)
{
    if (!now.date) return 0;
    unsigned year=now.date/10000, month=now.date/100%100;
    unsigned bill=rb28_billing_day(), days=month_length(year,month);
    if (bill>days) bill=days;
    return year*12+month-(now.date%100<bill);
}

static int pack_at(telemetry_clock_t now)
{
    int hour=now.minute/60;
    int a=options.start, b=options.end;
    bool night=a<b ? a<=hour && hour<b : a>b && (hour>=a || hour<b);
    return night ? NIGHT_PACK : DAY_PACK;
}

static uint64_t allowance(int sim, int pack)
{
    return (uint64_t)options.plans[sim].pack[pack]<<20;
}

static uint64_t remains(int sim, int pack)
{
    const bill_t *b=&accounts.sim[sim];
    uint64_t cap=allowance(sim,pack)+(options.rollover ? b->carry[pack] : 0);
    return cap>b->used[pack] ? cap-b->used[pack] : 0;
}

static void account(telemetry_clock_t now, unsigned sim, uint64_t bytes)
{
    bill_t *b=&accounts.sim[sim];
    if (bytes) {
        b->total+=bytes;
        b->pending+=bytes;
        dirty=true;
    }
    uint32_t cycle=period_for(now);
    if (!cycle || cycle<accounts.cycle) return; // unsynced clock or rollback
    if (cycle!=accounts.cycle) {
        for (int i=0;i<2;i++) {
            bill_t *row=&accounts.sim[i];
            for (int j=0;j<PACK_COUNT;j++) {
                // Consume the previous carry first. Carry at most one new
                // package into an adjacent period, never compound packages.
                uint64_t cap=allowance(i,j), left=remains(i,j);
                row->carry[j]=options.rollover && cycle==accounts.cycle+1 ? (cap<left ? cap : left) : 0;
                row->used[j]=0;
            }
            row->credits=0;
        }
        accounts.cycle=cycle;
        if (options.rollover || options.automatic || *options.phone || accounts.sim[0].total || accounts.sim[1].total) dirty=true;
    }
    int pack=pack_at(now);
    for (int i=0;i<2;i++) {
        bill_t *row=&accounts.sim[i];
        if (row->pending) {
            row->used[pack]+=row->pending;
            row->pending=0;
            dirty=true;
        }
    }
    // One alert may be sent before SNTP. Its reservation cannot expire
    // until at least 24 hours after the first successful synchronization.
    if (accounts.last_sms==1) { accounts.last_sms=now.epoch; dirty=true; }
}

enum { CELL_ROWS=8, CELL_STATS=5, CARRIERS=5, BANDS=10, LOSSES=8 };
typedef struct {
    uint16_t count, good, measured;
    int16_t low, high;
    int32_t sum;
} quality_t;
typedef struct { char name[64]; quality_t quality; } provider_t;
typedef struct { char plmn[7]; uint8_t band; quality_t quality; } band_t;
typedef struct { char plmn[7]; uint8_t band; uint32_t cell, at; } change_t;
typedef struct { uint8_t count, good; int16_t sum; } hour_t;
typedef struct { change_t key; hour_t hours[24]; } cell_t;
typedef struct { const char *reason; uint32_t at, duration; } loss_t;
static struct {
    unsigned session, sample, next_carrier, next_band, next_cell;
    provider_t carriers[CARRIERS];
    band_t bands[BANDS];
    change_t changes[CELL_ROWS];
    cell_t cells[CELL_STATS];
    loss_t losses[LOSSES];
    int64_t loss_at, last_sample;
    bool healthy;
} observations;

static const char *network_id(const modem27_radio_t *r)
{
    if (*r->plmn) return r->plmn;
    size_t n=strspn(r->carrier,"0123456789");
    return (n==5 || n==6) && !r->carrier[n] ? r->carrier : "";
}

static void measure(quality_t *q, int power, bool good)
{
    if (q->count==UINT16_MAX) *q=(quality_t){0};
    q->count++;
    if (good) ++q->good;
    if (power< -145 || power> -40) return;
    if (!q->measured || power<q->low) q->low=power;
    if (!q->measured || power>q->high) q->high=power;
    q->measured++;
    q->sum+=power;
}

static bool same_cell(const change_t *a, const change_t *b)
{
    return a->cell==b->cell && !strcmp(a->plmn,b->plmn);
}

static void sample_cell(const modem27_radio_t *r, telemetry_clock_t now, bool good)
{
    const char *id=network_id(r);
    if (!r->cell) return;
    change_t change={.cell=r->cell_id,.band=r->band,.at=now.epoch};
    strcpy(change.plmn,*id ? id : "?");
    change_t *log=observations.changes;
    if (!same_cell(log,&change)) {
        memmove(log+1,log,(CELL_ROWS-1)*sizeof(*log));
        log[0]=change;
    }
    if (!now.date || r->rsrp< -145 || r->rsrp> -40) return;
    cell_t *row=NULL;
    for (unsigned i=0;i<CELL_STATS;i++)
        if (same_cell(&observations.cells[i].key,&change)) row=&observations.cells[i];
    if (!row) {
        row=&observations.cells[observations.next_cell++%CELL_STATS];
        *row=(cell_t){.key=change};
    }
    hour_t *h=&row->hours[now.minute/60];
    if (h->count>=200) { h->count/=2; h->good/=2; h->sum/=2; }
    h->count++;
    h->good+=good;
    h->sum+=r->rsrp;
}

static int best_hour(const change_t *change)
{
    for (int i=0;i<CELL_STATS;i++) {
        const cell_t *row=&observations.cells[i];
        if (!same_cell(&row->key,change)) continue;
        int best=-1;
        for (int j=0;j<24;j++) {
            const hour_t *h=&row->hours[j];
            if (h->count<3 || !h->good) continue;
            if (best<0) { best=j; continue; }
            const hour_t *b=&row->hours[best];
            int diff=h->good*b->count-b->good*h->count;
            if (diff>0 || (!diff && h->sum*b->count>b->sum*h->count)) best=j;
        }
        return best;
    }
    return -1;
}

static void track_link(const char *reason, int64_t sec, uint32_t epoch_s)
{
    if (observations.loss_at) observations.losses[0].duration=sec-observations.loss_at;
    bool healthy=!strcmp(reason,"ok");
    if (healthy) {
        observations.healthy=true;
        observations.loss_at=0;
        return;
    }
    if (!strcmp(reason,"testing") || !strcmp(reason,"disabled")) return;
    loss_t *log=observations.losses;
    if (observations.healthy) {
        memmove(log+1,log,(LOSSES-1)*sizeof(*log));
        log[0]=(loss_t){.reason=reason,.at=epoch_s};
        observations.loss_at=sec;
        observations.healthy=false;
    }
}

static void sample_radio(const modem27_radio_t *r, telemetry_clock_t now, int64_t sec, bool good)
{
    if (!r->sample || (observations.session==r->session &&
        (observations.sample==r->sample || sec-observations.last_sample<30))) return;
    observations.sample=r->sample;
    observations.session=r->session;
    observations.last_sample=sec;
    sample_cell(r,now,good);
    const char *id=network_id(r);
    const char *name=*id ? id : r->carrier;
    if (!*name) return;
    provider_t *carrier=NULL;
    for (unsigned i=0;i<CARRIERS;i++)
        if (!strcmp(name,observations.carriers[i].name)) carrier=&observations.carriers[i];
    if (!carrier) {
        carrier=&observations.carriers[observations.next_carrier++%CARRIERS];
        *carrier=(provider_t){0};
        strcpy(carrier->name,name);
    }
    measure(&carrier->quality,r->rsrp,good);
    if (!r->ec25 || !*id || !r->band || !modem27_valid_band(r->band)) return;
    band_t *item=NULL;
    for (unsigned i=0;i<BANDS;i++) {
        band_t *b=&observations.bands[i];
        if (b->band==r->band && !strcmp(id,b->plmn)) item=b;
    }
    if (!item) {
        item=&observations.bands[observations.next_band++%BANDS];
        *item=(band_t){.band=r->band};
        strcpy(item->plmn,id);
    }
    measure(&item->quality,r->rsrp,good);
}

// Prefer successful connectivity, then a tighter RSRP range and then
// stronger mean RSRP. Require two bands with repeated observations.
static unsigned pick_band(const modem27_radio_t *r)
{
    if (!r->ec25 || !r->bands || !r->band || r->registration!=1) return 0;
    const band_t *best=NULL;
    unsigned choices=0;
    for (int i=0;i<BANDS;i++) {
        const band_t *b=&observations.bands[i];
        const quality_t *q=&b->quality;
        if (q->measured<3 || strcmp(b->plmn,network_id(r))) continue;
        ++choices;
        if (q->good<3 || q->good*5<q->count*4) continue;
        if (!best) { best=b; continue; }
        const quality_t *a=&best->quality;
        int64_t diff=(int64_t)q->good*a->count-(int64_t)a->good*q->count;
        int spread=(q->high-q->low)-(a->high-a->low);
        if (diff>0 || (!diff && (spread<0 || (!spread &&
            (int64_t)q->sum*a->measured>(int64_t)a->sum*q->measured)))) best=b;
    }
    return choices>=2 && best ? best->band : 0;
}

enum { JOB_NONE, JOB_SELECT, JOB_EXHAUSTED, JOB_PICK, JOB_ALERT };
static struct {
    unsigned kind, session, from, target;
    int64_t offline_at;
    bool busy, ok, alerted;
} task;
static unsigned current_slot, accounting_session;

// Work in kopecks multiplied by 2^30. Compare before multiplying large
// byte counts so even very large counters cannot wrap below the cap.
static bool over_budget(void)
{
    uint64_t left=(uint64_t)options.budget<<30;
    for (int i=0;i<2;i++) {
        const bill_t *row=&accounts.sim[i];
        uint64_t bytes=row->used[0]+row->used[1]+row->pending;
        uint32_t rate=options.plans[i].rate;
        if (bytes>left/rate) return true;
        left-=bytes*rate;
    }
    // While QDSIM is pending, enforce the more expensive rate provisionally.
    uint32_t a=options.plans[0].rate, b=options.plans[1].rate;
    return !left || accounts.unassigned>(left-1)/(a>b ? a : b);
}

static void apply_limits(telemetry_clock_t now, bool pending, bool assigned)
{
    if (now.date) had_clock=true;
    bool synced=accounts.cycle && accounts.cycle==period_for(now);
    bool uncertain=!synced || invalid_record || write_error || pending;
    int state=SPEND_OPEN;
    // Only bootstrap before the first clock/slot confirmation. A stored
    // cutoff, failed storage or clock rollback must also stop WAN probes.
    if (config_error || (options.budget &&
        (invalid_record || write_error || (had_clock && !synced) || over_budget())))
        state=SPEND_DENIED;
    else if (options.budget && uncertain) state=SPEND_WAITING;
    unsigned i=current_slot-1;
    int pack=pack_at(now);
    bool reserve=uncertain ? rb30_reserve_enabled() :
        options.reserve[i] && allowance(i,pack) &&
        remains(i,pack)*100<=allowance(i,pack)*options.reserve[i];
    int previous=atomic_exchange(&spend_state,state);
    bool was_reserved=atomic_exchange(&rb30_reserving,reserve);
    // Persist both a provisional threshold crossing and its attribution,
    // even if the cutoff stays in force after the slot becomes known.
    if (!invalid_record && !write_error &&
        ((state==SPEND_DENIED && previous!=SPEND_DENIED) || (reserve && !was_reserved) ||
         (assigned && (previous==SPEND_DENIED || state==SPEND_DENIED || reserve))))
        persist();
}

static bool permitted(void)
{
    return !resetting && !rb_trial_pending() && !rb27_safe_mode() &&
        !rb27_restart_pending() && !rb28_mutation_paused();
}

static bool sms_due(const modem27_radio_t *radio, telemetry_clock_t now)
{
    return !task.alerted && task.offline_at && *options.phone &&
        esp_timer_get_time()/1000000-task.offline_at>=180 &&
        radio->sim==SIM_READY && radio->registration==1 && usb_modem_home() &&
        (!accounts.last_sms || (now.epoch && accounts.last_sms!=1 &&
            now.epoch>=(int64_t)accounts.last_sms+86400));
}

static bool exhausted(const modem27_radio_t *radio, telemetry_clock_t now)
{
    if (!options.automatic || !radio->slot || radio->slot>2 || !now.date ||
        accounts.cycle!=period_for(now) || accounts.switched>=accounts.cycle ||
        radio->registration!=1 || !usb_modem_home() || rb27_mobile_blocked()) return false;
    int sim=radio->slot-1, pack=pack_at(now);
    return allowance(sim,pack) && !remains(sim,pack) &&
           allowance(!sim,pack) && remains(!sim,pack);
}

// Executed by the modem's shared AT worker. Commit a reservation before
// any automatic charge or switch, including when the AT ACK may be lost.
static void radio_operation(void)
{
    xSemaphoreTake(radio_lock,portMAX_DELAY);
    modem27_radio_t r;
    telemetry_clock_t now=telemetry_clock(time(NULL));
    bool allowed=permitted() && usb_modem_radio(&r) && r.session==task.session;
    if (allowed && task.kind==JOB_ALERT) {
        allowed=sms_due(&r,now);
        if (allowed) {
            task.alerted=true;
            accounts.last_sms=now.epoch ? now.epoch : 1;
            dirty=true;
            allowed=persist();
        }
    } else if (allowed && task.kind==JOB_EXHAUSTED) {
        allowed=r.slot==task.from && exhausted(&r,now);
        if (allowed) {
            accounts.switched=accounts.cycle;
            dirty=true;
            allowed=persist();
        }
    } else if (allowed && task.kind==JOB_PICK) {
        allowed=task.target==pick_band(&r);
    }
    xSemaphoreGive(radio_lock);

    esp_err_t result=ESP_ERR_INVALID_STATE;
    if (allowed) {
        if (task.kind==JOB_ALERT)
            result=usb_modem_send(task.session,options.phone,"RouterBox: internet unavailable for 3 min.");
        else if (task.kind==JOB_PICK)
            result=usb_modem_band(task.session,task.target);
        else
            result=usb_modem_switch(task.session,task.from,task.target);
    }
    xSemaphoreTake(radio_lock,portMAX_DELAY);
    task.ok=result==ESP_OK;
    task.busy=false;
    xSemaphoreGive(radio_lock);
}

static esp_err_t schedule(unsigned kind, const modem27_radio_t *r, unsigned target)
{
    if (task.busy || !permitted()) return ESP_ERR_INVALID_STATE;
    esp_err_t err=rb29_modem_start(radio_operation,kind==JOB_ALERT);
    if (err==ESP_OK) {
        // radio_lock is still held. The worker cannot inspect the command
        // until its full snapshot is ready.
        task.kind=kind;
        task.busy=true;
        task.ok=false;
        task.session=r->session;
        task.from=r->slot;
        task.target=target;
    }
    return err;
}

void rb29_radio_tick(uint64_t mobile_bytes, bool offline)
{
    if (!radio_lock) return;
    telemetry_clock_t now=telemetry_clock(time(NULL));
    int64_t sec=esp_timer_get_time()/1000000;
    modem27_radio_t r;
    bool present=usb_modem_radio(&r);
    const char *reason=rb29_modem_diagnosis(present ? &r : NULL);
    xSemaphoreTake(radio_lock,portMAX_DELAY);
    bool ppp=router_profile.mode==WAN_PPP || router_profile.backup==WAN_PPP;
    bool pending=present ? !r.sample || r.slot_pending : ppp && accounts.unassigned;
    bool assigned=!pending && accounts.unassigned;
    if (mobile_bytes>UINT64_MAX-accounts.unassigned) invalid_record=true;
    if (pending) {
        // Keep the charge unassigned through capability timeouts and unplug.
        if (mobile_bytes && !invalid_record) {
            accounts.unassigned+=mobile_bytes;
            dirty=true;
        }
        account(now,current_slot-1,0);
    } else if (!invalid_record) {
        if (present && accounting_session!=r.session) {
            accounting_session=r.session;
            current_slot=options.slot;
        }
        if (present && r.slot>=1 && r.slot<=2) current_slot=r.slot;
        uint64_t debit=mobile_bytes+accounts.unassigned;
        if (debit>UINT64_MAX-accounts.sim[current_slot-1].total) invalid_record=true;
        else {
            account(now,current_slot-1,debit);
            accounts.unassigned=0;
        }
    }
    apply_limits(now,pending,assigned);
    if (rb27_mini()) {
        xSemaphoreGive(radio_lock);
        return;
    }
    track_link(reason,sec,now.epoch);
    if (present) sample_radio(&r,now,sec,!strcmp(reason,"ok"));
    if (!offline) {
        task.offline_at=0;
        task.alerted=false;
    } else if (!task.offline_at) task.offline_at=sec;
    if (present && !task.busy && !invalid_record && !write_error && permitted()) {
        if (exhausted(&r,now)) schedule(JOB_EXHAUSTED,&r,3-r.slot);
        else if (sms_due(&r,now)) schedule(JOB_ALERT,&r,0);
    }
    xSemaphoreGive(radio_lock);
}

void rb27_radio_init(void)
{
    static StaticSemaphore_t storage;
    options_t saved={0};
    bool loaded=rb27_load_record(PLANS_KEY,&saved,sizeof(saved));
    if (!loaded && rb27_load_record(PLANS_KEY,&saved,offsetof(options_t,budget)) &&
        saved.version==1) {
        // Do not rewrite settings during migration or start a recovery trial.
        saved.version=2;
        loaded=true;
    }
    config_error=loaded ? !valid_options(&saved) : !rb28_record_absent(PLANS_KEY);
    options=loaded && !config_error ? saved : (options_t){.version=2,.slot=1,.start=23,.end=7};
    rb30_slot_apn=options.profile[0].mode || options.profile[1].mode;
    usb_modem_profiles(options.profile,options.slot);
    current_slot=options.slot;
    accounting_session=0;
    had_clock=false;
    memset(&observations,0,sizeof(observations));
    memset(&task,0,sizeof(task));
    resetting=write_error=dirty=invalid_record=false;
    accounts=(accounts_t){.version=2};
    nvs_handle_t h;
    esp_err_t err=nvs_open("rb_stats",NVS_READONLY,&h);
    if (err==ESP_OK) {
        size_t size=sizeof(accounts);
        err=nvs_get_blob(h,ACCOUNT_KEY,&accounts,&size);
        if (err==ESP_OK) {
            if (size==offsetof(accounts_t,unassigned) && accounts.version==1) accounts.version=2;
            else if (size!=sizeof(accounts)) err=ESP_FAIL;
            if (!valid_accounts(&accounts)) err=ESP_FAIL;
        }
        nvs_close(h);
    }
    if (err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) {
        invalid_record=true;
        accounts=(accounts_t){.version=2};
    }
    apply_limits((telemetry_clock_t){0},false,false); // keep clients blocked until the first valid clock
    radio_lock=xSemaphoreCreateMutexStatic(&storage);
}

void rb27_radio_status(cJSON *out)
{
    if (!radio_lock) return;
    modem27_radio_t r;
    bool present=usb_modem_radio(&r);
    xSemaphoreTake(radio_lock,portMAX_DELAY);
    cJSON_AddNumberToObject(out,"slot",present && r.slot ? r.slot : current_slot);
    cJSON_AddBoolToObject(out,"dual",present && r.slot);
    if (present && r.slot_pending) cJSON_AddBoolToObject(out,"slotPending",true);
    cJSON_AddBoolToObject(out,"spendBlocked",rb30_spend_blocked());
    cJSON_AddBoolToObject(out,"reserving",atomic_load(&rb30_reserving));
    cJSON_AddBoolToObject(out,"storageError",config_error || invalid_record || write_error);
    cJSON_AddNumberToObject(out,"job",task.kind);
    cJSON_AddBoolToObject(out,"busy",task.busy);
    cJSON_AddBoolToObject(out,"success",task.ok);
    if (present) {
        cJSON_AddNumberToObject(out,"session",r.session);
        cJSON_AddNumberToObject(out,"pick",pick_band(&r));
        if (r.band) cJSON_AddNumberToObject(out,"band",r.band);
        if (r.temperature_valid) cJSON_AddNumberToObject(out,"temperature",r.temperature);
        if (r.ca_count) {
            cJSON *ca=cJSON_AddArrayToObject(out,"ca");
            if (ca) for (unsigned i=0;i<r.ca_count;i++)
                cJSON_AddItemToArray(ca,cJSON_CreateNumber(r.ca[i]));
        }
    }
    xSemaphoreGive(radio_lock);
}

static cJSON *new_row(cJSON *array)
{
    if (!array) return NULL;
    cJSON *obj=cJSON_CreateObject();
    if (!obj || !cJSON_AddItemToArray(array,obj)) { cJSON_Delete(obj); return NULL; }
    return obj;
}

static void quality_fields(cJSON *obj, const quality_t *q)
{
    cJSON_AddNumberToObject(obj,"samples",q->count);
    cJSON_AddNumberToObject(obj,"good",q->good);
    if (!q->measured) return;
    cJSON_AddNumberToObject(obj,"rsrp",q->sum/(int)q->measured);
    cJSON_AddNumberToObject(obj,"spread",q->high-q->low);
}

static void history_report(cJSON *out)
{
    cJSON *list=cJSON_AddArrayToObject(out,"carriers");
    for (int i=0;i<CARRIERS;i++) {
        const provider_t *p=&observations.carriers[i];
        if (!*p->name) continue;
        cJSON *obj=new_row(list);
        if (!obj) return;
        cJSON_AddStringToObject(obj,"name",p->name);
        quality_fields(obj,&p->quality);
    }
    list=cJSON_AddArrayToObject(out,"bands");
    for (int i=0;i<BANDS;i++) {
        const band_t *b=&observations.bands[i];
        if (!b->band) continue;
        cJSON *obj=new_row(list);
        if (!obj) return;
        cJSON_AddStringToObject(obj,"name",b->plmn);
        cJSON_AddNumberToObject(obj,"band",b->band);
        quality_fields(obj,&b->quality);
    }
    list=cJSON_AddArrayToObject(out,"cells");
    for (int i=0;i<CELL_ROWS;i++) {
        const change_t *c=&observations.changes[i];
        if (!*c->plmn) continue;
        cJSON *obj=new_row(list);
        if (!obj) return;
        cJSON_AddStringToObject(obj,"plmn",c->plmn);
        cJSON_AddNumberToObject(obj,"id",c->cell);
        cJSON_AddNumberToObject(obj,"band",c->band);
        cJSON_AddNumberToObject(obj,"at",c->at);
        int hour=best_hour(c);
        if (hour>=0) cJSON_AddNumberToObject(obj,"hour",hour);
    }
    list=cJSON_AddArrayToObject(out,"losses");
    for (int i=0;i<LOSSES;i++) {
        const loss_t *l=&observations.losses[i];
        if (!l->reason) continue;
        cJSON *obj=new_row(list);
        if (!obj) return;
        cJSON_AddStringToObject(obj,"reason",l->reason);
        cJSON_AddNumberToObject(obj,"at",l->at);
        cJSON_AddNumberToObject(obj,"seconds",l->duration);
    }
}

static void billing_report(cJSON *out)
{
    cJSON_AddNumberToObject(out,"slot",options.slot);
    cJSON_AddNumberToObject(out,"start",options.start);
    cJSON_AddNumberToObject(out,"budget",options.budget);
    cJSON_AddNumberToObject(out,"important",rb28_settings.mac_count);
    cJSON_AddNumberToObject(out,"end",options.end);
    cJSON_AddBoolToObject(out,"rollover",options.rollover);
    cJSON_AddBoolToObject(out,"autoSim",options.automatic);
    cJSON_AddBoolToObject(out,"alerts",*options.phone!=0);
    cJSON_AddBoolToObject(out,"synced",accounts.cycle && accounts.cycle==period_for(telemetry_clock(time(NULL))));
    cJSON *list=cJSON_AddArrayToObject(out,"plans");
    for (int i=0;i<2;i++) {
        const plan_t *p=&options.plans[i];
        const bill_t *b=&accounts.sim[i];
        cJSON *obj=new_row(list);
        if (!obj) return;
        cJSON_AddNumberToObject(obj,"day",p->pack[0]);
        cJSON_AddNumberToObject(obj,"night",p->pack[1]);
        cJSON_AddNumberToObject(obj,"rate",p->rate);
        cJSON_AddNumberToObject(obj,"reserve",options.reserve[i]);
        cJSON_AddNumberToObject(obj,"apnMode",options.profile[i].mode);
        cJSON_AddNumberToObject(obj,"total",b->total);
        cJSON_AddNumberToObject(obj,"dayUsed",b->used[0]);
        cJSON_AddNumberToObject(obj,"nightUsed",b->used[1]);
        cJSON_AddNumberToObject(obj,"dayCarry",options.rollover ? b->carry[0] : 0);
        cJSON_AddNumberToObject(obj,"nightCarry",options.rollover ? b->carry[1] : 0);
        cJSON_AddNumberToObject(obj,"credit",b->credits);
        double cost=(double)p->rate*((double)b->used[0]+b->used[1])/1073741824.0;
        cJSON_AddNumberToObject(obj,"cost",cost);
    }
    list=cJSON_AddArrayToObject(out,"credits");
    for (unsigned i=0;i<sizeof(accounts.credits)/sizeof(*accounts.credits);i++) {
        const credit_t *c=&accounts.credits[i];
        if (!c->kopecks) continue;
        cJSON *obj=new_row(list);
        if (!obj) return;
        cJSON_AddNumberToObject(obj,"at",c->at);
        cJSON_AddNumberToObject(obj,"slot",c->slot);
        cJSON_AddNumberToObject(obj,"kopecks",c->kopecks);
    }
}

static int whole(const cJSON *in, const char *name)
{
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(in,name);
    return cJSON_IsNumber(v) && v->valueint==v->valuedouble && v->valueint>=0 ? v->valueint : -1;
}

static esp_err_t save_options(const cJSON *in)
{
    const cJSON *plans=cJSON_GetObjectItemCaseSensitive(in,"plans");
    const cJSON *roll=cJSON_GetObjectItemCaseSensitive(in,"rollover");
    const cJSON *automatic=cJSON_GetObjectItemCaseSensitive(in,"autoSim");
    const cJSON *alerts=cJSON_GetObjectItemCaseSensitive(in,"alerts");
    const char *phone=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"phone"));
    int slot=whole(in,"slot"), start=whole(in,"start"), end=whole(in,"end");
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirm")) ||
        !cJSON_IsBool(roll) || !cJSON_IsBool(automatic) || !cJSON_IsBool(alerts) ||
        !cJSON_IsArray(plans) || cJSON_GetArraySize(plans)!=2 ||
        slot<1 || slot>2 || start<0 || end<0 || start>23 || end>23) return ESP_ERR_INVALID_ARG;
    options_t opt={.version=2,.slot=slot,.start=start,.end=end,
        .rollover=cJSON_IsTrue(roll),.automatic=cJSON_IsTrue(automatic)};
    // Keep 3.0 limits if an older client posts just the original fields.
    opt.budget=cJSON_GetObjectItemCaseSensitive(in,"budget") ?
        (uint32_t)whole(in,"budget") : options.budget;
    if (cJSON_IsTrue(alerts)) {
        if (!phone || strlen(phone)>=sizeof(opt.phone)) return ESP_ERR_INVALID_ARG;
        if (!*phone) phone=options.phone;
        if (!*phone) return ESP_ERR_INVALID_ARG;
        strcpy(opt.phone,phone);
    }
    for (int i=0;i<2;i++) {
        const cJSON *p=cJSON_GetArrayItem(plans,i);
        opt.plans[i]=(plan_t){{whole(p,"day"),whole(p,"night")},whole(p,"rate")};
        opt.reserve[i]=options.reserve[i];
        if (cJSON_GetObjectItemCaseSensitive(p,"reserve")) {
            int percent=whole(p,"reserve");
            if (percent<0 || percent>100 || (percent && !rb28_settings.mac_count))
                return ESP_ERR_INVALID_ARG;
            opt.reserve[i]=percent;
        }
        const cJSON *apn=cJSON_GetObjectItemCaseSensitive(p,"apn");
        if (!cJSON_GetObjectItemCaseSensitive(p,"apnMode") && !apn) {
            opt.profile[i]=options.profile[i];
            continue;
        }
        int mode=whole(p,"apnMode");
        const char *value=cJSON_GetStringValue(apn);
        if (mode<0 || mode>PROFILE30_AUTO || !value || strlen(value)>=sizeof(opt.profile[i].apn))
            return ESP_ERR_INVALID_ARG;
        opt.profile[i].mode=mode;
        if (mode==PROFILE30_MANUAL && !*value) value=options.profile[i].apn;
        strcpy(opt.profile[i].apn,value);
    }
    if (!valid_options(&opt)) return ESP_ERR_INVALID_ARG;
    return rb27_save_record(PLANS_KEY,&opt,sizeof(opt));
}

static esp_err_t add_credit(const cJSON *in)
{
    int slot=whole(in,"slot"), amount=whole(in,"kopecks");
    if (slot<1 || slot>2 || amount<=0 || amount>MAX_RATE) return ESP_ERR_INVALID_ARG;
    telemetry_clock_t now=telemetry_clock(time(NULL));
    if (invalid_record || !now.date || period_for(now)!=accounts.cycle ||
        accounts.sim[slot-1].credits>UINT32_MAX-amount) return ESP_ERR_INVALID_STATE;
    accounts_t before=accounts;
    accounts.sim[slot-1].credits+=amount;
    credit_t *list=accounts.credits;
    memmove(list+1,list,sizeof(accounts.credits)-sizeof(*list));
    list[0]=(credit_t){now.epoch,amount,slot};
    dirty=true;
    if (persist()) return ESP_OK;
    accounts=before;
    return ESP_FAIL;
}

esp_err_t rb27_radio_action(const char *op, const cJSON *in, cJSON *out)
{
    if (!radio_lock) return ESP_ERR_INVALID_STATE;
    if (!strcmp(op,"save")) return save_options(in);
    if (xSemaphoreTake(radio_lock,pdMS_TO_TICKS(100))!=pdTRUE) return ESP_ERR_TIMEOUT;
    esp_err_t err=ESP_ERR_INVALID_ARG;
    if (!strcmp(op,"report")) {
        billing_report(out);
        history_report(out);
        err=ESP_OK;
    } else if (!strcmp(op,"credit")) {
        err=add_credit(in);
    } else if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in,"confirm"))) {
        modem27_radio_t r;
        int session=whole(in,"session");
        if (!usb_modem_radio(&r) || session<=0 || (unsigned)session!=r.session)
            err=ESP_ERR_INVALID_STATE;
        else if (!strcmp(op,"select")) {
            int slot=whole(in,"slot");
            if (r.slot && slot==3-r.slot) err=schedule(JOB_SELECT,&r,slot);
        } else if (!strcmp(op,"pick")) {
            int band=whole(in,"band");
            if (band>0 && (unsigned)band==pick_band(&r)) err=schedule(JOB_PICK,&r,band);
        }
    }
    xSemaphoreGive(radio_lock);
    return err;
}
#endif
