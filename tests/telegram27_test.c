// Host-only. The transport is entirely simulated, including all responses.
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NOT_FINISHED 5
#include "rb27_telegram.c"

static int64_t tick=100000000, last_offset;
static unsigned update_id, sends, reboots, resets, checks, overrides;
static bool safe, guest, trial, blocked, password=true, alerts=true, send_ok=true;
static bool roaming, quota_offered;
static bool trial_during_poll, oversize, request_error;
static char response[2048], answer[2048], first_button[128], recipient[20];
static bot_config_t saved;
router_profile_t router_profile={.mode=WAN_ETH, .backup=WAN_PPP, .apn="secret-test-apn"};

int64_t esp_timer_get_time(void) { return tick; }
uint32_t esp_random(void) { static uint32_t n; return ++n; }
bool rb27_safe_mode(void) { return safe; }
bool router_guest_active(void) { return guest; }
bool rb_trial_pending(void) { return trial; }
bool is_web_password_set(void) { return password; }
bool rb_internet_ready(void) { return true; }
bool rb_online_alerts_enabled(void) { return alerts; }
bool rb_smart_enabled(void) { return true; }
uint32_t rb_mobile_limit_mib(void) { return 99; }
bool rb27_roaming_blocked(void) { return roaming; }
bool rb27_mobile_blocked(void) { return blocked || roaming; }
void rb27_mobile_override(bool value) { assert(value); ++overrides; blocked=false; }
void rb27_reboot(void) { ++reboots; }
int router_request(bool reset) { if (reset) ++resets; else ++checks; return ESP_OK; }
const char *router_active_label(void) { return "Ethernet"; }
void rb_display_status(int *internet,int *rssi,char provider[48],char network[32])
{
    *internet=1;
    *rssi=-71;
    strcpy(provider,"secret-operator-field");
    strcpy(network,"LTE");
}
int rb27_modem_balance(char *out,size_t size) { snprintf(out,size,"42 RUB"); return ESP_OK; }
void rb27_modem_status(cJSON *out)
{
    cJSON_AddNumberToObject(out,"rsrp",-84);
    cJSON_AddNumberToObject(out,"rsrq",-11.5);
    cJSON_AddNumberToObject(out,"sinr",18);
    cJSON_AddStringToObject(out,"unrelated","secret-extra-radio-field");
}
void rb_monitor_status(cJSON *root)
{
    cJSON *t=cJSON_AddObjectToObject(root,"traffic");
    cJSON_AddNumberToObject(t,"mobileBytes",3145728);
    cJSON *outages=cJSON_AddArrayToObject(root,"outages"), *event=cJSON_CreateObject();
    cJSON_AddItemToArray(outages,event);
    cJSON_AddStringToObject(event,"reason","dns");
    cJSON_AddNumberToObject(event,"seconds",42);
    cJSON_AddNumberToObject(event,"start",time(NULL));
}
int get_connected_clients(connected_client_t *list,int n)
{
    assert(n>=1);
    strcpy(list->name,"secret-client-field");
    list->mac[5]=0x9F;
    return 1;
}
int client_stats_get_all(client_stats_entry_t *list,int n) { (void)list; (void)n; return 0; }
bool rb27_load_record(const char *key,void *data,size_t size)
{
    assert(!strcmp(key,"x27_telegram") && size==sizeof(saved));
    memcpy(data,&saved,size);
    return true;
}
int rb27_save_record(const char *key,const void *data,size_t size)
{
    assert(!strcmp(key,"x27_telegram") && size==sizeof(saved));
    memcpy(&saved,data,size);
    return ESP_OK;
}
bool rb_online_telegram_poll(int64_t offset,char **json,size_t *length)
{
    last_offset=offset;
    if (trial_during_poll) trial=true;
    if (request_error) return false;
    if (oversize) return true;
    *json=strdup(response);
    *length=strlen(response);
    return true;
}
bool rb_online_telegram_send(const char *json)
{
    assert(!strstr(json,"secret"));
    cJSON *root=cJSON_Parse(json);
    assert(cJSON_IsTrue(item(root,"protect_content")));
    ++sends;
    snprintf(answer,sizeof(answer),"%s",string(root,"text"));
    snprintf(recipient,sizeof(recipient),"%s",string(root,"chat_id"));
    const cJSON *keys=item(item(root,"reply_markup"),"keyboard");
    assert(cJSON_IsArray(keys) && keys->child && keys->child->child);
    quota_offered=false;
    const cJSON *row,*key;
    cJSON_ArrayForEach(row,keys) cJSON_ArrayForEach(key,row)
        if (!strcmp(cJSON_GetStringValue(key),buttons[QUOTA])) quota_offered=true;
    snprintf(first_button,sizeof(first_button),"%s",cJSON_GetStringValue(keys->child->child));
    cJSON_Delete(root);
    return send_ok;
}

static int save(const char *ids)
{
    cJSON *params=cJSON_CreateObject();
    cJSON_AddBoolToObject(params,"enabled",ids!=NULL);
    if (ids) cJSON_AddStringToObject(params,"admins",ids);
    int rc=rb27_telegram_action("save",params,NULL);
    cJSON_Delete(params);
    return rc;
}
static bool message(const char *text,const char *from,const char *chat,const char *type,
                    const char *bot,int age,const char *extra)
{
    snprintf(response,sizeof(response),"{\"ok\":true,\"result\":[{\"update_id\":%u,\"message\":{"
        "\"date\":%" PRId64 ",\"from\":{\"id\":%s,\"is_bot\":%s},\"chat\":{\"id\":%s,"
        "\"type\":\"%s\"},\"text\":\"%s\"%s}}]}",++update_id,(int64_t)time(NULL)-age,
        from,bot,chat,type,text,extra);
    return rb27_telegram_poll();
}
#define ADMIN "4503599627370495"
#define ADMIN2 "5512345678"
#define CHAT(text,id) message(text,id,id,"private","false",0,"")
static void send_text(const char *text)
{
    unsigned previous=sends;
    assert(CHAT(text,ADMIN));
    assert(previous+1==sends && !strcmp(recipient,ADMIN));
    assert(last_offset==update_id);
}
int main(void)
{
    rb27_telegram_init();
    assert(!rb27_telegram_active());
    const char *bad[]={"","0","-1","001","1,","1,,2","1,2,3,4,5","1,1","+1","1e2",
        "1 2","1.3","@operator","4503599627370496","99999999999999999999"};
    for (unsigned i=0;i<sizeof(bad)/sizeof(*bad);++i) assert(save(bad[i])==ESP_ERR_INVALID_ARG);
    saved=(bot_config_t){.version=1,.count=2,.ids={1,1}};
    rb27_telegram_init();
    assert(!rb27_telegram_active());
    alerts=false;
    assert(save(ADMIN)==ESP_ERR_INVALID_STATE);
    alerts=true;
    assert(save(ADMIN "," ADMIN2)==ESP_OK && !rb27_telegram_active());
    rb27_telegram_init();
    assert(rb27_telegram_active());
    cJSON *status=cJSON_CreateObject();
    rb27_telegram_status(status);
    char *printed=cJSON_PrintUnformatted(status);
    assert(!strstr(printed,ADMIN) && !strstr(printed,ADMIN2));
    cJSON_free(printed);
    cJSON_Delete(status);
    password=false; assert(!CHAT("/start",ADMIN)); password=true;
    safe=true; assert(!CHAT("/start",ADMIN)); safe=false;
    guest=true; assert(!CHAT("/start",ADMIN)); guest=false;
    trial=true; assert(!CHAT("/start",ADMIN)); trial=false;
    assert(message("Проверить связь",ADMIN,ADMIN,"private","false",15,"") && last_offset==-1);
    assert(!checks); // recent but already queued before the first poll
    assert(CHAT("/start","42"));
    assert(CHAT("/start","\"5512345678\""));
    assert(CHAT("/start","5512345678.5"));
    trial_during_poll=true;
    assert(CHAT("Проверить связь",ADMIN) && !checks);
    trial_during_poll=trial=false;
    assert(message("/start",ADMIN,ADMIN,"group","false",0,""));
    assert(message("/start",ADMIN,ADMIN2,"private","false",0,""));
    assert(message("/start",ADMIN,ADMIN,"private","true",0,""));
    assert(message("/start",ADMIN,ADMIN,"private","false",0,",\"forward_origin\":{}"));
    assert(message("/start",ADMIN,ADMIN,"private","false",61,""));
    assert(message("/start",ADMIN,ADMIN,"private","false",-30,""));
    assert(!sends);
    send_text("/start"); assert(!strcmp(first_button,"Статистика"));
    assert(!rb27_telegram_poll() && sends==1); // same update ID
    send_text("Статистика"); assert(strstr(answer,"3.0") && strstr(answer,"расчётный период"));
    send_text("Клиенты"); assert(strstr(answer,":9F"));
    send_text("Модем"); assert(strstr(answer,"-71") && strstr(answer,"-11.5"));
    send_text("Баланс"); assert(strstr(answer,"42 RUB"));
    send_text("WAN"); assert(strstr(answer,"Ethernet"));
    send_text("Проверить связь"); assert(checks==1);
    send_text("Настройки"); assert(strstr(answer,"99"));
    send_text("Журнал"); assert(strstr(answer,"DNS"));
    send_text("/reboot now"); assert(!reboots && !resets);
    char confirmation[128];
    send_text("Перезагрузка");
    strcpy(confirmation,first_button);
    assert(!reboots && strstr(confirmation,"Подтвердить "));
    assert(CHAT(confirmation,ADMIN2) && !strcmp(recipient,ADMIN2) && !reboots);
    send_text(confirmation); assert(reboots==1);
    send_text(confirmation); assert(reboots==1);
    send_text("Перезапуск модема");
    strcpy(confirmation,first_button);
    tick+=CONFIRM_US;
    send_text(confirmation); assert(!resets);
    send_text("Перезапуск модема");
    strcpy(confirmation,first_button);
    send_text("Отмена"); send_text(confirmation); assert(!resets);
    send_text("Перезапуск модема");
    send_text(first_button); assert(resets==1);
    roaming=true;
    send_text("WAN");
    assert(!quota_offered && strstr(answer,"роуминг"));
    send_text(buttons[QUOTA]);
    assert(!quota_offered && !overrides && strstr(answer,"роуминг"));
    blocked=true;
    send_text("/menu"); assert(!quota_offered);
    roaming=false;
    send_text("/menu"); assert(quota_offered);
    send_text(buttons[QUOTA]);
    strcpy(confirmation,first_button);
    assert(strstr(confirmation,"Подтвердить "));
    roaming=true; // The backup may start roaming during the challenge.
    send_text(confirmation);
    assert(!overrides && !quota_offered && strstr(answer,"роуминг"));
    roaming=false;
    send_text("Перезапуск модема");
    assert(!strcmp(first_button,"Статистика") && resets==1);
    send_text("Снять лимит до перезагрузки");
    assert(!overrides);
    send_text(first_button); assert(overrides==1);
    send_text("Перезагрузка");
    strcpy(confirmation,first_button);
    send_text("Перезапуск модема");
    send_text(confirmation); assert(reboots==1 && resets==1);
    send_text("Перезагрузка");
    send_ok=false;
    assert(!CHAT(first_button,ADMIN) && reboots==1);
    send_ok=true;
    assert(!small_json("[[[[[[[[[[[[[0]]]]]]]]]]]]]",27));
    assert(!small_json("\"\\u0000\"",8));
    request_error=true;
    assert(!rb27_telegram_poll());
    request_error=false;
    oversize=true;
    assert(!rb27_telegram_poll());
    oversize=false;
    strcpy(response,"{\"ok\":true,\"result\":[]}");
    assert(rb27_telegram_poll() && last_offset==-1);
    assert(save(NULL)==ESP_OK && !rb27_telegram_active() && !saved.count);
    puts("Telegram mock tests passed");
}
