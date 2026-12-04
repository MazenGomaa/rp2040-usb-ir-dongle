// Dongle session logic: turns host messages into IR actions and status replies.
// No Pico SDK dependencies; the hardware is reached through dongle_io_t.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "tiqiaa_proto.h"

#ifndef IR_MAX_EDGES
#define IR_MAX_EDGES 2048
#endif

enum {
    DONGLE_STATE_IDLE = 0,
    DONGLE_STATE_SEND = 1,
    DONGLE_STATE_LEARN = 2,
};

typedef struct {
    // Queue one frame (sync 0x01) for the bulk IN endpoint.
    void (*send_in_frame)(const uint8_t *frame, uint32_t len, void *ctx);
    // Copy and transmit a signal. Returns false if the transmitter is busy.
    bool (*transmit)(const uint32_t *us, int count, void *ctx);
    // Start / stop listening for a remote. learn_start returns false if busy.
    bool (*learn_start)(void *ctx);
    void (*learn_stop)(void *ctx);
    void *ctx;
} dongle_io_t;

typedef struct {
    proto_t proto;
    dongle_io_t io;
    uint8_t state;
    uint8_t env;     // envelope counter for frames we send
    uint8_t msg_id;  // id byte for learned-signal messages
    uint32_t scratch[IR_MAX_EDGES];
    uint8_t out[PROTO_IN_MAX_PAYLOAD];
} dongle_t;

void dongle_init(dongle_t *d, const dongle_io_t *io);

// Bytes received on the bulk OUT endpoint.
void dongle_rx(dongle_t *d, const uint8_t *data, uint32_t n);

// Result of a learn session: alternating mark/space durations starting with a
// mark, or count <= 0 if listening ended without a signal (timeout).
void dongle_learned(dongle_t *d, const uint32_t *us, int count);

// Host went away (USB unmounted): stop learning, forget partial messages.
void dongle_reset(dongle_t *d);
