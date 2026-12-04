// Tiqiaa / ZaZa USB IR dongle protocol, as spoken by the Android IR Blaster app
// (android/app/src/main/kotlin/org/nslabs/irblaster/usb/UsbProtocolFormatter.kt
//  and TiqiaaUsbLearner.kt).
//
// Plain C with no Pico SDK dependencies, so it can be unit-tested on a PC.
//
// Framing (both directions, bulk endpoints, one frame per USB packet):
//   frame   = sync, L, env, total, index, payload[L-3]       (frame size = L + 2)
//             sync = 0x02 host -> dongle, 0x01 dongle -> host
//             a message is split into `total` frames (index 1..total, same env),
//             at most 56 payload bytes per frame
//
// Messages host -> dongle:
//   'S' 'T' id mode 'E' 'N'               mode command, mode one of L S R H O C V
//                                          L = idle, S = send, R = learn, C = cancel
//   'S' 'T' id 'D' meta body... 'E' 'N'   send a signal (meta is 0 from the
//                                          transmitter, the learned meta on replay)
//
// Messages dongle -> host:
//   'S' 'T' id type meta 'E' 'N'          status, state = (meta >> 3) & 3
//                                          (0 idle, 1 send, 2 learn)
//   'S' 'T' id 'D' meta body... 'E' 'N'   learned signal
//
// Signal body: one byte per chunk, bit7 = 1 mark (LED on) / 0 space,
// bits 6..0 = duration in 16 us units; long durations continue over consecutive
// bytes of the same polarity.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifndef PROTO_MAX_PAYLOAD
#define PROTO_MAX_PAYLOAD (56 * 255)
#endif

#define PROTO_UNIT_US 16u
#define PROTO_MAX_FRAME 64u
#define PROTO_MAX_CHUNK 56u
#define PROTO_SYNC_OUT 0x02u        // host -> dongle
#define PROTO_SYNC_IN 0x01u         // dongle -> host
#define PROTO_IN_MAX_PAYLOAD 1024u  // the app's inbound reassembly buffer (0x400)

typedef enum {
    PROTO_MSG_UNKNOWN = 0,
    PROTO_MSG_MODE,
    PROTO_MSG_SEND,
} proto_msg_kind_t;

typedef void (*proto_msg_cb_t)(const uint8_t *payload, uint32_t len, void *ctx);
typedef void (*proto_frame_cb_t)(const uint8_t *frame, uint32_t len, void *ctx);

typedef struct {
    // frame assembly from the byte stream
    uint8_t frame[PROTO_MAX_FRAME];
    uint32_t frame_pos;
    uint32_t frame_need;
    // message reassembly from frames
    bool in_message;
    uint8_t env;
    uint8_t total;
    uint8_t next_index;
    uint32_t len;
    uint8_t payload[PROTO_MAX_PAYLOAD];
    // counters for debugging
    uint32_t frames_ok;
    uint32_t frames_dropped;
    uint32_t messages_ok;
} proto_t;

void proto_init(proto_t *p);

// Feed raw bytes from the bulk OUT endpoint. Calls `cb` once per complete message.
void proto_feed(proto_t *p, const uint8_t *data, uint32_t n, proto_msg_cb_t cb, void *ctx);

// Identify a reassembled host message. `id` gets the id byte, `mode` the mode
// character for PROTO_MSG_MODE. Either may be NULL.
proto_msg_kind_t proto_classify(const uint8_t *msg, uint32_t len, uint8_t *id, char *mode);

// Decode a send message into alternating durations in microseconds, starting
// with a mark. Returns the number of entries written, or -1 on a malformed message.
int proto_decode_send(const uint8_t *msg, uint32_t len, uint32_t *out_us, int max_out);

// Build a status message. Returns its length (7).
uint32_t proto_build_status(uint8_t *out, uint8_t id, char type, uint8_t state);

// Build a learned-signal message from alternating mark/space durations.
// Entries that would push the message past `max_len` are dropped.
// Returns the message length, or -1 if nothing could be encoded.
int proto_build_learned(uint8_t *out, uint32_t max_len, uint8_t id, const uint32_t *us, int count);

// Split a message into frames with the given sync byte and envelope number.
void proto_wrap(const uint8_t *msg, uint32_t len, uint8_t sync, uint8_t env, proto_frame_cb_t cb, void *ctx);
