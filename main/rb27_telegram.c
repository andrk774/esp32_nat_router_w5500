// Only the HTTPS worker reads updates and owns the confirmation state.
#include "sdkconfig.h"
#if CONFIG_ROUTER_UNIVERSAL
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "client_stats.h"
#include "dhcp_reservations.h"
#include "rb27.h"
#include "rb27_modem.h"
#include "rb27_telegram.h"
#include "rb_display.h"
#include "rb_online.h"
#include "router_runtime.h"
#include "web_password.h"

#define BOT_KEY "x27_telegram"
#define MAX_ADMINS 4
#define MAX_ID INT64_C(4503599627370495) // Bot API: at most 52 significant bits
#define CONFIRM_US INT64_C(45000000)
#define REPLY_SIZE 1024

typedef struct {
    uint32_t version, count;
    int64_t ids[MAX_ADMINS];
} bot_config_t;
static bot_config_t config;
static atomic_bool enabled;
enum { WAITING, ONLINE, FAILED };
static atomic_int state;

static const cJSON *item(const cJSON *object, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(object,key);
}

static const char *string(const cJSON *object, const char *key)
{
    return cJSON_GetStringValue(item(object,key));
}

static bool valid_config(const bot_config_t *c)
{
    if (c->version != 1 || c->count > MAX_ADMINS) return false;
    for (unsigned i=0; i<c->count; ++i) {
        if (c->ids[i] < 1 || c->ids[i] > MAX_ID) return false;
        for (unsigned j=0; j<i; ++j)
            if (c->ids[i] == c->ids[j]) return false;
    }
    return true;
}

void rb27_telegram_init(void)
{
    bot_config_t saved;
    if (rb27_load_record(BOT_KEY,&saved,sizeof(saved)) && valid_config(&saved)) {
        config = saved;
        atomic_store(&enabled,config.count != 0);
    }
}

bool rb27_telegram_active(void)
{
    return atomic_load(&enabled) && rb_online_alerts_enabled() && !rb27_safe_mode() &&
        !router_guest_active() && !rb_trial_pending() && is_web_password_set();
}

void rb27_telegram_status(cJSON *out)
{
    bool on = atomic_load(&enabled);
    cJSON_AddBoolToObject(out,"enabled",on);
    cJSON_AddNumberToObject(out,"count",on ? config.count : 0);
    cJSON_AddBoolToObject(out,"alerts",rb_online_alerts_enabled());
    static const char *const states[] = {"waiting","online","failed"};
    bool ready = rb27_telegram_active() && rb_internet_ready() && time(NULL)>=1704067200;
    cJSON_AddStringToObject(out,"state",on ? states[ready ? atomic_load(&state) : WAITING] : "off");
}

esp_err_t rb27_telegram_action(const char *op, const cJSON *in, cJSON *out)
{
    (void)out;
    const cJSON *on = item(in,"enabled");
    if (strcmp(op,"save") || !cJSON_IsBool(on)) return ESP_ERR_INVALID_ARG;
    bot_config_t next = {.version=1};
    if (cJSON_IsTrue(on)) {
        if (!rb_online_alerts_enabled()) return ESP_ERR_INVALID_STATE;
        const char *ids = string(in,"admins");
        if (!ids) return ESP_ERR_INVALID_ARG;
        for (;;) {
            size_t n = strspn(ids,"0123456789");
            if (!n || n>16 || *ids=='0' || next.count>=MAX_ADMINS) return ESP_ERR_INVALID_ARG;
            next.ids[next.count++] = strtoll(ids,NULL,10);
            ids += n;
            if (!*ids) break;
            if (*ids++ != ',') return ESP_ERR_INVALID_ARG;
        }
        if (!valid_config(&next)) return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = rb27_save_record(BOT_KEY,&next,sizeof(next));
    // Stop accepting commands immediately, including a long poll in flight.
    // The new list takes effect on the next confirmed boot.
    if (err==ESP_OK) atomic_store(&enabled,false);
    return err;
}

enum command { STATS, CLIENTS, MODEM, BALANCE, WAN, CHECK, SETTINGS, JOURNAL,
               RESTART_MODEM, REBOOT, QUOTA, COMMAND_COUNT };
static const char *const buttons[COMMAND_COUNT] = {
    "Статистика", "Клиенты", "Модем", "Баланс", "WAN", "Проверить связь",
    "Настройки", "Журнал", "Перезапуск модема", "Перезагрузка", "Снять лимит до перезагрузки"
};

typedef struct {
    int64_t expires;
    enum command command;
    char button[56];
} confirmation_t;
static confirmation_t pending[MAX_ADMINS];

static bool add_buttons(cJSON *rows, const char *first, const char *second)
{
    const char *labels[] = {first,second};
    cJSON *row = cJSON_CreateStringArray(labels,second ? 2 : 1);
    if (row && cJSON_AddItemToArray(rows,row)) return true;
    cJSON_Delete(row);
    return false;
}

static const char *quota_unavailable(void)
{
    if (rb27_roaming_blocked()) return "Мобильная связь заблокирована настройками роуминга.";
    if (!rb27_mobile_blocked()) return "Лимит сейчас не блокирует мобильную связь.";
    return NULL;
}

static bool keyboard(cJSON *root, const char *confirm)
{
    cJSON *markup = cJSON_AddObjectToObject(root,"reply_markup");
    if (!markup || !cJSON_AddBoolToObject(markup,"resize_keyboard",true)) return false;
    cJSON *rows = cJSON_AddArrayToObject(markup,"keyboard");
    if (!rows) return false;
    if (confirm) return add_buttons(rows,confirm,NULL) && add_buttons(rows,"Отмена",NULL);
    for (int i=0; i<QUOTA; i+=2)
        if (!add_buttons(rows,buttons[i],buttons[i+1])) return false;
    return quota_unavailable() || add_buttons(rows,buttons[QUOTA],NULL);
}

static bool reply(unsigned admin, const char *text, const char *confirm)
{
    char id[20];
    snprintf(id,sizeof(id),"%" PRId64,config.ids[admin]);
    cJSON *obj = cJSON_CreateObject();
    char *json = NULL;
    if (obj && cJSON_AddStringToObject(obj,"chat_id",id) &&
        cJSON_AddStringToObject(obj,"text",text) && cJSON_AddBoolToObject(obj,"protect_content",true) &&
        keyboard(obj,confirm)) json = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    bool ok = json && rb27_telegram_active() && rb_online_telegram_send(json);
    cJSON_free(json);
    return ok;
}

static void clients(char *out)
{
    connected_client_t list[AP_MAX_CONNECTIONS] = {0};
    client_stats_entry_t stats[CLIENT_STATS_MAX];
    int count = get_connected_clients(list,AP_MAX_CONNECTIONS);
    int nstats = client_stats_get_all(stats,CLIENT_STATS_MAX);
    snprintf(out,REPLY_SIZE,"Клиенты Wi-Fi · %d",count);
    for (int i=0; i<count; ++i) {
        const uint8_t *m = list[i].mac;
        uint64_t rx=0,tx=0;
        for (int j=0; j<nstats; ++j) if (!memcmp(m,stats[j].mac,6)) {
            rx=stats[j].bytes_sent;
            tx=stats[j].bytes_received;
            break;
        }
        size_t used = strlen(out);
        if (used+90>=REPLY_SIZE) break;
        snprintf(out+used,REPLY_SIZE-used,"\n…%02X:%02X · ↓%" PRIu64 " ↑%" PRIu64 " МиБ",
                 m[4],m[5],rx>>20,tx>>20);
    }
}

static double mib(const cJSON *o, const char *key)
{
    const cJSON *n = item(o,key);
    return cJSON_IsNumber(n) ? n->valuedouble/1048576.0 : 0;
}

static void telemetry(char *out, bool journal)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) return;
    rb_monitor_status(data);
    const cJSON *traffic = item(data,"traffic");
    if (!journal && traffic) {
        const cJSON *day = item(traffic,"day"), *month = item(traffic,"month");
        snprintf(out,REPLY_SIZE,"В работе %" PRId64 " мин\nСегодня ↓%.1f ↑%.1f МиБ\n"
                 "Месяц ↓%.1f ↑%.1f МиБ\nМобильный трафик за расчётный период %.1f МиБ",
                 esp_timer_get_time()/60000000,mib(day,"rx"),mib(day,"tx"),
                 mib(month,"rx"),mib(month,"tx"),mib(traffic,"mobileBytes"));
    } else if (journal) {
        const cJSON *events = item(data,"outages");
        snprintf(out,REPLY_SIZE,"Журнал связи%s",cJSON_GetArraySize(events) ? "" : " пуст");
        const cJSON *e;
        cJSON_ArrayForEach(e,events) {
            const char *why = string(e,"reason");
            const cJSON *start = item(e,"start"), *duration = item(e,"seconds");
            if (!why || !cJSON_IsNumber(start) || !cJSON_IsNumber(duration)) continue;
            time_t at = (time_t)start->valuedouble;
            struct tm local;
            char when[24] = "—";
            if (at && localtime_r(&at,&local)) strftime(when,sizeof(when),"%d.%m %H:%M",&local);
            size_t used = strlen(out);
            if (used+96>=REPLY_SIZE) break;
            bool switched = !strcmp(why,"switch");
            const char *reason = switched ? "Смена WAN" : !strcmp(why,"dns") ? "Сбой DNS" :
                !strcmp(why,"link") ? "Нет связи" : "Нет интернета";
            snprintf(out+used,REPLY_SIZE-used,"\n%s · %s",when,reason);
            used = strlen(out);
            if (!switched) snprintf(out+used,REPLY_SIZE-used," · %d с%s",duration->valueint,
                                    cJSON_IsTrue(item(e,"active")) ? " (сейчас)" : "");
        }
    }
    cJSON_Delete(data);
}

static const char *describe(enum command cmd, char *out)
{
    const char *primary = wan_name(router_profile.mode);
    const char *backup = wan_name(router_profile.backup);
    switch (cmd) {
    case STATS: case JOURNAL:
        telemetry(out,cmd==JOURNAL);
        break;
    case CLIENTS:
        clients(out);
        break;
    case MODEM: {
        int internet, rssi;
        char provider[48], network[32];
        rb_display_status(&internet,&rssi,provider,network);
        if (rssi!=-999) snprintf(out,REPLY_SIZE,"RSSI %d дБм",rssi);
        cJSON *radio = cJSON_CreateObject();
        if (radio) {
            rb27_modem_status(radio);
            const char *const keys[] = {"rsrp","rsrq","sinr"};
            const char *const labels[] = {"RSRP","RSRQ","SINR"};
            for (unsigned i=0; i<3; ++i) {
                const cJSON *metric = item(radio,keys[i]);
                if (!cJSON_IsNumber(metric)) continue;
                size_t used = strlen(out);
                snprintf(out+used,REPLY_SIZE-used,"%s%s %.1f %s",used ? "\n" : "",
                         labels[i],metric->valuedouble,i==0 ? "дБм" : "дБ");
            }
            cJSON_Delete(radio);
        }
        if (!*out) return "Модем не сообщает уровень сигнала.";
        break;
    }
    case BALANCE: {
        char amount[48] = "";
        esp_err_t rc = rb27_modem_balance(amount,sizeof(amount));
        if (rc==ESP_ERR_NOT_FINISHED) return "Модем занят. Нажмите «Баланс» через 30 с.";
        if (rc==ESP_ERR_NOT_SUPPORTED) return "Баланс недоступен. Проверьте настройки USSD в панели.";
        if (rc!=ESP_OK) return "Не удалось определить баланс. Проверьте ответ в панели.";
        snprintf(out,REPLY_SIZE,"Баланс · %s",amount);
        break;
    }
    case WAN:
        snprintf(out,REPLY_SIZE,"Активный канал %s\nОсновной %s · резерв %s\nМобильная связь %s",
                 router_active_label(),primary,backup,
                 rb27_roaming_blocked() ? "заблокирована настройками роуминга" :
                 rb27_mobile_blocked() ? "заблокирована по лимиту" : "разрешена");
        break;
    case CHECK:
        return router_request(false)==ESP_OK ? "Проверка связи запущена." : "Проверка недоступна.";
    case SETTINGS:
        snprintf(out,REPLY_SIZE,"Автовосстановление %s\nФильтр DNS %s\nУмный выбор канала %s\n"
                 "Лимит мобильной связи %" PRIu32 " МиБ (0 — без лимита)\nИзменения доступны в панели.",
                 router_profile.watchdog ? "вкл" : "выкл",router_profile.adblock ? "вкл" : "выкл",
                 rb_smart_enabled() ? "вкл" : "выкл",rb_mobile_limit_mib());
        break;
    default:
        return "Команда недоступна. Выберите действие в меню.";
    }
    return *out ? out : "Данные недоступны.";
}

static bool handle(unsigned admin, const char *text)
{
    int64_t now = esp_timer_get_time();
    confirmation_t *p = &pending[admin];
    bool confirmed = now<p->expires && !strcmp(text,p->button);
    p->expires = 0; // consume before dispatch, even if cancelled or an operation fails
    if (confirmed) {
        if (p->command==REBOOT) {
            bool sent = reply(admin,"Перезагружаю роутер.",NULL);
            if (sent && rb27_telegram_active()) rb27_reboot();
            return sent;
        }
        if (p->command==RESTART_MODEM) {
            bool ok = !rb27_mobile_blocked() && router_request(true)==ESP_OK;
            return reply(admin,ok ? "Запрошен перезапуск модема." : "Перезапуск модема недоступен.",NULL);
        }
        if (p->command==QUOTA) {
            const char *reason=quota_unavailable();
            if (reason) return reply(admin,reason,NULL);
            rb27_mobile_override(true);
            return reply(admin,rb27_mobile_blocked() ? "Мобильная связь остаётся заблокированной." :
                         "Лимит снят до перезагрузки или начала нового расчётного периода.",NULL);
        }
    }
    if (!strcmp(text,"/start") || !strcmp(text,"/menu"))
        return reply(admin,"RouterBox · Выберите действие в меню.",NULL);
    if (!strcmp(text,"Отмена")) return reply(admin,"Действие отменено.",NULL);
    if (!strncmp(text,"Подтвердить ",sizeof("Подтвердить ")-1))
        return reply(admin,"Подтверждение недействительно. Выберите действие заново.",NULL);
    enum command cmd = 0;
    while (cmd<COMMAND_COUNT && strcmp(text,buttons[cmd])) ++cmd;
    if (cmd>=RESTART_MODEM && cmd<COMMAND_COUNT) {
        if (cmd==QUOTA) {
            const char *reason=quota_unavailable();
            if (reason) return reply(admin,reason,NULL);
        }
        if (cmd==RESTART_MODEM && rb27_mobile_blocked())
            return reply(admin,"Перезапуск недоступен при блокировке мобильной связи.",NULL);
        const char *warning = cmd==REBOOT ? "Перезагрузить роутер? Связь прервётся." :
            cmd==RESTART_MODEM ? "Перезапустить модем? Связь может прерваться." :
            "Снять лимит до перезагрузки или нового расчётного периода? Возможны расходы.";
        char question[240];
        snprintf(question,sizeof(question),"%s\nПодтвердите в течение 45 с.",warning);
        p->command = cmd;
        snprintf(p->button,sizeof(p->button),"Подтвердить %08" PRIx32 "%08" PRIx32,esp_random(),esp_random());
        p->expires = now + CONFIRM_US;
        if (reply(admin,question,p->button)) return true;
        p->expires = 0;
        return false;
    }
    char out[REPLY_SIZE] = "";
    return reply(admin,describe(cmd,out),NULL);
}

static int64_t positive_integer(const cJSON *n)
{
    if (!cJSON_IsNumber(n) || !(n->valuedouble>=1 && n->valuedouble<=MAX_ID)) return 0;
    int64_t id = (int64_t)n->valuedouble;
    return id==n->valuedouble ? id : 0;
}

static bool dispatch(const cJSON *message)
{
    const cJSON *from = item(message,"from"), *chat = item(message,"chat");
    int64_t id = positive_integer(item(from,"id"));
    const char *type = string(chat,"type"), *text = string(message,"text");
    int64_t date = positive_integer(item(message,"date"));
    int64_t now = time(NULL);
    if (!id || !type || strcmp(type,"private") || !text || strlen(text)>80 ||
        !cJSON_IsFalse(item(from,"is_bot")) || positive_integer(item(chat,"id"))!=id ||
        item(message,"sender_chat") || item(message,"forward_origin") || item(message,"forward_date") ||
        item(message,"via_bot") || item(message,"business_connection_id") ||
        now<1704067200 || date<now-60 || date>now+5) return true;
    for (unsigned i=0; i<config.count; ++i)
        if (id==config.ids[i] && rb27_telegram_active()) return handle(i,text);
    return true; // never respond to strangers, bots or groups
}

// Limit cJSON recursion and allocations even for media/forwarded updates.
// Embedded NULs would truncate the strings compared by the command parser.
static bool small_json(const char *s, size_t len)
{
    unsigned depth = 0, fields = 0;
    bool quoted = false;
    if (!s || strlen(s)!=len || strstr(s,"\\u0000")) return false;
    for (; *s; ++s) {
        if (*s=='"') quoted = !quoted;
        else if (quoted) {
            if (*s=='\\' && s[1]) ++s;
        } else if (*s=='{' || *s=='[') {
            if (++depth>12) return false;
        } else if (*s=='}' || *s==']') {
            if (!depth) return false;
            --depth;
        } else if ((*s==',' || *s==':') && ++fields>300) return false;
    }
    return !depth && !quoted;
}

bool rb27_telegram_poll(void)
{
    // Ask for the newest update on boot. Negative offsets discard any
    // older backlog. A reboot also clears all confirmation challenges.
    static int64_t offset = -1, started;
    char *raw = NULL;
    size_t len = 0;
    if (!rb27_telegram_active()) return false;
    if (!started) started = time(NULL);
    bool ok = rb_online_telegram_poll(offset,&raw,&len);
    if (ok && !small_json(raw,len)) {
        // Oversize or deeply nested update. Resync to the latest message
        // so an unsupported attachment cannot wedge subsequent commands.
        offset = -1;
        ok = false;
    }
    cJSON *response = ok ? cJSON_ParseWithOpts(raw,NULL,true) : NULL;
    free(raw);
    const cJSON *result = item(response,"result");
    ok = cJSON_IsTrue(item(response,"ok")) && cJSON_IsArray(result) && cJSON_GetArraySize(result)<=1;
    if (ok && result->child) {
        const cJSON *update = result->child;
        int64_t id = positive_integer(item(update,"update_id"));
        ok = id && id>=offset;
        if (ok) {
            offset = id+1;
            const cJSON *message = item(update,"message");
            if (positive_integer(item(message,"date"))>=started)
                ok = dispatch(message);
        }
    }
    cJSON_Delete(response);
    atomic_store(&state,ok ? ONLINE : FAILED);
    return ok;
}
#endif
