#include <assert.h>
#include <stdio.h>
#include "../main/rb30_integrity.h"
static void check(const char *json,int expected)
{
    cJSON *root=cJSON_Parse(json);
    assert(root);
    rb30_integrity(root);
    cJSON *result=cJSON_GetObjectItem(cJSON_GetObjectItem(root,"health"),"integrity");
    if (expected<0) assert(!result);
    else assert(expected ? cJSON_IsTrue(result) : cJSON_IsFalse(result));
    cJSON_Delete(root);
}
int main(void)
{
    check("{\"health\":{\"integrity\":true},\"family\":{\"error\":false}}",-1);
    check("{\"health\":{\"integrity\":false}}",0);
    check("{\"health\":{\"integrity\":true},\"radio\":{\"storageError\":true}}",0);
    check("{\"health\":{\"integrity\":true},\"family\":{\"error\":false},\"radio\":{\"storageError\":false},\"sensors\":{\"invalid\":false}}",1);
    puts("Complete, failed and partial checks passed");
}
