#include "sdkconfig.h"
#include <stdlib.h>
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
typedef struct {
    uint8_t version, otp, observer, token;
    uint8_t secret[OTP_SIZE], salt[16], password[32], bearer[32];
    uint64_t last;
} access_t;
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
static bool ready, tls, audit_error;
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
    nvs_handle_t h;
    if (nvs_open(ACCESS_NS,NVS_READWRITE,&h)==ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
}

void rb27_access_init(void)
{
    /* Keep access credentials separate from every settings snapshot.
     * A read error must never silently downgrade HTTPS or two-factor login. */
    ready=false;
    esp_err_t err=read_blob("roles",&cfg,sizeof(cfg));
    if (err==ESP_ERR_NVS_NOT_FOUND) cfg=(access_t){.version=1};
    else if (err!=ESP_OK || cfg.version!=1) return;
    err=read_blob("tls",NULL,sizeof(rb_tls_pair_t));
    if (err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) return;
    tls=err==ESP_OK;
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
}

bool rb_access_ready(void) { return ready; }
bool rb_access_required(void) { return tls || cfg.otp || cfg.observer || cfg.token; }
bool rb_access_tls(void) { return tls; }
bool rb_access_totp(void) { return cfg.otp; }
bool rb_access_observer(void) { return cfg.observer; }

static esp_err_t save(access_t *next)
{
    esp_err_t err=write_blob("roles",next,sizeof(*next));
    if (err==ESP_OK) cfg=*next;
    mbedtls_platform_zeroize(next,sizeof(*next));
    return err;
}

esp_err_t rb_access_pair(rb_tls_pair_t *pair)
{
    esp_err_t err=read_blob("tls",pair,sizeof(*pair));
    if (err!=ESP_OK || !memchr(pair->key,0,sizeof(pair->key)) ||
        !memchr(pair->cert,0,sizeof(pair->cert))) return ESP_FAIL;
    return ESP_OK;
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
    if (op && module) record(ip,role,module,op,true);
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

bool rb_access_check(bool observer, const char *password, const char *code)
{
    if (!ready || !is_web_password_set() || !password || !*password) return false;
    if (observer) {
        uint8_t digest[32];
        bool ok=cfg.observer && derive(password,cfg.salt,digest) &&
                constant_equal(cfg.password,digest,sizeof(digest));
        mbedtls_platform_zeroize(digest,sizeof(digest));
        return ok;
    }
    if (!verify_web_password(password)) return false;
    if (!cfg.otp) return true;
    uint64_t step=otp_step(cfg.secret,cfg.last,time(NULL),code);
    if (!step) return false;
    access_t next=cfg;
    next.last=step;
    return save(&next)==ESP_OK;
}

static bool hash_token(const char *value, uint8_t hash[32])
{
    return !mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                       (const uint8_t *)value,64,hash);
}

bool rb_access_bearer(const char *value)
{
    uint8_t digest[32];
    return ready && tls && cfg.token && value && !strncmp(value,"Bearer ",7) &&
           strlen(value)==71 && hash_token(value+7,digest) &&
           constant_equal(digest,cfg.bearer,sizeof(digest));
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
        restrict_fields(root,(const char *[]){"hardware","modem",NULL});
        restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"hardware"),
            (const char *[]){"mains","chargePct","battery",NULL});
        restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"modem"),
            (const char *[]){"rsrp","rsrq","sinr",NULL});
        return;
    }
    restrict_fields(root,(const char *[]){"internet","clients","policies","uptime","mode",
        "traffic","mobileBlocked","roamingBlocked","rssi","outages","settings","version",NULL});
    restrict_fields(cJSON_GetObjectItemCaseSensitive(root,"settings"),
        (const char *[]){"mode","backup","watchdog","adblock","smart","mobileLimit",NULL});
    cJSON *client;
    cJSON_ArrayForEach(client,cJSON_GetObjectItemCaseSensitive(root,"clients"))
        restrict_fields(client,(const char *[]){"mac","rx","tx",NULL});
    cJSON *policy;
    cJSON_ArrayForEach(policy,cJSON_GetObjectItemCaseSensitive(root,"policies"))
        restrict_fields(policy,(const char *[]){"mac","blocked",NULL});
}

void rb_access_cancel(void)
{
    expires=0;
    mbedtls_platform_zeroize(pending,sizeof(pending));
}

void rb27_access_status(cJSON *out)
{
    if (esp_timer_get_time()>=expires) rb_access_cancel();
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
    for (unsigned i=0; i<32; i++) snprintf(text+2*i,3,"%02x",random[i]);
    access_t next=cfg;
    next.token=1;
    esp_err_t err=hash_token(text,next.bearer) ? save(&next) : ESP_FAIL;
    if (err==ESP_OK && !cJSON_AddStringToObject(out,"token",text)) err=ESP_ERR_NO_MEM;
    mbedtls_platform_zeroize(random,sizeof(random));
    mbedtls_platform_zeroize(text,sizeof(text));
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
    if (!strcmp(op,"begin")) {
        if (cfg.otp || time(NULL)<OTP_CLOCK_MIN) return ESP_ERR_INVALID_STATE;
        char secret[33];
        esp_fill_random(pending,sizeof(pending));
        otp_base32(pending,secret);
        expires=esp_timer_get_time()+300000000;
        bool ok=cJSON_AddStringToObject(out,"secret",secret)!=NULL;
        mbedtls_platform_zeroize(secret,sizeof(secret));
        return ok ? ESP_OK : ESP_ERR_NO_MEM;
    }
    access_t next=cfg;
    if (!strcmp(op,"totp")) {
        if (cfg.otp || esp_timer_get_time()>=expires) return ESP_ERR_INVALID_STATE;
        next.last=otp_step(pending,0,time(NULL),field(in,"code"));
        if (!next.last) return ESP_ERR_INVALID_ARG;
        next.otp=1;
        memcpy(next.secret,pending,sizeof(pending));
        rb_access_cancel();
    } else if (!strcmp(op,"totpOff")) {
        if (!cfg.otp || !otp_step(cfg.secret,cfg.last,time(NULL),field(in,"code")))
            return ESP_ERR_INVALID_ARG;
        next.otp=0;
        next.last=0;
        memset(next.secret,0,sizeof(next.secret));
    } else if (!strcmp(op,"observer")) {
        const char *pass=field(in,"password");
        if (!pass || strlen(pass)<12 || strlen(pass)>63 || verify_web_password(pass))
            return ESP_ERR_INVALID_ARG;
        next.observer=1;
        esp_fill_random(next.salt,sizeof(next.salt));
        if (!derive(pass,next.salt,next.password)) return ESP_FAIL;
    } else if (!strcmp(op,"observerOff")) {
        next.observer=0;
        memset(next.salt,0,sizeof(next.salt));
        memset(next.password,0,sizeof(next.password));
    } else if (!strcmp(op,"revoke")) {
        next.token=0;
        memset(next.bearer,0,sizeof(next.bearer));
    } else return ESP_ERR_INVALID_ARG;
    return save(&next);
}
#endif
