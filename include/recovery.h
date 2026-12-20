#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct cJSON cJSON;

// Check after NVS init, then mount /data and call recovery_boot before reading settings.
bool recovery_allow_format(void);
bool rb29_settings_valid(void);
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
cJSON *recovery_parse_action_json(const char *json);

// A separate local copy survives a successful OTA and subsequent settings trials.
// Restoring the copy starts a normal, reversible settings trial.
esp_err_t recovery_backup_before_ota(void);
esp_err_t recovery_migrate_ota(void);
bool recovery_has_ota_backup(void);
esp_err_t recovery_restore_ota_backup(void);

bool recovery_has_version(unsigned i);
esp_err_t recovery_version(unsigned i, bool load);
esp_err_t recovery_rehearse(unsigned slot,unsigned *items);

// The order and width of these numeric fields are part of the v1 job format.
// Selector 3 is the live source for a comparison, or a manual target for edits.
#define RECOVERY_FIELDS 5
#define RECOVERY_LIVE 3
typedef struct {
    uint16_t mask, before[RECOVERY_FIELDS], after[RECOVERY_FIELDS];
} recovery_patch_t;
esp_err_t recovery_prepare(unsigned from, unsigned slot, const cJSON *fields, cJSON *out,
                           recovery_patch_t *patch);
bool recovery_patch_rows(const recovery_patch_t *patch, cJSON *rows);
bool recovery_patch_valid(const recovery_patch_t *patch);
esp_err_t recovery_apply_patch(const recovery_patch_t *patch);
