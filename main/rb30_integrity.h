#pragma once
#include <stdbool.h>
#include "cJSON.h"

// A partial response (Mini, low RAM or allocation failure) cannot establish
// that every module passed. Keep known failures even when other checks lack data.
static inline void rb30_integrity(cJSON *root)
{
    cJSON *health=cJSON_GetObjectItemCaseSensitive(root,"health");
    cJSON *ok=cJSON_GetObjectItemCaseSensitive(health,"integrity");
    if (!cJSON_IsTrue(ok)) return;
    const char *const checks[][2]={{"family","error"},{"sensors","invalid"},{"radio","storageError"}};
    bool incomplete=false;
    for (unsigned i=0;i<sizeof(checks)/sizeof(*checks);i++) {
        cJSON *module=cJSON_GetObjectItemCaseSensitive(root,checks[i][0]);
        cJSON *error=cJSON_GetObjectItemCaseSensitive(module,checks[i][1]);
        if (cJSON_IsTrue(error)) {
            cJSON_SetBoolValue(ok,false);
            return;
        }
        if (!cJSON_IsFalse(error)) incomplete=true;
    }
    if (incomplete) cJSON_DeleteItemFromObjectCaseSensitive(health,"integrity");
}
