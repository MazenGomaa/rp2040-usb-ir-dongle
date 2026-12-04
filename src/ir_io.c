// IR transmitter and receiver running on core 1.
//
// Transmit: a hardware PWM slice generates the carrier continuously. Marks and
// spaces switch the pin between the PWM function and a plain GPIO held in the
// "LED off" state, timed against the 1 MHz system timer.
//
// Receive: core 1 polls the demodulating receiver's output in a tight loop and
// timestamps every edge, giving ~1 us resolution with no interrupts involved.
//
// Core 1 does nothing else, so USB traffic on core 0 cannot disturb the timing.
// Commands arrive on a queue; learn results go back on another.

#include "ir_io.h"

#include <string.h>

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "pico/stdlib.h"
#include "pico/util/queue.h"

#define NUM_TX_BUFFERS 2
#define RX_SETTLE_US 5000u  // line must be idle this long before a capture is armed

typedef enum { CMD_TX = 0, CMD_LEARN_START, CMD_LEARN_STOP } cmd_type_t;

typedef struct {
    uint8_t type;
    uint8_t buffer;
    int count;
    uint32_t session;
} cmd_t;

typedef struct {
    uint32_t session;
    int count;
} result_t;

static uint32_t s_tx_buffers[NUM_TX_BUFFERS][IR_MAX_EDGES];
static uint32_t s_rx_buffer[IR_MAX_EDGES];
static queue_t s_free_q;    // free transmit buffer indices (core 1 -> core 0)
static queue_t s_cmd_q;     // commands (core 0 -> core 1)
static queue_t s_result_q;  // learn results (core 1 -> core 0)
static uint s_slice;
static uint32_t s_session;  // core 0 only: id of the learn session results must match

// ---------------------------------------------------------------------------
// Pin helpers
// ---------------------------------------------------------------------------

static inline void led_off_state(void) {
    gpio_put(IR_TX_PIN, IR_TX_ACTIVE_HIGH ? 0 : 1);
    gpio_set_function(IR_TX_PIN, GPIO_FUNC_SIO);
}

static inline void carrier_on(void) {
    pwm_set_counter(s_slice, 0);  // start each mark with a full carrier pulse
    gpio_set_function(IR_TX_PIN, GPIO_FUNC_PWM);
}

// Transmit activity, written by core 1 and read by the status LED on core 0.
static volatile bool s_tx_active;
static volatile uint32_t s_tx_count;

static inline void rx_power(bool on) {
#if IR_RX_POWER_PIN >= 0
    gpio_put(IR_RX_POWER_PIN, on);
#else
    (void)on;
#endif
}

static inline bool rx_mark(void) {
    return !gpio_get(IR_RX_PIN);  // receiver output is low during a mark
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

void ir_init(void) {
    // Idle state first so the LEDs never flash at boot.
    gpio_init(IR_TX_PIN);
    gpio_set_dir(IR_TX_PIN, GPIO_OUT);
    led_off_state();

    s_slice = pwm_gpio_to_slice_num(IR_TX_PIN);
    const uint chan = pwm_gpio_to_channel(IR_TX_PIN);
    const uint32_t sys_hz = clock_get_hz(clk_sys);

    // Smallest integer divider that keeps the period within 16 bits.
    uint32_t div = 1;
    while (sys_hz / (div * IR_CARRIER_HZ) > 65535u) div++;
    const uint32_t period = sys_hz / (div * IR_CARRIER_HZ);

    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv_int(&cfg, div);
    pwm_config_set_wrap(&cfg, period - 1);
    pwm_init(s_slice, &cfg, false);
    pwm_set_chan_level(s_slice, chan, (period * IR_DUTY_PERCENT) / 100u);
    pwm_set_output_polarity(s_slice, !IR_TX_ACTIVE_HIGH, !IR_TX_ACTIVE_HIGH);
    pwm_set_enabled(s_slice, true);

    gpio_init(IR_RX_PIN);
    gpio_set_dir(IR_RX_PIN, GPIO_IN);
    gpio_pull_up(IR_RX_PIN);

#if IR_RX_POWER_PIN >= 0
    gpio_init(IR_RX_POWER_PIN);
    gpio_set_dir(IR_RX_POWER_PIN, GPIO_OUT);
    gpio_put(IR_RX_POWER_PIN, 0);
#endif

    queue_init(&s_free_q, sizeof(uint8_t), NUM_TX_BUFFERS);
    queue_init(&s_cmd_q, sizeof(cmd_t), 8);
    queue_init(&s_result_q, sizeof(result_t), 4);
    for (uint8_t i = 0; i < NUM_TX_BUFFERS; i++) queue_add_blocking(&s_free_q, &i);
}

// ---------------------------------------------------------------------------
// Core 1
// ---------------------------------------------------------------------------

static void __not_in_flash_func(transmit)(const uint32_t *us, int count) {
    s_tx_count++;
    s_tx_active = true;
    absolute_time_t t = get_absolute_time();
    for (int i = 0; i < count; i++) {
        if ((i & 1) == 0) {
            carrier_on();
        } else {
            led_off_state();
        }
        t = delayed_by_us(t, us[i]);
        busy_wait_until(t);
    }
    led_off_state();
    s_tx_active = false;
}

static inline bool command_pending(void) {
    return !queue_is_empty(&s_cmd_q);
}

// Records one signal into s_rx_buffer. Returns the entry count, or 0 if a new
// command arrived or the learn timeout expired first.
static int __not_in_flash_func(capture)(void) {
    const uint64_t deadline = time_us_64() + (uint64_t)IR_LEARN_TIMEOUT_MS * 1000u;

    for (;;) {
        // Arm only after the line has been idle for a while (also lets a
        // freshly powered receiver settle).
        uint32_t idle_since = time_us_32();
        for (;;) {
            if (command_pending() || time_us_64() > deadline) return 0;
            if (rx_mark()) {
                idle_since = time_us_32();
            } else if (time_us_32() - idle_since >= RX_SETTLE_US) {
                break;
            }
        }

        // Wait for the first mark.
        while (!rx_mark()) {
            if (command_pending() || time_us_64() > deadline) return 0;
        }

        // Timestamp every edge until a long space ends the signal.
        int n = 0;
        bool in_mark = true;
        uint32_t t_last = time_us_32();
        for (;;) {
            const bool mark = rx_mark();
            const uint32_t now = time_us_32();
            if (mark != in_mark) {
                if (n >= IR_MAX_EDGES) break;
                s_rx_buffer[n++] = now - t_last;
                t_last = now;
                in_mark = mark;
                continue;
            }
            const uint32_t elapsed = now - t_last;
            if (!in_mark && elapsed > IR_RX_END_GAP_US) break;  // end of signal
            if (in_mark && elapsed > IR_RX_MAX_MARK_US) {        // stuck low: noise
                n = 0;
                break;
            }
        }

        // An even count means the buffer filled up mid-space; drop that space.
        if (n > 0 && (n & 1) == 0) n--;

        if (n >= IR_RX_MIN_EDGES) {
            // Undo the receiver's mark stretching.
            for (int i = 0; i + 1 < n; i += 2) {
                uint32_t fix = IR_RX_MARK_EXCESS_US;
                if (s_rx_buffer[i] <= fix + 16u) fix = s_rx_buffer[i] > 16u ? s_rx_buffer[i] - 16u : 0u;
                s_rx_buffer[i] -= fix;
                s_rx_buffer[i + 1] += fix;
            }
            return n;
        }
        // Too short to be a remote: keep listening.
    }
}

void ir_core1_main(void) {
    cmd_t cmd;
    for (;;) {
        queue_remove_blocking(&s_cmd_q, &cmd);
        switch (cmd.type) {
            case CMD_TX:
                transmit(s_tx_buffers[cmd.buffer], cmd.count);
                queue_add_blocking(&s_free_q, &cmd.buffer);
                break;

            case CMD_LEARN_START: {
                rx_power(true);
                const int n = capture();
                rx_power(false);
                const result_t r = {.session = cmd.session, .count = n};
                queue_try_add(&s_result_q, &r);
                break;
            }

            case CMD_LEARN_STOP:
            default:
                break;  // capture() already returned when this was queued
        }
    }
}

// ---------------------------------------------------------------------------
// Core 0 API
// ---------------------------------------------------------------------------

bool ir_transmit(const uint32_t *us, int count) {
    if (count <= 0 || count > IR_MAX_EDGES) return false;
    uint8_t idx;
    if (!queue_try_remove(&s_free_q, &idx)) return false;
    memcpy(s_tx_buffers[idx], us, (size_t)count * sizeof(uint32_t));
    const cmd_t cmd = {.type = CMD_TX, .buffer = idx, .count = count};
    if (!queue_try_add(&s_cmd_q, &cmd)) {
        queue_add_blocking(&s_free_q, &idx);
        return false;
    }
    s_session++;  // a transmit ends any learn session
    return true;
}

bool ir_learn_start(void) {
    s_session++;
    const cmd_t cmd = {.type = CMD_LEARN_START, .session = s_session};
    return queue_try_add(&s_cmd_q, &cmd);
}

void ir_learn_stop(void) {
    s_session++;  // results from the stopped session are discarded
    const cmd_t cmd = {.type = CMD_LEARN_STOP};
    queue_try_add(&s_cmd_q, &cmd);
}

bool ir_tx_active(void) {
    return s_tx_active;
}

uint32_t ir_tx_count(void) {
    return s_tx_count;
}

bool ir_learn_poll(const uint32_t **us, int *count) {
    result_t r;
    while (queue_try_remove(&s_result_q, &r)) {
        if (r.session != s_session) continue;  // from a stopped session
        *us = s_rx_buffer;
        *count = r.count;
        return true;
    }
    return false;
}
