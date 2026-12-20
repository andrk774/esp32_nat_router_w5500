#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <stdatomic.h>
#include <stdio.h>
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mbedtls/platform_util.h"
#include "rb27.h"
#include "rb32_guard.h"
#include "rb27_network.h"
#include "rb28_rules.h"
#include "router_control.h"
#include "wifi_config.h"
#include "vpn_config.h"

#define RULES_KEY "x27_rules"
rb28_settings_t rb28_settings;
atomic_bool rb28_paused;
static atomic_bool sleeping;
static atomic_uint channel_changes, last_channel;
static uint32_t uptime(void) { return esp_timer_get_time()/1000000; }

static bool valid_name(const char *s)
{
    size_t n=strnlen(s,sizeof(((rb28_host_t *)0)->name));
    return n && n<sizeof(((rb28_host_t *)0)->name) && s[0]!='-' && s[n-1]!='-' &&
        strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")==n;
}

static bool valid_settings(const rb28_settings_t *s)
{
    if (s->version!=1 || s->backup_only>1 || s->auto_channel>1 ||
        s->fallback>3 || s->days>127 || s->start>1439 || s->end>1439 ||
        s->guest_up>POLICY_MAX_RATE || s->guest_down>POLICY_MAX_RATE ||
        s->background>POLICY_MAX_RATE || s->mac_count>RB28_MACS ||
        s->host_count>RB28_HOSTS || s->port_count>RB28_PORTS ||
        (s->backup_only && !s->mac_count) || (!!s->background != !!s->port_count)) return false;
    unsigned off=(1440+s->end-s->start)%1440;
    if (s->days && (!off || off>1080)) return false;
    for (unsigned i=0;i<s->mac_count;i++) {
        if (!policy_valid_mac(s->mac[i])) return false;
        for (unsigned j=0;j<i;j++) if (!memcmp(s->mac[i],s->mac[j],6)) return false;
    }
    for (unsigned i=0;i<s->host_count;i++) {
        const rb28_host_t *h=&s->hosts[i];
        if (!valid_name(h->name) || !h->octet || h->octet==255) return false;
        for (unsigned j=0;j<i;j++) if (!strcasecmp(h->name,s->hosts[j].name)) return false;
    }
    for (unsigned i=0;i<s->port_count;i++) {
        const rb28_port_t *p=&s->ports[i];
        if ((p->protocol!=6 && p->protocol!=17) || !p->first || p->first>p->last) return false;
    }
    return true;
}

void rb27_rules_init(void)
{
    rb28_settings_t s;
    if (!rb27_load_record(RULES_KEY,&s,sizeof(s)) || !valid_settings(&s)) return;
    if (rb27_mini()) {
        // Mini still enforces mobile budgets, without enabling optional rules.
        rb28_settings.mac_count=s.mac_count;
        memcpy(rb28_settings.mac,s.mac,sizeof(s.mac));
    } else rb28_settings=s;
}

static bool number(const cJSON *in,const char *name,unsigned max,uint32_t *v)
{
    const cJSON *item=cJSON_GetObjectItemCaseSensitive(in,name);
    if (!cJSON_IsNumber(item) || item->valueint!=item->valuedouble ||
        item->valueint<0 || (uint32_t)item->valueint>max) return false;
    *v=item->valueint;
    return true;
}

static bool flag(const cJSON *in,const char *name,uint8_t *v)
{
    const cJSON *item=cJSON_GetObjectItemCaseSensitive(in,name);
    if (!cJSON_IsBool(item)) return false;
    *v=cJSON_IsTrue(item);
    return true;
}

static unsigned decimal(const char **text,unsigned max)
{
    unsigned value=0;
    const char *p=*text;
    while (*p>='0' && *p<='9') {
        value=value*10+(*p++-'0');
        if (value>max) return 0;
    }
    *text=p;
    return value;
}

static bool parse_lists(const cJSON *in,rb28_settings_t *s)
{
    const cJSON *macs=cJSON_GetObjectItemCaseSensitive(in,"macs");
    const cJSON *hosts=cJSON_GetObjectItemCaseSensitive(in,"hosts");
    const cJSON *ports=cJSON_GetObjectItemCaseSensitive(in,"ports");
    if (!cJSON_IsArray(macs) || !cJSON_IsArray(hosts) || !cJSON_IsArray(ports)) return false;
    const cJSON *item;
    cJSON_ArrayForEach(item,macs) {
        if (s->mac_count==RB28_MACS || !policy_parse_mac(cJSON_GetStringValue(item),
            s->mac[s->mac_count])) return false;
        ++s->mac_count;
    }
    cJSON_ArrayForEach(item,hosts) {
        const char *name=cJSON_GetStringValue(item);
        if (!name || s->host_count==RB28_HOSTS) return false;
        rb28_host_t *h=&s->hosts[s->host_count++];
        size_t n=strcspn(name," ");
        if (!name[n] || n>=sizeof(h->name)) return false;
        memcpy(h->name,name,n);
        const char *ip=name+n+1;
        h->octet=decimal(&ip,254);
        if (*ip) return false;
    }
    cJSON_ArrayForEach(item,ports) {
        const char *str=cJSON_GetStringValue(item);
        if (!str || s->port_count==RB28_PORTS) return false;
        rb28_port_t *p=&s->ports[s->port_count++];
        if (!strncasecmp(str,"TCP ",4)) p->protocol=6;
        else if (!strncasecmp(str,"UDP ",4)) p->protocol=17;
        else return false;
        str+=4;
        p->first=p->last=decimal(&str,65535);
        if (*str=='-') {
            ++str;
            p->last=decimal(&str,65535);
        }
        if (*str) return false;
    }
    return valid_settings(s);
}

// The HTTP task publishes a request, then the WAN monitor owns the password
// until restoration. The saved AP config is never changed. An independent
// deadline restores access by reboot if the monitor cannot bring the AP back.
enum { HOME, WRITING, PENDING, TEMPORARY, CANCEL, ASLEEP };
static atomic_int phase;
bool rb28_temporary_wifi(void)
{
    // Keep the saved credential private until the original config is back.
    int state=atomic_load(&phase);
    return state==WRITING || state==PENDING || state==TEMPORARY || state==CANCEL;
}

static atomic_uint expires;
static uint32_t change_at, duration;
static char requested[64];
static esp_timer_handle_t guard;
static atomic_bool ap_failure;
bool rb32_ap_failed(void) { return ap_failure; }
static void restore_failed(void)
{
    ap_failure=true;
    rb27_reboot();
    ap_failure=false;
}

static void deadline(void *arg)
{
    if (atomic_load(&sleeping) || atomic_load(&expires)) restore_failed();
}

static bool arm(uint32_t seconds)
{
    const esp_timer_create_args_t args={.name="ap_guard",.callback=deadline};
    if (!guard && esp_timer_create(&args,&guard)!=ESP_OK) return false;
    return esp_timer_start_once(guard,(uint64_t)seconds*1000000)==ESP_OK;
}

static esp_err_t temporary(const cJSON *in)
{
    const char *password=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(in,"password"));
    uint32_t minutes;
    if (!number(in,"minutes",1440,&minutes) || minutes<5 || !password ||
        strlen(password)<8 || strlen(password)>63) return ESP_ERR_INVALID_ARG;
    for (const char *p=password;*p;p++) if (*p<' ' || *p>'~') return ESP_ERR_INVALID_ARG;
    if (ap_disabled || router_guest_active() || !ap_passwd || strlen(ap_passwd)<8 || strlen(ap_passwd)>63 ||
        !strcmp(password,ap_passwd) || atomic_load(&sleeping)) return ESP_ERR_INVALID_STATE;
    int expected=HOME;
    if (!atomic_compare_exchange_strong(&phase,&expected,WRITING)) return ESP_ERR_INVALID_STATE;
    memcpy(requested,password,strlen(password)+1);
    duration=minutes*60;
    change_at=uptime()+3;
    atomic_store(&phase,PENDING);
    return ESP_OK;
}

static bool change_password(const char *password,bool restoring)
{
    if (!password || strlen(password)<8 || strlen(password)>63) return false;
    wifi_config_t wifi={0};
    esp_err_t err=esp_wifi_get_config(WIFI_IF_AP,&wifi);
    if (err==ESP_OK && wifi.ap.authmode!=WIFI_AUTH_OPEN) {
        memset(wifi.ap.password,0,sizeof(wifi.ap.password));
        memcpy(wifi.ap.password,password,strlen(password));
        err=esp_wifi_set_config(WIFI_IF_AP,&wifi);
    } else err=ESP_FAIL;
    mbedtls_platform_zeroize(&wifi,sizeof(wifi));
    if (err!=ESP_OK) return false;
    if (esp_wifi_deauth_sta(0)!=ESP_OK) {
        // Keep the QR gate closed if a temporary client may still be associated.
        if (restoring) return false;
        restore_failed();
    }
    return true;
}

static atomic_bool password_error;
static void password_tick(int state,uint32_t sec)
{
    if (state==PENDING && sec>=change_at) {
        bool armed=!rb_trial_pending() && !ap_disabled && arm(duration+15);
        bool ok=armed && change_password(requested,false);
        mbedtls_platform_zeroize(requested,sizeof(requested));
        if (!ok && armed) esp_timer_stop(guard);
        atomic_store(&password_error,!ok);
        atomic_store(&expires,ok ? sec+duration : 0);
        atomic_store(&phase,ok ? TEMPORARY : HOME);
    } else if ((state==TEMPORARY && sec>=atomic_load(&expires)) || state==CANCEL) {
        if (!change_password(ap_passwd,true)) {
            atomic_store(&password_error,true);
            restore_failed();
            return;
        }
        atomic_store(&expires,0);
        esp_timer_stop(guard);
        atomic_store(&phase,HOME);
    }
}

static bool set_radio(bool enable)
{
    // Keep Wi-Fi WAN connected. Never persist "AP disabled" from a schedule.
    if (router_wifi_primary())
        return esp_wifi_set_mode(enable ? WIFI_MODE_APSTA : WIFI_MODE_STA)==ESP_OK;
    wifi_mode_t mode;
    if (!enable && (esp_wifi_get_mode(&mode)!=ESP_OK || mode!=WIFI_MODE_AP)) return false;
    return (enable ? esp_wifi_start() : esp_wifi_stop())==ESP_OK;
}

static bool idle_ap(void)
{
    if (!rb28_settings.auto_channel || ap_channel || ap_disabled || router_wifi_primary() ||
        router_guest_active() || rb_trial_pending() || atomic_load(&sleeping) ||
        atomic_load(&phase)!=HOME) return false;
    wifi_sta_list_t stations;
    return esp_wifi_ap_get_sta_list(&stations)==ESP_OK && !stations.num;
}

// Scan and channel selection share the existing country-aware 1/6/11
// scoring in router_wan. Require agreement across two observations.
void rb28_rules_channel(unsigned channel)
{
    static unsigned previous;
    if (!channel || !idle_ap()) { previous=0; return; }
    if (previous!=channel) { previous=channel; return; }
    previous=0;
    uint8_t current;
    wifi_second_chan_t secondary;
    if (esp_wifi_get_channel(&current,&secondary)==ESP_OK && current!=channel &&
        esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)==ESP_OK) {
        atomic_fetch_add(&channel_changes,1);
        atomic_store(&last_channel,channel);
    }
}

void rb28_rules_tick(policy_time_t now)
{
    static uint32_t next_scan=60,wake_at,grace;
    uint32_t sec=uptime();
    int state=atomic_load(&phase);
    if (state!=HOME && state!=ASLEEP) {
        password_tick(state,sec);
        return;
    }
    const rb28_settings_t *s=&rb28_settings;
    bool off=rb28_sleep(s,now,sec) && !router_guest_active() && !rb_trial_pending() &&
             !ap_disabled && sec>=grace;
    if (atomic_load(&sleeping)) {
        if (off && sec<wake_at) return;
        if (!ap_disabled && !set_radio(true)) return; // retry until guard fires
        atomic_store(&sleeping,false);
        atomic_store(&phase,HOME);
        esp_timer_stop(guard);
        if (off) grace=sec+300;
        // WIFI_EVENT_AP_START restores hooks, NAPT and port maps after
        // the asynchronous radio startup has actually completed.
    } else if (off) {
        unsigned left=(1440+s->end-now.minute)%1440;
        int expected=HOME;
        if (!atomic_compare_exchange_strong(&phase,&expected,ASLEEP)) return;
        bool armed=arm(left*60+60);
        if (!armed || !set_radio(false)) {
            if (armed) esp_timer_stop(guard);
            atomic_store(&phase,HOME);
            return;
        }
        wake_at=sec+left*60;
        atomic_store(&sleeping,true);
    } else if (sec>=next_scan && idle_ap()) {
        next_scan=sec+(rb_scan_request()==ESP_OK ? 300 : 60);
    }
}

esp_err_t rb27_rules_action(const char *op,const cJSON *in,cJSON *out)
{
    if (!strcmp(op,"pause") || !strcmp(op,"resume")) {
        atomic_store(&rb28_paused,!strcmp(op,"pause"));
        return ESP_OK;
    }
    if (!strcmp(op,"temporary")) return temporary(in);
    if (!strcmp(op,"restore")) {
        int expected=TEMPORARY;
        return atomic_compare_exchange_strong(&phase,&expected,CANCEL) ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    if (strcmp(op,"save")) return ESP_ERR_INVALID_ARG;
    rb28_settings_t s={.version=1};
    uint32_t start,end,days,fallback;
    if (!flag(in,"backupOnly",&s.backup_only) ||
        !flag(in,"autoChannel",&s.auto_channel) || !number(in,"days",127,&days) ||
        !number(in,"start",1439,&start) || !number(in,"end",1439,&end) ||
        !number(in,"fallback",3,&fallback) ||
        !number(in,"guestDown",POLICY_MAX_RATE,&s.guest_down) ||
        !number(in,"guestUp",POLICY_MAX_RATE,&s.guest_up) ||
        !number(in,"background",POLICY_MAX_RATE,&s.background)) return ESP_ERR_INVALID_ARG;
    s.start=start; s.end=end; s.days=days; s.fallback=fallback;
    if (!parse_lists(in,&s) || (!s.mac_count && rb30_reserve_enabled())) return ESP_ERR_INVALID_ARG;
    return rb27_save_record(RULES_KEY,&s,sizeof(s));
}

void rb27_rules_status(cJSON *out)
{
    const rb28_settings_t *s=&rb28_settings;
    cJSON_AddBoolToObject(out,"block",atomic_load(&rb28_paused));
    cJSON_AddBoolToObject(out,"backupOnly",s->backup_only);
    cJSON_AddBoolToObject(out,"reserveEnabled",rb30_reserve_enabled());
    cJSON_AddBoolToObject(out,"autoChannel",s->auto_channel);
    cJSON_AddBoolToObject(out,"channelLocked",router_wifi_primary() || ap_channel);
    cJSON_AddNumberToObject(out,"channelChanges",atomic_load(&channel_changes));
    cJSON_AddNumberToObject(out,"lastChannel",atomic_load(&last_channel));
    cJSON_AddNumberToObject(out,"days",s->days);
    cJSON_AddNumberToObject(out,"start",s->version ? s->start : 1380);
    cJSON_AddNumberToObject(out,"end",s->version ? s->end : 420);
    cJSON_AddNumberToObject(out,"guestUp",s->guest_up);
    cJSON_AddNumberToObject(out,"guestDown",s->guest_down);
    cJSON_AddNumberToObject(out,"background",s->background);
    cJSON_AddNumberToObject(out,"fallback",s->fallback);
    cJSON_AddStringToObject(out,"fallbackIp",rb28_dns_fallback());
    cJSON_AddBoolToObject(out,"dnsLocked",rb27_doh_enabled() || vpn_enabled);
    cJSON_AddBoolToObject(out,"sleeping",atomic_load(&sleeping));
    unsigned until=atomic_load(&expires), sec=uptime();
    cJSON_AddNumberToObject(out,"remaining",until>sec ? until-sec : 0);
    cJSON_AddBoolToObject(out,"changing",atomic_load(&phase)==PENDING);
    cJSON_AddBoolToObject(out,"passwordError",atomic_load(&password_error));
    cJSON *macs=cJSON_AddArrayToObject(out,"macs");
    cJSON *ports=cJSON_AddArrayToObject(out,"ports");
    cJSON *hosts=cJSON_AddArrayToObject(out,"hosts");
    char value[40];
    for (unsigned i=0;macs && i<s->mac_count;i++) {
        const uint8_t *m=s->mac[i];
        snprintf(value,sizeof(value),"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);
        cJSON_AddItemToArray(macs,cJSON_CreateString(value));
    }
    for (unsigned i=0;ports && i<s->port_count;i++) {
        const rb28_port_t *p=&s->ports[i];
        const char *protocol=p->protocol==6 ? "TCP" : "UDP";
        if (p->first==p->last) snprintf(value,sizeof(value),"%s %u",protocol,p->first);
        else snprintf(value,sizeof(value),"%s %u-%u",protocol,p->first,p->last);
        cJSON_AddItemToArray(ports,cJSON_CreateString(value));
    }
    for (unsigned i=0;hosts && i<s->host_count;i++) {
        snprintf(value,sizeof(value),"%s %u",s->hosts[i].name,s->hosts[i].octet);
        cJSON_AddItemToArray(hosts,cJSON_CreateString(value));
    }
}
#endif
