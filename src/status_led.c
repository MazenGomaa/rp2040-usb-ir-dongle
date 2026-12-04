#include "status_led.h"

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "ir_io.h"
#include "pico/stdlib.h"

#if LED_WS2812_PIN >= 0
#include "ws2812.pio.h"
#endif

#define TX_FLASH_MS 80u   // keep short transmissions visible
#define EVENT_MS 450u     // length of the learned / failed patterns
#define UPDATE_MS 10u     // LED refresh interval

typedef struct {
    uint8_t r, g, b;
    bool mono;
} led_out_t;

static uint32_t s_last_tx_count;
static uint32_t s_tx_flash_until;
static uint32_t s_event_until;
static status_event_t s_event;
static uint32_t s_next_update;

#if LED_WS2812_PIN >= 0
static uint32_t s_last_rgb = 0xFFFFFFFFu;
static PIO s_pio = pio0;
static uint s_sm;

static void ws2812_init(void) {
    const uint offset = pio_add_program(s_pio, &ws2812_program);
    s_sm = pio_claim_unused_sm(s_pio, true);

    pio_gpio_init(s_pio, LED_WS2812_PIN);
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, LED_WS2812_PIN, 1, true);

    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, LED_WS2812_PIN);
    sm_config_set_out_shift(&c, false, true, 24);  // MSB first, autopull 24 bits
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    const int cycles_per_bit = ws2812_T1 + ws2812_T2 + ws2812_T3;
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (800000.0f * cycles_per_bit));
    pio_sm_init(s_pio, s_sm, offset, &c);
    pio_sm_set_enabled(s_pio, s_sm, true);
}

static void ws2812_put(uint8_t r, uint8_t g, uint8_t b) {
    r = (uint8_t)((r * LED_BRIGHTNESS) / 255u);
    g = (uint8_t)((g * LED_BRIGHTNESS) / 255u);
    b = (uint8_t)((b * LED_BRIGHTNESS) / 255u);
#if LED_WS2812_ORDER == LED_ORDER_RGB
    const uint32_t word = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
#else
    const uint32_t word = ((uint32_t)g << 16) | ((uint32_t)r << 8) | b;
#endif
    if (word == s_last_rgb) return;
    if (pio_sm_is_tx_fifo_full(s_pio, s_sm)) return;  // try again next update
    pio_sm_put(s_pio, s_sm, word << 8u);
    s_last_rgb = word;
}
#endif

static void apply(led_out_t out) {
#if LED_WS2812_PIN >= 0
    ws2812_put(out.r, out.g, out.b);
#endif
#if LED_MONO_PIN >= 0
    gpio_put(LED_MONO_PIN, out.mono);
#endif
    (void)out;
}

void status_led_init(void) {
#if LED_MONO_PIN >= 0
    gpio_init(LED_MONO_PIN);
    gpio_set_dir(LED_MONO_PIN, GPIO_OUT);
    gpio_put(LED_MONO_PIN, 0);
#endif
#if LED_WS2812_PIN >= 0
    ws2812_init();
#endif

#if LED_BOOT_TEST
    // Red, green, blue: if the first two come out swapped, flip LED_WS2812_ORDER.
    static const led_out_t test[] = {{255, 0, 0, true}, {0, 255, 0, false}, {0, 0, 255, true}};
    for (unsigned i = 0; i < sizeof(test) / sizeof(test[0]); i++) {
        apply(test[i]);
        sleep_ms(250);
    }
    apply((led_out_t){0, 0, 0, false});
#endif
    s_last_tx_count = ir_tx_count();
}

void status_led_event(status_event_t event) {
    s_event = event;
    s_event_until = to_ms_since_boot(get_absolute_time()) + EVENT_MS;
}

// 0..255..0 triangle wave with the given period.
static uint8_t triangle(uint32_t now, uint32_t period_ms) {
    const uint32_t phase = now % period_ms;
    const uint32_t half = period_ms / 2;
    const uint32_t v = phase < half ? phase : period_ms - phase;
    return (uint8_t)((v * 255u) / half);
}

static bool blink(uint32_t now, uint32_t period_ms, uint32_t on_ms) {
    return (now % period_ms) < on_ms;
}

static led_out_t pattern(uint32_t now, bool mounted, bool learning, bool sending) {
    // One-off events first.
    if ((int32_t)(s_event_until - now) > 0) {
        const uint32_t t = EVENT_MS - (s_event_until - now);
        if (s_event == STATUS_EVENT_LEARNED) {
            const bool on = (t % 150u) < 90u;  // three quick blinks
            return (led_out_t){0, on ? 255 : 0, 0, on};
        }
        return (led_out_t){255, 0, 0, true};  // failed: one long red
    }
    if (sending) return (led_out_t){0, 0, 255, true};
    if (learning) {
        const uint8_t level = (uint8_t)(40 + (triangle(now, 1000) * 215u) / 255u);
        return (led_out_t){level, (uint8_t)(level * 45u / 100u), 0, blink(now, 250, 125)};
    }
    if (mounted) return (led_out_t){0, 25, 0, false};
    return (led_out_t){25, 0, 0, blink(now, 2000, 100)};
}

void status_led_task(bool mounted, bool learning) {
    const uint32_t now = to_ms_since_boot(get_absolute_time());

    // Catch every transmission, however short, and hold it for TX_FLASH_MS.
    const uint32_t count = ir_tx_count();
    if (count != s_last_tx_count) {
        s_last_tx_count = count;
        s_tx_flash_until = now + TX_FLASH_MS;
    }

    if ((int32_t)(now - s_next_update) < 0) return;
    s_next_update = now + UPDATE_MS;

    const bool sending = ir_tx_active() || (int32_t)(s_tx_flash_until - now) > 0;
    apply(pattern(now, mounted, learning, sending));
}
