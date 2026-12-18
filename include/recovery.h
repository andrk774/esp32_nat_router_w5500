#pragma once

#include <stdbool.h>
#include "esp_err.h"

typedef struct cJSON cJSON;

// Check after NVS init, then mount /data and call recovery_boot before reading settings.
bool recovery_allow_format(void);
// On failure settings may be partial. Retry before starting any network services.
esp_err_t recovery_boot(void);
void recovery_reset(void); // Explicit factory reset only.

// The HTTP server serializes writes. Pair every successful begin with finish,
// including on a write error. Restart on success to start the confirmation window.
esp_err_t recovery_begin(void);
esp_err_t recovery_finish(esp_err_t result);
bool recovery_pending(void);
void recovery_status(cJSON *root);
esp_err_t recovery_confirm(void);

// Full backups must be encrypted before they leave the device. Plain imports
// merge non-sensitive values, preserving the existing passwords and profiles.
char *recovery_export(bool full);
esp_err_t recovery_import(const char *json, bool full);
cJSON *recovery_parse_json(const char *json);

// A separate local copy survives a successful OTA and subsequent settings trials.
// Restoring the copy starts a normal, reversible settings trial.
esp_err_t recovery_backup_before_ota(void);
esp_err_t recovery_migrate_ota(void);
bool recovery_has_ota_backup(void);
esp_err_t recovery_restore_ota_backup(void);

bool recovery_has_version(unsigned i);
esp_err_t recovery_version(unsigned i, bool load);
