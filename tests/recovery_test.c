// Host test with ESP-IDF's cJSON, two in-memory NVS namespaces and a real
// temporary file. Reset globals on boot to keep only persistent state.
#include <setjmp.h>
static char snapshot[128];
#define RECOVERY_PATH snapshot
#include "../main/recovery.c"

enum { SETTINGS = 1, MARKER = 2 };
static struct item {
    unsigned ns;
    nvs_entry_info_t info;
    size_t len;
    uint8_t data[16384];
} records[24];
#define END (records + sizeof(records) / sizeof(*records))
static const char *fail_key;
static bool ota;
static jmp_buf reboot;
bool ota_trial_pending(void) { return ota; }
_Noreturn void esp_restart(void) { longjmp(reboot, 1); }

static struct item *lookup(unsigned ns, const char *key)
{
    for (struct item *i = records; i < END; ++i)
        if (i->ns == ns && (!key || !strcmp(key, i->info.key))) return i;
    return NULL;
}

int nvs_open(const char *ns, nvs_open_mode_t mode, unsigned *h)
{
    assert(!strcmp(ns, PARAM_NAMESPACE) || !strcmp(ns, RECOVERY_NS));
    *h = !strcmp(ns, PARAM_NAMESPACE) ? SETTINGS : MARKER;
    return mode == NVS_READONLY && !lookup(*h, NULL) ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}

static int store(unsigned h, const char *key, nvs_type_t type, const void *data, size_t len)
{
    if (fail_key && !strcmp(fail_key, key)) {
        fail_key = NULL;
        return ESP_FAIL;
    }
    struct item *i = lookup(h, key);
    if (!i) i = lookup(0, NULL);
    assert(i && len <= sizeof(i->data) && strlen(key) < sizeof(i->info.key));
    i->ns = h;
    strcpy(i->info.key, key);
    i->info.type = type;
    i->len = len;
    memcpy(i->data, data, len);
    return ESP_OK;
}

static int load(unsigned h, const char *key, nvs_type_t type, void *data, size_t *len)
{
    struct item *i = lookup(h, key);
    if (!i) return ESP_ERR_NVS_NOT_FOUND;
    assert(i->info.type == type);
    if (data) {
        assert(*len >= i->len);
        memcpy(data, i->data, i->len);
    }
    *len = i->len;
    return ESP_OK;
}

int nvs_entry_find_in_handle(unsigned h, nvs_type_t type, nvs_iterator_t *it)
{
    assert(type == NVS_TYPE_ANY && h == SETTINGS);
    *it = lookup(h, NULL);
    return *it ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}
int nvs_entry_next(nvs_iterator_t *it)
{
    while (++*it < END) if ((*it)->ns == SETTINGS) return ESP_OK;
    *it = NULL;
    return ESP_ERR_NVS_NOT_FOUND;
}
int nvs_entry_info(nvs_iterator_t it, nvs_entry_info_t *info) { *info = it->info; return ESP_OK; }
void nvs_release_iterator(nvs_iterator_t it) {}
void nvs_close(unsigned h) {}
int nvs_commit(unsigned h) { return ESP_OK; }
int nvs_erase_key(unsigned h, const char *key)
{
    struct item *i = lookup(h, key);
    if (!i) return ESP_ERR_NVS_NOT_FOUND;
    i->ns = 0;
    return ESP_OK;
}
int nvs_erase_all(unsigned h)
{
    assert(h == SETTINGS);
    for (struct item *i = records; i < END; ++i) if (i->ns == h) i->ns = 0;
    return ESP_OK;
}

static esp_err_t try_boot(void)
{
    phase = IDLE;
    now = 12000;
    deadline = checksum = 0;
    expire = NULL;
    reverted = false;
    return recovery_boot();
}
static void boot(void)
{
    assert(try_boot() == ESP_OK);
}
static void status(bool pending, int seconds, bool rolled_back)
{
    cJSON *root = cJSON_CreateObject();
    recovery_status(root);
    cJSON *trial = cJSON_GetObjectItem(root, "trial");
    assert(cJSON_IsTrue(cJSON_GetObjectItem(trial, "pending")) == pending);
    assert(cJSON_GetObjectItem(trial, "remaining")->valueint == seconds);
    assert(cJSON_IsTrue(cJSON_GetObjectItem(trial, "reverted")) == rolled_back);
    cJSON_Delete(root);
}
static void save(const char *ssid)
{
    assert(recovery_begin() == ESP_OK);
    assert(!recovery_allow_format());
    assert(recovery_finish(nvs_set_str(SETTINGS, "ap_ssid", ssid)) == ESP_OK);
    assert(recovery_pending() && recovery_confirm() == ESP_ERR_INVALID_STATE);
}

int main(void)
{
    const char *tariffs="{\"module\":\"radio\",\"op\":\"plans\",\"plans\":[{\"day\":512,\"night\":1024,\"rate\":100},{\"day\":10}]}";
    assert(!recovery_parse_json(tariffs)); // imports stay at depth two
    cJSON *body=recovery_parse_action_json(tariffs);
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(body,"plans"))==2);
    cJSON_Delete(body);
    assert(!recovery_parse_action_json("{\"plans\":[{\"day\":[]}]}"));
    assert(!recovery_parse_action_json("{\"plans\":[{\"day\":\"a\\u0000b\"}]}"));
    assert(!nvs_set_str(SETTINGS,"ap_ip","999.168.4.1"));
    assert(!rb29_settings_valid());
    assert(!nvs_set_str(SETTINGS,"ap_ip","192.168.4.1"));
    assert(rb29_settings_valid());
    memset(records,0,sizeof(records));
    char dir[] = "/tmp/settings-test-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(snapshot, sizeof(snapshot), "%s/RBTRIAL.BIN", dir);
    boot();
    assert(recovery_allow_format());
    ota = true;
    assert(recovery_begin() == ESP_ERR_INVALID_STATE);
    ota = false;
    fail_key = "marker";
    assert(recovery_begin() == ESP_FAIL);
    assert(!recovery_pending() && recovery_allow_format() && access(snapshot, F_OK));
    save("initial");
    boot();
    status(true, 180, false);
    now += 179000001;
    status(true, 1, false);
    assert(recovery_begin() == ESP_ERR_INVALID_STATE);
    now += 999999;
    assert(recovery_confirm() == ESP_ERR_INVALID_STATE);
    if (!setjmp(reboot)) { expire(NULL); assert(false); }
    boot();
    status(false, 0, true);
    assert(!lookup(SETTINGS, NULL) && recovery_allow_format());
    save("Роутер");
    boot();
    assert(recovery_confirm() == ESP_OK && !expire);
    assert(access(snapshot, F_OK) && !recovery_pending());
    boot();
    status(false, 0, false);
    assert(!strcmp((char *)lookup(SETTINGS, "ap_ssid")->data, "Роутер"));

    // The encrypted HTTP envelope gets the full JSON, even above the old 16 KiB limit.
    uint8_t profile[12000];
    for (size_t i = 0; i < sizeof(profile); ++i) profile[i] = i;
    nvs_set_blob(SETTINGS, "router_v1", profile, sizeof(profile));
    nvs_set_blob(SETTINGS, "rb_options", "token", 5);
    nvs_set_str(SETTINGS, "ap_passwd", "sensitive");
    nvs_set_str(SETTINGS, "web_password", "salt:hash");
    nvs_set_u64(SETTINGS, "uint64", UINT64_MAX);
    nvs_set_i64(SETTINGS, "int64", INT64_MIN);
    nvs_set_u32(SETTINGS, "uint32", UINT32_MAX);
    nvs_set_i32(SETTINGS, "int32", INT32_MIN);
    char *full = recovery_export(true);
    char *plain = recovery_export(false);
    assert(full && strlen(full) > 24000 && strstr(full, "sensitive"));
    assert(plain && !strstr(plain, "router_v1") && !strstr(plain, "rb_options") &&
           !strstr(plain, "sensitive") && !strstr(plain, "web_password"));
    assert(recovery_import(full, false) == ESP_ERR_INVALID_ARG);
    assert(recovery_import(plain, false) == ESP_OK);
    free(plain);
    boot();
    assert(recovery_confirm() == ESP_OK && lookup(SETTINGS, "web_password"));
    nvs_erase_all(SETTINGS);
    assert(recovery_import(full, true) == ESP_OK);
    boot();
    assert(recovery_confirm() == ESP_OK);
    char *copy = recovery_export(true);
    assert(!strcmp(full, copy));
    free(copy);

    const char *invalid[] = {
        "[]", "[[[{}]]]", "[{}]", "[]trailing",
        "[{\"key\":\"x\",\"type\":1,\"val\":256}]",
        "[{\"key\":\"x\",\"type\":4,\"val\":1.5}]",
        "[{\"key\":\"x\",\"type\":66,\"val\":\"fg\"}]",
        "[{\"key\":\"x\",\"type\":33,\"val\":\"a\\u0000b\"}]",
        "[{\"key\":\"x\",\"type\":1,\"val\":1},{\"key\":\"x\",\"type\":1,\"val\":2}]",
        "[{\"key\":\"x\",\"type\":1,\"val\":1},{\"key\":\"y\",\"type\":66,\"val\":\"0\"}]"
    };
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i)
        assert(recovery_import(invalid[i], true) == ESP_ERR_INVALID_ARG);
    assert(recovery_allow_format());
    assert(recovery_begin() == ESP_OK);
    nvs_erase_all(SETTINGS);
    fail_key = "web_password"; // partial write during boot recovery must stop startup
    assert(try_boot() != ESP_OK);
    assert(recovery_pending() && !recovery_allow_format() && !lookup(SETTINGS, "web_password"));
    assert(recovery_boot() == ESP_OK && lookup(SETTINGS, "web_password"));
    assert(recovery_begin() == ESP_OK);
    nvs_erase_all(SETTINGS);
    boot(); // lost power part-way through writing
    status(false, 0, true);
    fail_key = "int64";
    assert(recovery_import(full, true) == ESP_FAIL);
    assert(!recovery_pending());
    assert(recovery_begin() == ESP_OK);
    fail_key = "marker"; // final arm failed, roll back without trying the new profile
    assert(recovery_finish(nvs_set_str(SETTINGS, "ap_ssid", "failed")) == ESP_FAIL);
    assert(!recovery_pending());
    assert(recovery_begin() == ESP_OK);
    fail_key = "web_password"; // failed restore must retry from the snapshot at boot
    if (!setjmp(reboot)) { recovery_finish(ESP_FAIL); assert(false); }
    assert(!recovery_allow_format());
    boot();
    status(false, 0, true);
    assert(lookup(SETTINGS, "web_password"));
    save("test");
    boot();
    boot(); // reset before confirmation
    status(false, 0, true);
    save("test");
    timer_failure = true;
    boot();
    timer_failure = false;
    status(false, 0, true);
    copy = recovery_export(true);
    assert(!strcmp(full, copy));
    free(copy);
    free(full);

    save("test");
    boot();
    FILE *f = fopen(snapshot, "wb");
    assert(f && fputs("[]", f) >= 0 && !fclose(f));
    assert(try_boot() != ESP_OK); // corrupted snapshot must not erase the live configuration
    assert(recovery_pending() && !recovery_allow_format() && lookup(SETTINGS, "web_password"));
    recovery_reset();
    assert(!recovery_pending() && recovery_allow_format() && !rmdir(dir));
    puts("Settings trial and recovery tests passed");
}
