#include "dongle.h"

#include <string.h>

// Behaviour expected by the app (TiqiaaUsbLearner.kt / UsbIrTransmitter.kt):
// - Every mode command gets a status reply; the app reads the new state from it.
//   The learner aborts if the reply to 'R' does not report state 2 (learn).
// - A send message gets no reply. The transmitter ignores replies, and the
//   learner's replay accepts "no ack". Not replying means no unread packet can
//   sit in the IN endpoint and be mistaken for the reply to a later command.
// - A learned signal is sent as a 'D' message; the app then sends mode 'L'.

static void frame_out(const uint8_t *frame, uint32_t len, void *ctx) {
    dongle_t *d = (dongle_t *)ctx;
    d->io.send_in_frame(frame, len, d->io.ctx);
}

static void send_message(dongle_t *d, const uint8_t *msg, uint32_t len) {
    d->env = d->env < 0x0F ? (uint8_t)(d->env + 1) : 0x01;
    proto_wrap(msg, len, PROTO_SYNC_IN, d->env, frame_out, d);
}

static void reply_status(dongle_t *d, uint8_t id, char type) {
    uint8_t msg[7];
    const uint32_t len = proto_build_status(msg, id, type, d->state);
    send_message(d, msg, len);
}

static void stop_learning(dongle_t *d) {
    if (d->state == DONGLE_STATE_LEARN) d->io.learn_stop(d->io.ctx);
}

static void handle_mode(dongle_t *d, uint8_t id, char mode) {
    switch (mode) {
        case 'L':  // idle
        case 'C':  // cancel learning
            stop_learning(d);
            d->state = DONGLE_STATE_IDLE;
            break;
        case 'S':  // send mode (also the transmitter's handshake)
            stop_learning(d);
            d->state = DONGLE_STATE_SEND;
            break;
        case 'R':  // learn
            if (d->state != DONGLE_STATE_LEARN && d->io.learn_start(d->io.ctx)) {
                d->state = DONGLE_STATE_LEARN;
            }
            break;
        default:  // H, O, V: report the current state
            break;
    }
    reply_status(d, id, mode);
}

static void handle_send(dongle_t *d, const uint8_t *msg, uint32_t len) {
    stop_learning(d);
    if (d->state == DONGLE_STATE_LEARN) d->state = DONGLE_STATE_SEND;
    const int count = proto_decode_send(msg, len, d->scratch, IR_MAX_EDGES);
    if (count > 0) d->io.transmit(d->scratch, count, d->io.ctx);
}

static void on_message(const uint8_t *msg, uint32_t len, void *ctx) {
    dongle_t *d = (dongle_t *)ctx;
    uint8_t id = 0;
    char mode = 0;

    switch (proto_classify(msg, len, &id, &mode)) {
        case PROTO_MSG_MODE:
            handle_mode(d, id, mode);
            break;
        case PROTO_MSG_SEND:
            handle_send(d, msg, len);
            break;
        default:
            break;
    }
}

void dongle_init(dongle_t *d, const dongle_io_t *io) {
    memset(d, 0, sizeof(*d));
    d->io = *io;
    proto_init(&d->proto);
}

void dongle_rx(dongle_t *d, const uint8_t *data, uint32_t n) {
    proto_feed(&d->proto, data, n, on_message, d);
}

void dongle_learned(dongle_t *d, const uint32_t *us, int count) {
    if (d->state != DONGLE_STATE_LEARN) return;  // stale result
    d->state = DONGLE_STATE_IDLE;                // the receiver stops after one capture
    if (count <= 0) return;                      // timeout: the app gives up on its own

    d->msg_id = (uint8_t)(d->msg_id + 1);
    if (d->msg_id == 0) d->msg_id = 1;
    const int len = proto_build_learned(d->out, sizeof(d->out), d->msg_id, us, count);
    if (len > 0) send_message(d, d->out, (uint32_t)len);
}

void dongle_reset(dongle_t *d) {
    stop_learning(d);
    d->state = DONGLE_STATE_IDLE;
    proto_init(&d->proto);
}
