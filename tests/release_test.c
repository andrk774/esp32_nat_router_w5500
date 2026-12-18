#include <assert.h>
#include "../main/rb_release.h"
int main(void)
{
    rb_version_t a,b;
    assert(rb_parse_version("v2.6.0-rc1",&a));
    assert(rb_parse_version("2.6.0-rc10",&b) && rb_after(b,a));
    assert(rb_parse_version("2.6.0",&a) && rb_after(a,b));
    assert(rb_parse_version("2.7.0-rc1",&b) && rb_after(b,a));
    const char *bad[] = {NULL, "", "2.7", "2..1", "2.7.0-rc", "2.7.0-rc0", "1.3.0/", "2.5.99999999999999"};
    for (size_t i=0; i<sizeof(bad)/sizeof(*bad); ++i) assert(!rb_parse_version(bad[i],&a));
    cJSON *list = cJSON_Parse(
        "[{\"tag_name\":\"v2.7.0\",\"draft\":true,\"assets\":[{\"name\":\"esp32-s3-router-2.7.0.bin\"}]},"
        "{\"tag_name\":\"v2.6.1\",\"draft\":false,\"assets\":[{\"name\":\"other.bin\"}]},"
        "{\"tag_name\":\"v2.6.0-rc1\",\"draft\":false,\"assets\":[{\"name\":\"esp32-s3-router-2.6.0-rc1.bin\"}]},"
        "{\"tag_name\":\"v2.5.0\",\"draft\":false,\"assets\":[{\"name\":\"esp32-s3-router-2.5.0.bin\"}]}]");
    assert(list && !strcmp(rb_release_channel(list,true,false),"v2.6.0-rc1"));
    assert(!rb_release_channel(list,true,true));
    assert(!rb_release_channel(list,false,false));
    cJSON_AddBoolToObject(cJSON_GetArrayItem(list,3),"prerelease",false);
    assert(!strcmp(rb_release_channel(list,false,false),"v2.5.0"));
    cJSON_Delete(list);
    puts("Release matching tests passed");
}
