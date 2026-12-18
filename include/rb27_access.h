#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "cJSON.h"

/* Owned by the single web server task after boot. */
typedef struct { char cert[2048], key[1856]; } rb_tls_pair_t;
void rb27_access_reset(void);
bool rb_access_ready(void);
bool rb_access_required(void);
bool rb_access_tls(void);
esp_err_t rb_access_pair(rb_tls_pair_t *pair);
bool rb_access_totp(void);
bool rb_access_observer(void);
bool rb_access_check(bool observer, const char *password, const char *code);
bool rb_access_bearer(const char *value);
bool rb_access_allowed(bool extra, const cJSON *request);
void rb_access_limit_status(bool extra, cJSON *root);
unsigned rb_access_retry(const char *ip);
void rb_access_login(const char *ip, const char *role, bool success);
void rb_access_audit(const char *ip, const char *role, const char *module, const char *op);
void rb_access_cancel(void);
