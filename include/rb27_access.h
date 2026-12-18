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

/* The single HTTP worker selects a session on every authenticated request. */
#define RB_ACCESS_MAX_AGE_SEC (12 * 3600)
typedef enum { RB_NONE, RB_ADMIN, RB_OBSERVER, RB_STAFF1, RB_STAFF2, RB_STAFF3 } rb_role_t;
bool rb_access_peer(const char *ip);
bool rb_access_distinct(const char *password);
bool rb_access_staff(int id);
const char *rb_access_role(rb_role_t role);
rb_role_t rb_access_signin(const char *role, const char *ip, const char *pass,
                          const char *code, char token[33]);
rb_role_t rb_access_resume(const char *token, const char *ip, bool activity);
void rb_access_logout(bool all);
bool rb_access_granted(rb_role_t role, const char *action);
void rb_access_expiry_notice(void);
