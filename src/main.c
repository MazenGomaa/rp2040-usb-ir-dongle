// RP2040 USB IR dongle compatible with the Android IR Blaster app
// (iodn/android-ir-blaster), emulating a Tiqiaa Tview / ZaZa dongle.
//
// Core 0: USB (TinyUSB vendor class) + session logic.
// Core 1: IR transmit and receive with microsecond timing.

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "dongle.h"
#include "ir_io.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "status_led.h"
#include "tusb.h"

// ---------------------------------------------------------------------------
// Bulk IN queue. The app reads the IN endpoint one 64-byte USB packet at a time
// and expects exactly one frame at the start of each packet, so frames are
// sent one per transfer: the next one goes out only after the previous
// transfer has completed.
// ---------------------------------------------------------------------------

#define IN_QUEUE_LEN 32  // a full learned signal is at most 19 frames

static uint8_t s_in_frames[IN_QUEUE_LEN][PROTO_MAX_FRAME];
static uint8_t s_in_lens[IN_QUEUE_LEN];
static uint32_t s_in_head, s_in_tail;
static volatile bool s_in_busy;

static void in_queue_clear(void) {
    s_in_head = s_in_tail = 0;
    s_in_busy = false;
}

static void in_queue_push(const uint8_t *frame, uint32_t len, void *ctx) {
    (void)ctx;
    const uint32_t next = (s_in_head + 1) % IN_QUEUE_LEN;
    if (next == s_in_tail || len > PROTO_MAX_FRAME) {
        printf("IN queue full, frame dropped\n");
        return;
    }
    memcpy(s_in_frames[s_in_head], frame, len);
    s_in_lens[s_in_head] = (uint8_t)len;
    s_in_head = next;
}

static void in_queue_pump(void) {
    if (!tud_mounted()) {
        in_queue_clear();
        return;
    }
    if (s_in_busy || s_in_head == s_in_tail) return;
    if (tud_vendor_write_available() < CFG_TUD_VENDOR_TX_BUFSIZE) return;  // FIFO not empty yet

    s_in_busy = true;
    tud_vendor_write(s_in_frames[s_in_tail], s_in_lens[s_in_tail]);
    tud_vendor_write_flush();
    s_in_tail = (s_in_tail + 1) % IN_QUEUE_LEN;
}

void tud_vendor_tx_cb(uint8_t itf, uint32_t sent_bytes) {
    (void)itf;
    (void)sent_bytes;
    s_in_busy = false;
}

// ---------------------------------------------------------------------------
// Session glue
// ---------------------------------------------------------------------------

static dongle_t s_dongle;

static bool io_transmit(const uint32_t *us, int count, void *ctx) {
    (void)ctx;
    const bool ok = ir_transmit(us, count);
    printf(ok ? "send %d entries\n" : "busy: dropped signal (%d entries)\n", count);
    if (!ok) status_led_event(STATUS_EVENT_FAILED);
    return ok;
}

static bool io_learn_start(void *ctx) {
    (void)ctx;
    printf("learn: listening\n");
    return ir_learn_start();
}

static void io_learn_stop(void *ctx) {
    (void)ctx;
    printf("learn: stopped\n");
    ir_learn_stop();
}

int main(void) {
    stdio_init_all();  // UART0 debug output (GP0 TX, 115200)

    ir_init();
    multicore_launch_core1(ir_core1_main);
    status_led_init();

    const dongle_io_t io = {
        .send_in_frame = in_queue_push,
        .transmit = io_transmit,
        .learn_start = io_learn_start,
        .learn_stop = io_learn_stop,
        .ctx = NULL,
    };
    dongle_init(&s_dongle, &io);
    in_queue_clear();
    tusb_init();

    printf("IR dongle ready: VID %04x PID %04x, TX GP%d at %d Hz, RX GP%d\n", USB_VID, USB_PID, IR_TX_PIN,
           IR_CARRIER_HZ, IR_RX_PIN);

    uint8_t rx[64];
    for (;;) {
        tud_task();

        const uint32_t *us;
        int count;
        if (ir_learn_poll(&us, &count)) {
            printf(count > 0 ? "learn: captured %d entries\n" : "learn: timed out\n", count);
            status_led_event(count > 0 ? STATUS_EVENT_LEARNED : STATUS_EVENT_FAILED);
            dongle_learned(&s_dongle, us, count);
        }

        while (tud_vendor_available()) {
            const uint32_t n = tud_vendor_read(rx, sizeof(rx));
            if (n == 0) break;
            dongle_rx(&s_dongle, rx, n);
        }

        in_queue_pump();
        status_led_task(tud_mounted(), s_dongle.state == DONGLE_STATE_LEARN);
    }
}

// Unplugged: stop learning, drop partial messages and queued replies.
void tud_umount_cb(void) {
    dongle_reset(&s_dongle);
    in_queue_clear();
}
