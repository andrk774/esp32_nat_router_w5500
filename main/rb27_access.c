#include "sdkconfig.h"
#include <stdlib.h>
#include <stdatomic.h>
#if CONFIG_ROUTER_UNIVERSAL
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include "mbedtls/md.h"
#include "mbedtls/pk.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/x509_crt.h"
#include "web_password.h"
#include "rb27.h"
#include "rb27_access.h"

static bool otp_hmac(const uint8_t *key, const uint8_t *counter, uint8_t *digest)
{
    return !mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA1),
                            key,20,counter,8,digest);
}
#include "access28_core.h"

#define ACCESS_NS "rb_access"
#define AUDIT_CAP 20
#define RECOVERY_COUNT 8
#define ALLOW_COUNT 8
#define STAFF_COUNT 3
#define SESSION_LIMIT 12

typedef struct {
    uint8_t active, grants, salt[16], digest[32];
} staff_t;
typedef struct {
    /* Preserve the v1 prefix when reading older routers. */
    uint8_t version, otp, observer, token;
    uint8_t secret[OTP_SIZE], salt[16], password[32], bearer[32];
    uint64_t last;
    uint8_t idle, recovery_mask, fleet, allow_count;
    uint8_t codes[RECOVERY_COUNT][32];
    char allow[ALLOW_COUNT][16];
    staff_t staff[STAFF_COUNT];
    uint8_t family; // v3 only. Ignore v2 tail padding even if nonzero.
} access_t;
_Static_assert(offsetof(access_t,idle)==112,"v1 record layout");
_Static_assert(offsetof(access_t,family)==650 && sizeof(access_t)==656,"v2 record layout");

typedef struct {
    rb_role_t role;
    char token[33], ip[16];
    int64_t start, last;
    bool recovery;
} session_t;
static session_t sessions[SESSION_LIMIT], *current, *pending_owner;
static int64_t cert_expires;
static bool expiry_notified;
// The online queue is volatile and is deliberately paused during a trial.
// Preserve one critical event across that reboot in the separate access namespace.
static atomic_bool pending_notice;
static atomic_flag notice_io=ATOMIC_FLAG_INIT;
typedef struct {
    int64_t epoch;
    char ip[16], role[10], event[38];
} event_t;
typedef struct {
    uint8_t count, head;
    event_t rows[AUDIT_CAP];
} audit_t;
static audit_t audit;
static access_t cfg;
static bool ready, tls, audit_error, legacy_roles;
static rb_attempts_t attempts;
static uint8_t pending[OTP_SIZE];
static int64_t expires;

static esp_err_t read_blob(const char *name, void *dst, size_t length)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open(ACCESS_NS,NVS_READONLY,&h);
    if (err!=ESP_OK) return err;
    size_t n=length;
    err=nvs_get_blob(h,name,dst,&n);
    nvs_close(h);
    return err==ESP_OK && n!=length ? ESP_FAIL : err;
}

static esp_err_t write_blob(const char *name, const void *src, size_t length)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open(ACCESS_NS,NVS_READWRITE,&h);
    if (err!=ESP_OK) return err;
    err=src ? nvs_set_blob(h,name,src,length) : nvs_erase_key(h,name);
    if (err==ESP_OK) err=nvs_commit(h);
    nvs_close(h);
    return err;
}

void rb27_access_reset(void)
{
    pending_notice=false;
    nvs_handle_t h;
    if (nvs_open(ACCESS_NS,NVS_READWRITE,&h)==ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool valid_peer(const char *ip)
{
    if (!ip || !*ip) return false;
    for (int i=0;i<4;i++) {
        int n=0;
        const char *start=ip;
        while (*ip>='0' && *ip<='9') {
            if (ip-start>=3) return false;
            n=n*10+(*ip++-'0');
        }
        if (ip==start || n>255 || (*start=='0' && ip-start>1)) return false;
        if (i==0 && (!n || n>=224)) return false;
        if (i==3) return !*ip;
        if (*ip++!='.') return false;
    }
    return false;
}

static bool load_roles(void)
{
    size_t len=0;
    nvs_handle_t h;
    esp_err_t err=nvs_open(ACCESS_NS,NVS_READONLY,&h);
    legacy_roles=false;
    cfg=(access_t){.version=2,.idle=30};
    if (err==ESP_ERR_NVS_NOT_FOUND) return true;
    if (err!=ESP_OK) return false;
    err=nvs_get_blob(h,"roles",NULL,&len);
    bool legacy=len==offsetof(access_t,idle);
    if (err==ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(h);
        return true;
    }
    bool ok=err==ESP_OK && (legacy || len==sizeof(cfg)) &&
            nvs_get_blob(h,"roles",&cfg,&len)==ESP_OK;
    nvs_close(h);
    if (cfg.version==2) cfg.family=0;
    if (!ok || (legacy ? cfg.version!=1 : (cfg.version!=2 && cfg.version!=3)) ||
        cfg.family>cfg.token || cfg.otp>1 || cfg.observer>1 || cfg.token>1 ||
        cfg.idle<1 || cfg.idle>120 || cfg.allow_count>ALLOW_COUNT || cfg.fleet>cfg.token ||
        (cfg.recovery_mask && !cfg.otp)) return false;
    for (int i=0;i<cfg.allow_count;i++)
        if (!memchr(cfg.allow[i],0,sizeof(cfg.allow[i])) || !valid_peer(cfg.allow[i])) return false;
    for (int i=0;i<STAFF_COUNT;i++)
        if (cfg.staff[i].active>1 || cfg.staff[i].grants>7) return false;
    legacy_roles=legacy;
    cfg.version=2;
    return true;
}

bool rb_access_peer(const char *ip)
{
    if (!ready || !valid_peer(ip)) return false;
    if (!cfg.allow_count) return true;
    for (int i=0;i<cfg.allow_count;i++) if (!strcmp(ip,cfg.allow[i])) return true;
    return false;
}

void rb27_access_init(void)
{
    /* Keep access credentials separate from every settings snapshot.
     * A read error must never silently downgrade HTTPS or two-factor login. */
    ready=false;
    rb_access_logout(true);
    cert_expires=0;
    expiry_notified=false;
    tls=false;
    if (!load_roles()) return;
    esp_err_t err=read_blob("tls",NULL,sizeof(rb_tls_pair_t));
    if (err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) return;
    tls=err==ESP_OK;
    if (!tls && cfg.token) return;
    err=read_blob("audit",&audit,sizeof(audit));
    if (err!=ESP_OK || audit.head>=AUDIT_CAP || audit.count>AUDIT_CAP) {
        memset(&audit,0,sizeof(audit));
        audit_error=err!=ESP_ERR_NVS_NOT_FOUND;
    }
    for (unsigned i=0; i<AUDIT_CAP; i++) {
        event_t *row=&audit.rows[i];
        row->ip[sizeof(row->ip)-1]=0;
        row->role[sizeof(row->role)-1]=0;
        row->event[sizeof(row->event)-1]=0;
    }
    ready=true;
    pending_notice=read_blob("pending",NULL,160)==ESP_OK;
}

bool rb_access_ready(void) { return ready; }
bool rb_access_required(void)
{
    if (tls || cfg.otp || cfg.observer || cfg.token || cfg.allow_count) return true;
    for (int i=0;i<STAFF_COUNT;i++) if (cfg.staff[i].active) return true;
    return false;
}
bool rb_access_tls(void) { return tls; }
bool rb_access_totp(void) { return cfg.otp; }
bool rb_access_observer(void) { return cfg.observer; }

static esp_err_t save(access_t *next)
{
    /* An ordinary TOTP login during the first boot after an upgrade must
     * leave 2.8 able to read its own record in case OTA rolls back. */
    const size_t prefix=offsetof(access_t,idle);
    size_t extension=offsetof(access_t,family)+sizeof(cfg.family)-prefix;
    bool keep_v1=legacy_roles && !memcmp((uint8_t *)next+prefix,(uint8_t *)&cfg+prefix,extension);
    next->version=keep_v1 ? 1 : next->family ? 3 : 2;
    esp_err_t err=write_blob("roles",next,keep_v1 ? prefix : sizeof(*next));
    if (err==ESP_OK) {
        cfg=*next;
        cfg.version=2;
        legacy_roles=keep_v1;
    }
    mbedtls_platform_zeroize(next,sizeof(*next));
    return err;
}

/* X.509 timestamps are UTC even when the router uses a local time zone. */
static int64_t expiry_epoch(const mbedtls_x509_time *t)
{
    static const int prior[]={0,31,59,90,120,151,181,212,243,273,304,334};
    int y=t->year-1;
    if (y<1969 || t->mon<1 || t->mon>12) return 0;
    int leap=(t->year%4==0 && (t->year%100 || t->year%400==0));
    int days=(y-1969)*365 + y/4-y/100+y/400-477 + prior[t->mon-1]+t->day-1;
    if (t->mon>2) days+=leap;
    return days*86400LL+t->hour*3600+t->min*60+t->sec;
}

static bool cert_warning(void)
{
    int64_t now=time(NULL);
    return tls && now>=OTP_CLOCK_MIN && cert_expires<=now+30*86400;
}

void rb_access_expiry_notice(void)
{
    if (!expiry_notified && cert_warning()) {
        rb_notice("RouterBox · Проверьте срок сертификата HTTPS / Check certificate expiry");
        expiry_notified=true;
    }
}

esp_err_t rb_access_pair(rb_tls_pair_t *pair)
{
    esp_err_t err=read_blob("tls",pair,sizeof(*pair));
    if (err!=ESP_OK || !memchr(pair->key,0,sizeof(pair->key)) ||
        !memchr(pair->cert,0,sizeof(pair->cert))) return ESP_FAIL;
    mbedtls_x509_crt chain;
    mbedtls_x509_crt_init(&chain);
    int result=mbedtls_x509_crt_parse(&chain,(const uint8_t *)pair->cert,strlen(pair->cert)+1);
    if (!result) cert_expires=expiry_epoch(&chain.valid_to);
    mbedtls_x509_crt_free(&chain);
    return result ? ESP_FAIL : ESP_OK;
}

static void record(const char *ip, const char *role, const char *module, const char *op, bool persist)
{
    event_t *row=&audit.rows[audit.head];
    int64_t now=time(NULL);
    *row=(event_t){.epoch=now>=OTP_CLOCK_MIN ? now : 0};
    snprintf(row->ip,sizeof(row->ip),"%s",ip);
    snprintf(row->role,sizeof(row->role),"%s",role);
    snprintf(row->event,sizeof(row->event),"%s%s%s",module,*module?".":"",op);
    audit.head=(audit.head+1)%AUDIT_CAP;
    if (audit.count<AUDIT_CAP) audit.count++;
    if (persist) audit_error=write_blob("audit",&audit,sizeof(audit))!=ESP_OK;
}

void rb_access_audit(const char *ip, const char *role, const char *module, const char *op)
{
    /* Only known successful operations, never a URL, a query or a body. */
    if (!op || !module) return;
    record(ip,role,module,op,true);
    const char *label=NULL;
    if ((!strcmp(module,"access") && strcmp(op,"begin")) || !strcmp(op,"password") ||
        !strcmp(op,"issue") || !strcmp(op,"revoke") || !strcmp(op,"portal"))
        label="Управление доступом / Access";
    else if (!strcmp(module,"update")) label="Обновление / Firmware";
    else if (!strcmp(op,"applySettings") || !strcmp(op,"scheduleSettings") || !strcmp(op,"cancelSettings") ||
             !strcmp(op,"save") || !strcmp(op,"restore") || !strcmp(op,"wizard") ||
             !strcmp(op,"policy") || !strcmp(op,"restartModem") || !strcmp(op,"restart") ||
             !strcmp(module,"web"))
        label="Управление роутером / Router";
    if (label) {
        char message[160]={0};
        snprintf(message,sizeof(message),"RouterBox · %s · %.24s.%.24s · %.9s",label,module,op,role);
        if (rb_trial_pending() && !atomic_flag_test_and_set(&notice_io)) {
            bool saved=write_blob("pending",message,sizeof(message))==ESP_OK;
            if (saved) pending_notice=true;
            atomic_flag_clear(&notice_io);
            if (saved) return;
        }
        rb_notice(message);
    }
}

void rb_access_flush_notice(void)
{
    if (!pending_notice || rb_trial_pending() || atomic_flag_test_and_set(&notice_io)) return;
    char message[160];
    if (read_blob("pending",message,sizeof(message))==ESP_OK &&
        memchr(message,0,sizeof(message)) && !rb_trial_pending() &&
        write_blob("pending",NULL,0)==ESP_OK) {
        pending_notice=false;
        rb_notice(message);
    }
    atomic_flag_clear(&notice_io);
}

unsigned rb_access_retry(const char *ip)
{
    int64_t now=esp_timer_get_time()/1000000;
    rb_attempt_t *slot=attempt_slot(&attempts,ip,now);
    if (!slot) return 60;
    return slot->until>now ? (unsigned)(slot->until-now) : 0;
}

void rb_access_login(const char *ip, const char *role, bool success)
{
    int64_t now=esp_timer_get_time()/1000000;
    bool blocked=attempt_result(attempt_slot(&attempts,ip,now),now,success);
    /* Keep failures in RAM until the next successful configuration write.
     * An unauthenticated request must not wear out flash. */
    record(ip,role,"",success ? "login" : blocked ? "blocked" : "denied",success);
}

static bool derive(const char *pass, const uint8_t salt[16], uint8_t digest[32])
{
    return !mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,(const unsigned char *)pass,
                        strlen(pass),salt,16,20000,32,digest);
}

/* A failed derivation rejects both login and password-reuse checks. */
static bool check_password(const char *pass, const uint8_t salt[16],
                           const uint8_t expected[32], bool require_match)
{
    uint8_t digest[32];
    bool ok=derive(pass,salt,digest) &&
            constant_equal(expected,digest,sizeof(digest))==require_match;
    mbedtls_platform_zeroize(digest,sizeof(digest));
    return ok;
}

bool rb_access_distinct(const char *pass)
{
    if (cfg.observer && !check_password(pass,cfg.salt,cfg.password,false)) return false;
    for (int i=0;i<STAFF_COUNT;i++) {
        staff_t *s=&cfg.staff[i];
        if (s->active && !check_password(pass,s->salt,s->digest,false)) return false;
    }
    return true;
}

static bool hash_code(const char *value, uint8_t digest[32])
{
    return !mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                       (const uint8_t *)value,20,digest);
}

/* Modify a private copy. A session can be issued only after the NVS commit. */
static bool second_factor(access_t *next, const char *code)
{
    if (!code) return false;
    if (strlen(code)==6) {
        next->last=otp_step(cfg.secret,cfg.last,time(NULL),code);
        return next->last!=0;
    }
    if (strlen(code)!=20) return false;
    char lower[20];
    for (int i=0;i<20;i++)
        lower[i]=code[i]>='A' && code[i]<='F' ? code[i]+('a'-'A') : code[i];
    uint8_t digest[32];
    bool ok=hash_code(lower,digest);
    mbedtls_platform_zeroize(lower,sizeof(lower));
    if (!ok) return false;
    uint8_t used=0;
    for (int i=0;i<RECOVERY_COUNT;i++)
        if (constant_equal(digest,cfg.codes[i],sizeof(digest))) used|=1u<<i;
    mbedtls_platform_zeroize(digest,sizeof(digest));
    if (!(used & cfg.recovery_mask)) return false;
    next->recovery_mask&=~used;
    return true;
}

bool rb_access_check(bool observer, const char *password, const char *code)
{
    if (!ready || !is_web_password_set() || !password || !*password) return false;
    if (observer) return cfg.observer && check_password(password,cfg.salt,cfg.password,true);
    if (!verify_web_password(password)) return false;
    if (!cfg.otp) return true;
    access_t next=cfg;
    if (!second_factor(&next,code)) {
        mbedtls_platform_zeroize(&next,sizeof(next));
        return false;
    }
    return save(&next)==ESP_OK;
}

bool rb_access_staff(int id)
{
    return ready && id>=1 && id<=STAFF_COUNT && cfg.staff[id-1].active;
}

const char *rb_access_role(rb_role_t role)
{
    static const char *const names[]={"unknown","admin","observer","staff1","staff2","staff3"};
    return names[(unsigned)role<=RB_STAFF3 ? role : RB_NONE];
}

bool rb_access_granted(rb_role_t role, const char *action)
{
    if (!action || role<RB_STAFF1 || role>RB_STAFF3) return false;
    staff_t *s=&cfg.staff[role-RB_STAFF1];
    unsigned grant=!strcmp(action,"diagnose") ? 1 : !strcmp(action,"restartModem") ? 2 :
                   !strcmp(action,"balanceOnly") ? 4 : 0;
    return ready && s->active && (s->grants & grant);
}

static void discard(session_t *s)
{
    if (s==current) current=NULL;
    if (s==pending_owner) rb_access_cancel();
    mbedtls_platform_zeroize(s,sizeof(*s));
}

void rb_access_logout(bool all)
{
    if (all) {
        for (int i=0;i<SESSION_LIMIT;i++) discard(&sessions[i]);
        rb_access_cancel();
    } else if (current) discard(current);
}

static void prune(int64_t now)
{
    for (int i=0;i<SESSION_LIMIT;i++) {
        session_t *s=&sessions[i];
        if (s->role && (now-s->last>=cfg.idle*60000000LL ||
                        now-s->start>=RB_ACCESS_MAX_AGE_SEC*1000000LL || !rb_access_peer(s->ip)))
            discard(s);
    }
}

rb_role_t rb_access_resume(const char *token, const char *ip, bool activity)
{
    current=NULL;
    int64_t now=esp_timer_get_time();
    prune(now);
    if (!token || strlen(token)!=32 || !rb_access_peer(ip)) return RB_NONE;
    for (int i=0;i<SESSION_LIMIT;i++) {
        session_t *s=&sessions[i];
        if (s->role && constant_equal(s->token,token,32) && !strcmp(s->ip,ip)) current=s;
    }
    if (!current) return RB_NONE;
    if (activity) current->last=now;
    return current->role;
}

static void random_hex(char *out,const uint8_t *random,size_t n)
{
    static const char alphabet[]="0123456789abcdef";
    for (size_t i=0;i<n;i++) {
        *out++=alphabet[random[i]>>4];
        *out++=alphabet[random[i]&15];
    }
    *out=0;
}

rb_role_t rb_access_signin(const char *name, const char *ip, const char *pass,
                          const char *code, char token[33])
{
    current=NULL;
    if (!rb_access_peer(ip) || !is_web_password_set() || !pass || !*pass || !name)
        return RB_NONE;
    rb_role_t role=RB_NONE;
    for (int i=RB_ADMIN;i<=RB_STAFF3;i++)
        if (!strcmp(name,rb_access_role(i))) role=i;
    if (role==RB_NONE) return RB_NONE;
    if (role>=RB_STAFF1) {
        staff_t *s=&cfg.staff[role-RB_STAFF1];
        if (!s->active || !check_password(pass,s->salt,s->digest,true)) return RB_NONE;
    } else if (!rb_access_check(role==RB_OBSERVER,pass,code)) return RB_NONE;

    /* Reserve independent slots so lower-privilege logins cannot displace
     * an administrator. Four admins, two observers and two per employee. */
    int64_t now=esp_timer_get_time();
    prune(now);
    int first=role==RB_ADMIN ? 0 : 4+2*(role-RB_OBSERVER);
    int end=first+(role==RB_ADMIN ? 4 : 2);
    session_t *slot=&sessions[first];
    for (int i=first;i<end;i++) {
        if (!sessions[i].role) { slot=&sessions[i]; break; }
        if (sessions[i].last<slot->last) slot=&sessions[i];
    }
    discard(slot);
    uint8_t bytes[16];
    esp_fill_random(bytes,sizeof(bytes));
    random_hex(token,bytes,sizeof(bytes));
    mbedtls_platform_zeroize(bytes,sizeof(bytes));
    slot->role=role;
    slot->last=slot->start=now;
    strcpy(slot->token,token);
    strcpy(slot->ip,ip);
    slot->recovery=role==RB_ADMIN && cfg.otp && code && strlen(code)==20;
    if (slot->recovery) rb_access_audit(ip,"admin","access","recovered");
    current=slot;
    return role;
}

static bool hash_token(const char *value, uint8_t hash[32])
{
    return !mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                       (const uint8_t *)value,64,hash);
}

bool rb_access_bearer(const char *value)
{
    uint8_t digest[32];
    bool ok=ready && tls && cfg.token && value && !strncmp(value,"Bearer ",7) &&
            strlen(value)==71 && hash_token(value+7,digest) &&
            constant_equal(digest,cfg.bearer,sizeof(digest));
    mbedtls_platform_zeroize(digest,sizeof(digest));
    return ok;
}

static const char *field(const cJSON *in, const char *name)
{
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,name));
}

/* Companion capabilities are independent of browser admin sessions. */
bool rb_access_allowed(bool extra, const cJSON *request)
{
    const char *op=field(request,extra?"op":"action");
    if (!op) return false;
    int count=cJSON_GetArraySize(request);
    if (extra) {
        const char *module=field(request,"module");
        if (module && !strcmp(module,"family")) {
            const char *id=field(request,"id");
            return ready && tls && cfg.token && cfg.family && count==4 && !strcmp(op,"answer") &&
                   id && strlen(id)==16 && strspn(id,"0123456789abcdef")==16 &&
                   cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(request,"approve"));
        }
        if (module && !strcmp(module,"update")) {
            const char *tag=field(request,"tag");
            return ready && tls && cfg.token && cfg.fleet && count==4 && !strcmp(op,"install") &&
                   tag && tag[0]=='v' && tag[1]>='0' && tag[1]<='9' &&
                   cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(request,"allowUnsigned")) &&
                   rb28_update_permitted(false);
        }
        return module && count==2 &&
            ((!strcmp(module,"system") && (!strcmp(op,"allowOnce") || !strcmp(op,"restart"))) ||
             (!strcmp(module,"modem") && !strcmp(op,"balanceOnly")));
    }
    if (!strcmp(op,"policy"))
        return count==3 && field(request,"mac") &&
               cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(request,"blocked"));
    return count==1 && (!strcmp(op,"diagnose") || !strcmp(op,"restartModem"));
}

static void restrict_fields(cJSON *obj, const char *const *names)
{
    cJSON *item=obj ? obj->child : NULL;
    while (item) {
        cJSON *next=item->next;
        const char *const *key=names;
        while (*key && (!item->string || strcmp(*key,item->string))) key++;
        if (!*key) cJSON_Delete(cJSON_DetachItemViaPointer(obj,item));
        item=next;
    }
}

void rb_access_limit_status(bool extra, cJSON *root)
{
    if (extra) {
        bool family=ready && tls && cfg.token && cfg.family;
        restrict_fields(root,(const char *[]){"hardware","modem","update","health","sensors",
            family?"family":NULL,NULL});
        cJSON *group=cJSON_GetObjectItemCaseSensitive(root,"family");
        restrict_fields(group,(const char *[]){"requests",NULL});
        cJSON *request;
        cJSON_ArrayForEach(request,cJSON_GetObjectItemCaseSensitive(group,"requests"))
            restrict_fields(request,(const char *[]){"id","profile","minutes","left",NULL});
        cJSON *update=cJSON_GetObjectItemCaseSensitive(root,"update");
        restrict_fields(update,(const char *[]){"stage","version","progress","busy","policy",NULL});
        if (update) cJSON_AddBoolToObject(update,"fleet",cfg.fleet);
        restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"health"),
            (const char *[]){"heapMin","heapFree","heapTrend","natUsed","natCapacity","jitter",
                "voltage","crashes","boots","resets","uptime","flap","integrity","loadMs","baselineMs",NULL});
        cJSON *sensors=cJSON_GetObjectItemCaseSensitive(root,"sensors");
        bool gps=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(sensors,"shareGps"));
        restrict_fields(sensors,(const char *[]){"caseOpen","espC","espHumidityPct","espBatteryPct",
            "bleC","bleHumidityPct","bleBatteryPct","rtuValue",
            gps?"lat":NULL,gps?"lon":NULL,gps?"speedKmh":NULL,NULL});
        restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"hardware"),
            (const char *[]){"mains","chargePct","battery","ambientC","humidityPct","mv","ma",
                "batteryMv","wh","powerW","runtimeMin","sag","sagCount",NULL});
        restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"modem"),
            (const char *[]){"rsrp","rsrq","sinr",NULL});
        return;
    }
    restrict_fields(root,(const char *[]){"quality","ota","internet","wanVerified","clients","policies","uptime","mode",
        "traffic","mobileBlocked","roamingBlocked","rssi","outages","settings","version",NULL});
    restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"settings"),
        (const char *[]){"mode","backup","watchdog","adblock","smart","mobileLimit",NULL});
    cJSON *quality;
    cJSON_ArrayForEach(quality,cJSON_GetObjectItemCaseSensitive(root,"quality"))
        restrict_fields(quality,(const char *[]){"mode","latency","loss","failedChecks","stability","samples","up",NULL});
    cJSON *client;
    cJSON_ArrayForEach(client,cJSON_GetObjectItemCaseSensitive(root,"clients"))
        restrict_fields(client,(const char *[]){"mac","rx","tx",NULL});
    cJSON *policy;
    cJSON_ArrayForEach(policy,cJSON_GetObjectItemCaseSensitive(root,"policies"))
        restrict_fields(policy,(const char *[]){"mac","blocked",NULL});
}

void rb_access_cancel(void)
{
    pending_owner=NULL;
    expires=0;
    mbedtls_platform_zeroize(pending,sizeof(pending));
}

static bool recovered(void)
{
    return current && current->role==RB_ADMIN && current->recovery &&
           esp_timer_get_time()-current->start<300000000;
}

static void security_status(cJSON *out)
{
    int64_t now=esp_timer_get_time();
    prune(now);
    cJSON_AddNumberToObject(out,"idle",cfg.idle);
    cJSON_AddBoolToObject(out,"fleet",cfg.fleet);
    cJSON_AddBoolToObject(out,"family",cfg.family);
    cJSON_AddBoolToObject(out,"recovered",recovered());
    if (tls) {
        cJSON_AddNumberToObject(out,"certExpires",cert_expires);
        cJSON_AddBoolToObject(out,"certWarning",cert_warning());
    }
    int left=0;
    for (int i=0;i<RECOVERY_COUNT;i++) left+=(cfg.recovery_mask>>i)&1;
    cJSON_AddNumberToObject(out,"remaining",left);
    cJSON *peers=cJSON_AddArrayToObject(out,"allow");
    if (peers) for (int i=0;i<cfg.allow_count;i++)
        cJSON_AddItemToArray(peers,cJSON_CreateString(cfg.allow[i]));
    cJSON *users=cJSON_AddArrayToObject(out,"staff");
    if (users) for (int i=0;i<STAFF_COUNT;i++) {
        if (!cfg.staff[i].active) continue;
        cJSON *user=cJSON_CreateObject();
        if (!user) break;
        cJSON_AddItemToArray(users,user);
        cJSON_AddNumberToObject(user,"id",i+1);
        cJSON_AddNumberToObject(user,"grants",cfg.staff[i].grants);
    }
    cJSON *list=cJSON_AddArrayToObject(out,"sessions");
    if (list) for (int i=0;i<SESSION_LIMIT;i++) {
        const session_t *s=&sessions[i];
        if (!s->role) continue;
        cJSON *entry=cJSON_CreateObject();
        if (!entry) break;
        cJSON_AddItemToArray(list,entry);
        cJSON_AddStringToObject(entry,"role",rb_access_role(s->role));
        cJSON_AddStringToObject(entry,"ip",s->ip);
        cJSON_AddBoolToObject(entry,"current",current==s);
        cJSON_AddNumberToObject(entry,"age",(now-s->start)/1000000);
        cJSON_AddNumberToObject(entry,"idle",(now-s->last)/1000000);
    }
}

void rb27_access_status(cJSON *out)
{
    if (esp_timer_get_time()>=expires) rb_access_cancel();
    security_status(out);
    cJSON_AddBoolToObject(out,"tls",tls);
    cJSON_AddBoolToObject(out,"totp",cfg.otp);
    cJSON_AddBoolToObject(out,"clock",time(NULL)>=OTP_CLOCK_MIN);
    cJSON_AddBoolToObject(out,"observer",cfg.observer);
    cJSON_AddBoolToObject(out,"token",cfg.token);
    cJSON_AddBoolToObject(out,"auditError",audit_error);
    cJSON *log=cJSON_AddArrayToObject(out,"events");
    if (!log) return;
    for (unsigned i=1;i<=audit.count;i++) {
        const event_t *e=&audit.rows[(audit.head+AUDIT_CAP-i)%AUDIT_CAP];
        cJSON *entry=cJSON_CreateObject();
        if (!entry) break;
        cJSON_AddItemToArray(log,entry);
        cJSON_AddNumberToObject(entry,"at",e->epoch);
        cJSON_AddStringToObject(entry,"ip",e->ip);
        cJSON_AddStringToObject(entry,"role",e->role);
        cJSON_AddStringToObject(entry,"event",e->event);
    }
}

static int rng(void *ctx, unsigned char *buf, size_t len)
{
    esp_fill_random(buf,len);
    return 0;
}

static esp_err_t store_pair(const char *cert, const char *key)
{
    if (!cert || !key || strlen(cert)>=sizeof(((rb_tls_pair_t *)0)->cert) ||
        strlen(key)>=sizeof(((rb_tls_pair_t *)0)->key)) return ESP_ERR_INVALID_ARG;
    mbedtls_x509_crt chain;
    mbedtls_pk_context parsed;
    mbedtls_x509_crt_init(&chain);
    mbedtls_pk_init(&parsed);
    bool ok=!mbedtls_x509_crt_parse(&chain,(const uint8_t *)cert,strlen(cert)+1) &&
            !mbedtls_pk_parse_key(&parsed,(const uint8_t *)key,strlen(key)+1,NULL,0,rng,NULL) &&
            ((mbedtls_pk_can_do(&parsed,MBEDTLS_PK_ECDSA) && mbedtls_pk_get_bitlen(&parsed)==256) ||
             (mbedtls_pk_can_do(&parsed,MBEDTLS_PK_RSA) && mbedtls_pk_get_bitlen(&parsed)>=2048)) &&
            !mbedtls_pk_check_pair(&chain.pk,&parsed,rng,NULL);
    mbedtls_pk_free(&parsed);
    mbedtls_x509_crt_free(&chain);
    if (!ok) return ESP_ERR_INVALID_ARG;
    rb_tls_pair_t *pair=calloc(1,sizeof(*pair));
    if (!pair) return ESP_ERR_NO_MEM;
    strcpy(pair->cert,cert);
    strcpy(pair->key,key);
    esp_err_t err=write_blob("tls",pair,sizeof(*pair));
    mbedtls_platform_zeroize(pair,sizeof(*pair));
    free(pair);
    return err;
}

static esp_err_t issue_token(cJSON *out)
{
    uint8_t random[32];
    char text[65];
    esp_fill_random(random,sizeof(random));
    random_hex(text,random,sizeof(random));
    access_t next=cfg;
    next.fleet=next.family=0;
    next.token=1;
    esp_err_t err=hash_token(text,next.bearer) ? save(&next) : ESP_FAIL;
    if (err==ESP_OK && !cJSON_AddStringToObject(out,"token",text)) err=ESP_ERR_NO_MEM;
    mbedtls_platform_zeroize(&next,sizeof(next));
    mbedtls_platform_zeroize(random,sizeof(random));
    mbedtls_platform_zeroize(text,sizeof(text));
    return err;
}

static esp_err_t issue_codes(access_t *next,cJSON *out)
{
    char text[RECOVERY_COUNT*21];
    uint8_t random[RECOVERY_COUNT*10];
    esp_fill_random(random,sizeof(random));
    bool ok=true;
    for (int i=0;i<RECOVERY_COUNT;i++) {
        char *start=text+i*21;
        if (i) start[-1]='\n';
        random_hex(start,random+i*10,10);
        if (!hash_code(start,next->codes[i])) ok=false;
        for (int j=0;j<i;j++) if (constant_equal(start,text+j*21,20)) ok=false;
    }
    next->recovery_mask=0xff;
    /* Reserve the response before replacing the old code set. */
    cJSON *result=ok ? cJSON_AddStringToObject(out,"codes",text) : NULL;
    esp_err_t err=!ok ? ESP_FAIL : !result ? ESP_ERR_NO_MEM : save(next);
    if (err!=ESP_OK && result) {
        mbedtls_platform_zeroize(result->valuestring,sizeof(text));
        cJSON_DeleteItemFromObjectCaseSensitive(out,"codes");
    }
    mbedtls_platform_zeroize(random,sizeof(random));
    mbedtls_platform_zeroize(text,sizeof(text));
    return err;
}

static bool bounded(const cJSON *in,const char *key,int min,int max,int *out)
{
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(in,key);
    if (!cJSON_IsNumber(v) || v->valueint!=v->valuedouble || v->valueint<min || v->valueint>max)
        return false;
    *out=v->valueint;
    return true;
}

static bool security_change(access_t *next,const cJSON *in)
{
    const cJSON *ips=cJSON_GetObjectItemCaseSensitive(in,"allow");
    int idle;
    if (!current || current->role!=RB_ADMIN || !bounded(in,"idle",1,120,&idle) ||
        !cJSON_IsArray(ips) || cJSON_GetArraySize(ips)>ALLOW_COUNT) return false;
    next->idle=idle;
    next->allow_count=0;
    memset(next->allow,0,sizeof(next->allow));
    bool includes_self=false;
    const cJSON *v;
    cJSON_ArrayForEach(v,ips) {
        const char *ip=cJSON_GetStringValue(v);
        if (!valid_peer(ip)) return false;
        for (int i=0;i<next->allow_count;i++) if (!strcmp(ip,next->allow[i])) return false;
        if (!strcmp(ip,current->ip)) includes_self=true;
        strcpy(next->allow[next->allow_count++],ip);
    }
    return !next->allow_count || includes_self;
}

static bool new_password(const char *pass)
{
    return pass && strlen(pass)>=12 && strlen(pass)<=63 &&
           !verify_web_password(pass) && rb_access_distinct(pass);
}

static esp_err_t update_roles(const char *op,const cJSON *in,cJSON *out,access_t *next)
{
    rb_role_t reset=RB_NONE;
    if (!strcmp(op,"totp")) {
        if (cfg.otp || current!=pending_owner || esp_timer_get_time()>=expires)
            return ESP_ERR_INVALID_STATE;
        next->last=otp_step(pending,0,time(NULL),field(in,"code"));
        if (!next->last) return ESP_ERR_INVALID_ARG;
        next->otp=1;
        memcpy(next->secret,pending,sizeof(pending));
        rb_access_cancel();
        reset=RB_ADMIN;
    } else if (!strcmp(op,"totpOff") || !strcmp(op,"recovery")) {
        if (!cfg.otp || (!recovered() && !second_factor(next,field(in,"code"))))
            return ESP_ERR_INVALID_ARG;
        if (!strcmp(op,"totpOff")) {
            next->otp=next->recovery_mask=0;
            next->last=0;
            memset(next->secret,0,sizeof(next->secret));
            memset(next->codes,0,sizeof(next->codes));
        }
        reset=RB_ADMIN;
    } else if (!strcmp(op,"security")) {
        if (!security_change(next,in)) return ESP_ERR_INVALID_ARG;
    } else if (!strcmp(op,"observer")) {
        const char *pass=field(in,"password");
        if (!new_password(pass)) return ESP_ERR_INVALID_ARG;
        next->observer=1;
        esp_fill_random(next->salt,sizeof(next->salt));
        if (!derive(pass,next->salt,next->password)) return ESP_FAIL;
        reset=RB_OBSERVER;
    } else if (!strcmp(op,"observerOff")) {
        next->observer=0;
        memset(next->salt,0,sizeof(next->salt));
        memset(next->password,0,sizeof(next->password));
        reset=RB_OBSERVER;
    } else if (!strcmp(op,"staff") || !strcmp(op,"staffOff")) {
        int id,grants;
        if (!bounded(in,"id",1,STAFF_COUNT,&id)) return ESP_ERR_INVALID_ARG;
        staff_t *s=&next->staff[id-1];
        if (!strcmp(op,"staffOff")) memset(s,0,sizeof(*s));
        else {
            const char *pass=field(in,"password");
            if (!bounded(in,"grants",0,7,&grants) || !pass) return ESP_ERR_INVALID_ARG;
            if (*pass) {
                if (!new_password(pass)) return ESP_ERR_INVALID_ARG;
                esp_fill_random(s->salt,sizeof(s->salt));
                if (!derive(pass,s->salt,s->digest)) return ESP_FAIL;
                s->active=1;
            } else if (!s->active) return ESP_ERR_INVALID_ARG;
            s->grants=grants;
        }
        reset=RB_STAFF1+id-1;
    } else if (!strcmp(op,"fleet") || !strcmp(op,"family")) {
        const cJSON *enabled=cJSON_GetObjectItemCaseSensitive(in,"enabled");
        if (!cJSON_IsBool(enabled)) return ESP_ERR_INVALID_ARG;
        if (!tls || !cfg.token) return ESP_ERR_INVALID_STATE;
        if (!strcmp(op,"family")) next->family=cJSON_IsTrue(enabled);
        else {
            if (cJSON_IsTrue(enabled) && !rb28_update_permitted(false)) return ESP_ERR_INVALID_STATE;
            next->fleet=cJSON_IsTrue(enabled);
        }
    } else if (!strcmp(op,"revoke")) {
        next->token=next->fleet=next->family=0;
        memset(next->bearer,0,sizeof(next->bearer));
    } else return ESP_ERR_INVALID_ARG;
    esp_err_t err=reset==RB_ADMIN && next->otp ? issue_codes(next,out) : save(next);
    if (err==ESP_OK) {
        if (reset) {
            for (int i=0;i<SESSION_LIMIT;i++)
                if (&sessions[i]!=current && sessions[i].role==reset) discard(&sessions[i]);
            if (reset==RB_ADMIN && current) current->recovery=false;
        }
        prune(esp_timer_get_time());
    }
    return err;
}

esp_err_t rb27_access_action(const char *op, const cJSON *in, cJSON *out)
{
    if (!ready || !is_web_password_set()) return ESP_ERR_INVALID_STATE;
    if (!strcmp(op,"tls") || !strcmp(op,"tlsOff")) {
        bool enable=!strcmp(op,"tls");
        if (!enable && (!tls || cfg.token)) return ESP_ERR_INVALID_STATE;
        esp_err_t err=enable ? store_pair(field(in,"cert"),field(in,"key")) :
                               write_blob("tls",NULL,0);
        if (err==ESP_OK) rb27_request_reboot();
        return err;
    }
    if (!strcmp(op,"token")) return tls ? issue_token(out) : ESP_ERR_INVALID_STATE;
    if (!strcmp(op,"logoutAll")) {
        rb_access_logout(true);
        return ESP_OK;
    }
    if (!strcmp(op,"begin")) {
        if (cfg.otp || time(NULL)<OTP_CLOCK_MIN ||
            (esp_timer_get_time()<expires && pending_owner!=current)) return ESP_ERR_INVALID_STATE;
        char secret[33];
        esp_fill_random(pending,sizeof(pending));
        otp_base32(pending,secret);
        pending_owner=current;
        expires=esp_timer_get_time()+300000000;
        bool ok=cJSON_AddStringToObject(out,"secret",secret)!=NULL;
        mbedtls_platform_zeroize(secret,sizeof(secret));
        return ok ? ESP_OK : ESP_ERR_NO_MEM;
    }
    access_t next=cfg;
    esp_err_t err=update_roles(op,in,out,&next);
    mbedtls_platform_zeroize(&next,sizeof(next));
    return err;
}
#endif
