// IR transmitter and receiver. All timing-critical work runs on core 1;
// the functions below are called from core 0 and never block.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Pins, PWM carrier and queues. Call on core 0 before launching core 1.
void ir_init(void);

// Core 1 entry point.
void ir_core1_main(void);

// Copy and queue a signal (alternating mark/space in us, starting with a mark).
// Returns false if both transmit buffers are in use.
bool ir_transmit(const uint32_t *us, int count);

// Start listening for a remote. The receiver stops after one capture,
// on timeout, or when ir_learn_stop() / ir_transmit() is called.
bool ir_learn_start(void);
void ir_learn_stop(void);

// Transmit activity for the status LED: true while a signal is going out, and a
// counter that increments at the start of every transmission.
bool ir_tx_active(void);
uint32_t ir_tx_count(void);

// Poll for the result of the current learn session. Returns true once per
// session: *count > 0 with *us pointing at the capture, or *count == 0 on timeout.
// The buffer stays valid until the next ir_learn_start().
bool ir_learn_poll(const uint32_t **us, int *count);
