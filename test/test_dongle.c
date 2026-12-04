// Host harness for the session logic (dongle.c) with stubbed hardware.
//
// Input lines (stdin):
//   OUT <hex>            bytes received on the bulk OUT endpoint
//   LEARNED <us> ...     a capture finished with these durations
//   TIMEOUT              the learn session timed out
//   BUSY 0|1             make learn_start / transmit report busy
// Output lines (stdout), each step ends with "SYNC":
//   IN <hex>             one frame queued for the bulk IN endpoint
//   TX <us> ...          a signal handed to the transmitter
//   LEARN_START | LEARN_STOP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dongle.h"

static int s_busy;

static void io_in(const uint8_t *frame, uint32_t len, void *ctx) {
    (void)ctx;
    printf("IN ");
    for (uint32_t i = 0; i < len; i++) printf("%02x", frame[i]);
    printf("\n");
}

static bool io_tx(const uint32_t *us, int count, void *ctx) {
    (void)ctx;
    if (s_busy) return false;
    printf("TX");
    for (int i = 0; i < count; i++) printf(" %u", us[i]);
    printf("\n");
    return true;
}

static bool io_learn_start(void *ctx) {
    (void)ctx;
    if (s_busy) return false;
    printf("LEARN_START\n");
    return true;
}

static void io_learn_stop(void *ctx) {
    (void)ctx;
    printf("LEARN_STOP\n");
}

static char line[1 << 20];
static uint8_t bytes[1 << 19];
static uint32_t us[IR_MAX_EDGES];

int main(void) {
    static dongle_t d;
    const dongle_io_t io = {io_in, io_tx, io_learn_start, io_learn_stop, NULL};
    dongle_init(&d, &io);

    while (fgets(line, sizeof(line), stdin)) {
        if (strncmp(line, "OUT ", 4) == 0) {
            uint32_t n = 0;
            for (char *p = line + 4; p[0] && p[1] && p[0] != '\n'; p += 2) {
                char hex[3] = {p[0], p[1], 0};
                bytes[n++] = (uint8_t)strtoul(hex, NULL, 16);
            }
            dongle_rx(&d, bytes, n);
        } else if (strncmp(line, "LEARNED", 7) == 0) {
            int n = 0;
            char *p = line + 7;
            char *end;
            for (;;) {
                unsigned long v = strtoul(p, &end, 10);
                if (end == p || n >= IR_MAX_EDGES) break;
                us[n++] = (uint32_t)v;
                p = end;
            }
            dongle_learned(&d, us, n);
        } else if (strncmp(line, "TIMEOUT", 7) == 0) {
            dongle_learned(&d, NULL, 0);
        } else if (strncmp(line, "BUSY", 4) == 0) {
            s_busy = atoi(line + 5);
        }
        printf("SYNC\n");
    }
    return 0;
}
