#include <assert.h>
#include "../main/rb27_update.h"

#define TARGET "esp32-s3-router-2.7.0-rc2"
#define HASH "00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF"
static cJSON *release(const char *suffix)
{
    char data[600];
    snprintf(data, sizeof(data),
        "{\"draft\":false,\"prerelease\":true,\"tag_name\":\"v2.7.0-rc2\",\"assets\":[{"
        "\"name\":\"" TARGET "%s.bin\",\"browser_download_url\":\"" RB_ASSETS "/v2.7.0-rc2/" TARGET "%s.bin\","
        "\"digest\":\"sha256:" HASH "\",\"size\":2000000}]}", suffix, suffix);
    cJSON *json = cJSON_Parse(data);
    assert(json);
    return json;
}

int main(void)
{
    const char *tag = "v2.7.0-rc2", *current = "2.7.0-rc1";
    rb_asset_t file;
    cJSON *meta = release("");
    assert(rb_select_asset(meta, tag, current, false, &file));
    assert(!strcmp(file.tag, tag) && file.length == 2000000 && file.digest[31] == 255);
    assert(!rb_select_asset(meta, "", current, false, &file)); // latest excludes prereleases
    assert(!rb_select_asset(meta, tag, current, true, &file)); // no downgrade of policy
    assert(!rb_select_asset(meta, tag, "2.7.0", false, &file));
    assert(!rb_select_asset(meta, "v2.7.1", current, false, &file));
    assert(!rb_new_tag("v3.2.1/extra", current));
    assert(!rb_new_tag("v2.7.0-rc1", current));
    assert(rb_new_tag("v2.7.0", current));
    cJSON_Delete(meta);
    meta = release(".signed");
    assert(rb_select_asset(meta, tag, current, true, &file));
    cJSON *item = cJSON_GetObjectItem(meta, "assets")->child;
    cJSON_SetNumberValue(cJSON_GetObjectItem(item, "size"), 12.5);
    assert(!rb_select_asset(meta, tag, current, true, &file));
    cJSON_SetNumberValue(cJSON_GetObjectItem(item, "size"), 6000000);
    assert(!rb_select_asset(meta, tag, current, true, &file));
    cJSON_SetNumberValue(cJSON_GetObjectItem(item, "size"), 2000000);
    cJSON_SetValuestring(cJSON_GetObjectItem(item, "browser_download_url"), "https://example.org/x");
    assert(!rb_select_asset(meta, tag, current, true, &file));
    cJSON_SetValuestring(cJSON_GetObjectItem(item, "browser_download_url"), file.url);
    assert(rb_select_asset(meta, tag, current, true, &file));
    cJSON_SetValuestring(cJSON_GetObjectItem(item, "digest"), "sha256:x");
    assert(!rb_select_asset(meta, tag, current, true, &file));
    cJSON_Delete(meta);
    assert(rb_asset_redirect("https://release-assets.githubusercontent.com/github/test?hello=world"));
    assert(!rb_asset_redirect("http://release-assets.githubusercontent.com/foo"));
    assert(!rb_asset_redirect("https://release-assets.githubusercontent.com.example.com/foo"));
    assert(!rb_asset_redirect("https://release-assets.githubusercontent.com@evil.example/test"));
    assert(!rb_asset_redirect("https://objects.githubusercontent.com/foo\r\nX: 1"));
    uint8_t data[] = "examplefirmware12345678\x08" RB_TRAILER;
    size_t n, s;
    assert(rb_signed_size(data, sizeof(data) - 1, &n, &s));
    assert(n == 15 && s == 8);
    assert(!rb_signed_size(data, sizeof(data) - 2, &n, &s));
    assert(!rb_signed_size(data, 1, &n, &s));
    data[sizeof(data) - 1 - sizeof(RB_TRAILER)] = 73;
    assert(!rb_signed_size(data, sizeof(data) - 1, &n, &s));
    puts("OTA release and signature envelope tests passed");
}
