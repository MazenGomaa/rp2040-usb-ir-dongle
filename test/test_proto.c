// Host harness: reads the raw USB OUT byte stream on stdin, prints one line per
// decoded message: "M <mode>" for a mode command, "D <us> <us> ..." for a signal.
// Build: gcc -I../src -o test_proto test_proto.c ../src/tiqiaa_proto.c

#include <stdio.h>
#include <stdlib.h>

#include "tiqiaa_proto.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define MAX_EDGES 4096

static void on_msg(const uint8_t *msg, uint32_t len, void *ctx) {
    (void)ctx;
    uint8_t id;
    char mode;
    switch (proto_classify(msg, len, &id, &mode)) {
        case PROTO_MSG_MODE:
            printf("M %c\n", mode);
            break;
        case PROTO_MSG_SEND: {
            static uint32_t us[MAX_EDGES];
            int n = proto_decode_send(msg, len, us, MAX_EDGES);
            printf("D");
            for (int i = 0; i < n; i++) printf(" %u", us[i]);
            printf("\n");
            break;
        }
        default:
            printf("U\n");
    }
}

int main(void) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);  // text mode would stop at 0x1A and rewrite 0x0D 0x0A
#endif
    static proto_t p;
    proto_init(&p);
    uint8_t buf[37];  // odd size so reads split frames at arbitrary points
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) proto_feed(&p, buf, (uint32_t)n, on_msg, NULL);
    fprintf(stderr, "frames_ok=%u dropped=%u messages=%u\n", p.frames_ok, p.frames_dropped, p.messages_ok);
    return 0;
}
