#include "tiqiaa_proto.h"

#include <string.h>

#define FRAME_HEADER 5u  // sync, L, env, total, index

static const char MODE_CHARS[] = "LSRHOCV";

void proto_init(proto_t *p) {
    memset(p, 0, sizeof(*p));
}

static void reset_message(proto_t *p) {
    p->in_message = false;
    p->len = 0;
    p->next_index = 0;
}

static void handle_frame(proto_t *p, const uint8_t *f, uint32_t size, proto_msg_cb_t cb, void *ctx) {
    const uint8_t env = f[2];
    const uint8_t total = f[3];
    const uint8_t index = f[4];
    const uint8_t *data = f + FRAME_HEADER;
    const uint32_t data_len = size - FRAME_HEADER;

    if (total == 0 || index == 0 || index > total) {
        p->frames_dropped++;
        return;
    }

    if (index == 1) {
        // A first frame always starts a new message, abandoning any partial one.
        p->in_message = true;
        p->env = env;
        p->total = total;
        p->next_index = 1;
        p->len = 0;
    } else if (!p->in_message || env != p->env || total != p->total || index != p->next_index) {
        p->frames_dropped++;
        reset_message(p);
        return;
    }

    if (p->len + data_len > sizeof(p->payload)) {
        p->frames_dropped++;
        reset_message(p);
        return;
    }

    memcpy(p->payload + p->len, data, data_len);
    p->len += data_len;
    p->next_index++;
    p->frames_ok++;

    if (index == total) {
        p->messages_ok++;
        if (cb) cb(p->payload, p->len, ctx);
        reset_message(p);
    }
}

void proto_feed(proto_t *p, const uint8_t *data, uint32_t n, proto_msg_cb_t cb, void *ctx) {
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t b = data[i];

        if (p->frame_pos == 0) {
            // Hunt for the sync byte.
            if (b != PROTO_SYNC_OUT) continue;
            p->frame[p->frame_pos++] = b;
            continue;
        }

        if (p->frame_pos == 1) {
            // Length byte: L = data_len + 3, total frame size = L + 2.
            const uint32_t size = (uint32_t)b + 2u;
            if (b < 3u || size > PROTO_MAX_FRAME) {
                p->frames_dropped++;
                p->frame_pos = 0;
                // This byte might itself be a sync byte.
                if (b == PROTO_SYNC_OUT) p->frame[p->frame_pos++] = b;
                continue;
            }
            p->frame_need = size;
            p->frame[p->frame_pos++] = b;
            continue;
        }

        p->frame[p->frame_pos++] = b;
        if (p->frame_pos == p->frame_need) {
            handle_frame(p, p->frame, p->frame_need, cb, ctx);
            p->frame_pos = 0;
            p->frame_need = 0;
        }
    }
}

proto_msg_kind_t proto_classify(const uint8_t *msg, uint32_t len, uint8_t *id, char *mode) {
    if (len < 6 || msg[0] != 'S' || msg[1] != 'T') return PROTO_MSG_UNKNOWN;
    if (msg[len - 2] != 'E' || msg[len - 1] != 'N') return PROTO_MSG_UNKNOWN;
    if (id) *id = msg[2];

    if (msg[3] == 'D') return len >= 8 ? PROTO_MSG_SEND : PROTO_MSG_UNKNOWN;

    if (len == 6 && msg[3] != 0 && strchr(MODE_CHARS, msg[3]) != NULL) {
        if (mode) *mode = (char)msg[3];
        return PROTO_MSG_MODE;
    }
    return PROTO_MSG_UNKNOWN;
}

int proto_decode_send(const uint8_t *msg, uint32_t len, uint32_t *out_us, int max_out) {
    if (proto_classify(msg, len, NULL, NULL) != PROTO_MSG_SEND) return -1;

    const uint8_t *body = msg + 5;          // after 'S' 'T' id 'D' meta
    const uint32_t body_len = len - 5 - 2;  // minus trailing 'E' 'N'

    int count = 0;
    bool cur_mark = false;

    for (uint32_t i = 0; i < body_len; i++) {
        const bool mark = (body[i] & 0x80u) != 0;
        const uint32_t us = (uint32_t)(body[i] & 0x7Fu) * PROTO_UNIT_US;
        if (us == 0) continue;  // zero-length chunks carry no edge

        if (count == 0) {
            if (!mark) continue;  // signals must start with a mark; skip leading spaces
            out_us[count++] = us;
            cur_mark = true;
            continue;
        }

        if (mark == cur_mark) {
            out_us[count - 1] += us;  // continuation of a long mark or space
        } else {
            if (count >= max_out) return -1;
            out_us[count++] = us;
            cur_mark = mark;
        }
    }

    return count;
}

uint32_t proto_build_status(uint8_t *out, uint8_t id, char type, uint8_t state) {
    out[0] = 'S';
    out[1] = 'T';
    out[2] = id;
    out[3] = (uint8_t)type;
    out[4] = (uint8_t)((state & 0x3u) << 3);
    out[5] = 'E';
    out[6] = 'N';
    return 7;
}

int proto_build_learned(uint8_t *out, uint32_t max_len, uint8_t id, const uint32_t *us, int count) {
    if (max_len < 8 || count <= 0) return -1;

    uint32_t n = 0;
    out[n++] = 'S';
    out[n++] = 'T';
    out[n++] = id;
    out[n++] = 'D';
    out[n++] = 0x00;  // meta

    const uint32_t body_limit = max_len - 2;  // room for 'E' 'N'
    int encoded = 0;
    uint32_t n_before_entry = n;

    for (int i = 0; i < count; i++) {
        uint32_t units = (us[i] + PROTO_UNIT_US / 2) / PROTO_UNIT_US;
        if (units == 0) units = 1;
        const uint32_t bytes_needed = (units + 126u) / 127u;
        if (n + bytes_needed > body_limit) {
            // Truncated: keep whole entries and end on a mark, not a dangling space.
            if ((encoded & 1) == 0 && encoded > 0) {
                n = n_before_entry;
                encoded--;
            }
            break;
        }

        n_before_entry = n;
        const uint8_t mark = (i & 1) == 0 ? 0x80u : 0x00u;
        while (units > 0) {
            const uint32_t chunk = units > 127u ? 127u : units;
            out[n++] = (uint8_t)(mark | chunk);
            units -= chunk;
        }
        encoded++;
    }

    if (encoded == 0) return -1;
    out[n++] = 'E';
    out[n++] = 'N';
    return (int)n;
}

void proto_wrap(const uint8_t *msg, uint32_t len, uint8_t sync, uint8_t env, proto_frame_cb_t cb, void *ctx) {
    const uint32_t total = len == 0 ? 1 : (len + PROTO_MAX_CHUNK - 1) / PROTO_MAX_CHUNK;
    uint8_t frame[PROTO_MAX_FRAME];
    uint32_t offset = 0;

    for (uint32_t index = 1; index <= total; index++) {
        const uint32_t take = (len - offset) > PROTO_MAX_CHUNK ? PROTO_MAX_CHUNK : (len - offset);
        frame[0] = sync;
        frame[1] = (uint8_t)(take + 3);
        frame[2] = env;
        frame[3] = (uint8_t)total;
        frame[4] = (uint8_t)index;
        memcpy(frame + FRAME_HEADER, msg + offset, take);
        cb(frame, FRAME_HEADER + take, ctx);
        offset += take;
    }
}
