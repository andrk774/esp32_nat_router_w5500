#pragma once
#include <stdbool.h>
#include <stdint.h>

// Called by the single HTTP worker. The socket tuple must match a recent
// frame received directly by the home AP. No client-selected profile.
typedef enum {
    RB30_UNAVAILABLE, RB30_CAN_ASK, RB30_WAITING, RB30_GRANTED, RB30_DECLINED
} rb30_child_state_t;
typedef struct {
    rb30_child_state_t state;
    const char *reason;
} rb30_child_t;
bool rb30_child(uint32_t ip, uint16_t port, uint16_t local_port, bool ask, rb30_child_t *out);
