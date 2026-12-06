// User-adjustable settings for the RP2040 IR dongle.
#pragma once

// ---------------------------------------------------------------------------
// USB identity
// The Android IR Blaster app (iodn/android-ir-blaster) only opens devices with
// these IDs and then speaks the Tiqiaa / ZaZa bulk protocol to them.
// 0x10C4 belongs to Silicon Labs: fine for a personal build, not for selling.
// ---------------------------------------------------------------------------
#define USB_VID 0x10C4
#define USB_PID 0x8468

#define USB_MANUFACTURER "DIY"
#define USB_PRODUCT      "IR Blaster Dongle (Tiqiaa-compatible)"

// ---------------------------------------------------------------------------
// IR output
// ---------------------------------------------------------------------------
// GPIO driving the MOSFET/transistor gate (NOT an LED directly at 100+ mA).
#define IR_TX_PIN 15

// 1 = pin high turns the LEDs on (N-MOSFET / NPN low-side switch).
// 0 = pin low turns the LEDs on (P-MOSFET / PNP high-side switch).
#define IR_TX_ACTIVE_HIGH 1

// The Tiqiaa protocol carries no carrier frequency, so the dongle picks one.
// 38 kHz covers Samsung, NEC, etc.; Panasonic's 36.7 kHz receivers accept it.
#define IR_CARRIER_HZ 38000

// Carrier duty cycle in percent (25-50 typical; 33 is a good default).
#define IR_DUTY_PERCENT 33

// ---------------------------------------------------------------------------
// IR receiver (learning). TSOP38238 / VS1838B-type demodulating receiver:
// OUT -> IR_RX_PIN, VS -> 3V3, GND -> GND. Output is idle high, low during a mark.
// ---------------------------------------------------------------------------
// GP16 on every preset except `zero`, where GP16 drives the onboard WS2812, so GP17 is used.
#if defined(BOARD_RP2040_ZERO)
#define IR_RX_PIN 17
#else
#define IR_RX_PIN 16
#endif

// GPIO that powers the receiver's VS pin, or -1 if VS is wired to 3V3.
#define IR_RX_POWER_PIN -1

// Demodulating receivers stretch marks and shorten spaces. This amount is
// taken off every mark and added to the following space (IRremote uses 50).
#define IR_RX_MARK_EXCESS_US 50

// A space longer than this ends the capture. 30 ms keeps one frame for
// Samsung/NEC/Panasonic and the required repeats for Sony.
#define IR_RX_END_GAP_US 30000

// A mark longer than this is treated as noise (light, interference).
#define IR_RX_MAX_MARK_US 20000

// Captures with fewer entries than this are ignored and listening continues.
#define IR_RX_MIN_EDGES 7

// Stop listening after this long without a signal.
#define IR_LEARN_TIMEOUT_MS 60000

// ---------------------------------------------------------------------------
// Status LEDs. The board is chosen at build time: cmake -DIR_BOARD=zero|yd|pico|none
// (sets one of the BOARD_* macros below). Each preset can be overridden here.
//
//   LED_WS2812_PIN    data pin of an addressable RGB LED, -1 if none
//   LED_WS2812_ORDER  byte order the LED expects (swap if red/green look wrong)
//   LED_MONO_PIN      plain single-colour LED, active high, -1 if none
// ---------------------------------------------------------------------------
#define LED_ORDER_GRB 0
#define LED_ORDER_RGB 1

#if defined(BOARD_RP2040_ZERO)
// Waveshare RP2040-Zero: WS2812 on GPIO16. Its LED takes RGB order, not GRB.
#define LED_WS2812_PIN 16
#define LED_WS2812_ORDER LED_ORDER_RGB
#define LED_MONO_PIN -1
#elif defined(BOARD_YD_RP2040)
// VCC-GND Studio YD-RP2040: WS2812 on GPIO23 (only after the R68 pads are
// bridged with solder), blue user LED on GPIO25.
#define LED_WS2812_PIN 23
#define LED_WS2812_ORDER LED_ORDER_GRB
#define LED_MONO_PIN -1
#elif defined(BOARD_PICO)
// Raspberry Pi Pico: green LED on GPIO25.
#define LED_WS2812_PIN -1
#define LED_WS2812_ORDER LED_ORDER_GRB
#define LED_MONO_PIN 25
#else
#define LED_WS2812_PIN -1
#define LED_WS2812_ORDER LED_ORDER_GRB
#define LED_MONO_PIN -1
#endif

// WS2812 brightness, 1-255. These LEDs are very bright at full power.
#define LED_BRIGHTNESS 40

// Flash red, green, blue at power-up so the colour order can be checked.
#define LED_BOOT_TEST 1

// ---------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------
// Largest reassembled message payload in bytes (app frames carry 56 bytes,
// up to 255 frames per message).
#define PROTO_MAX_PAYLOAD (56 * 255)

// Largest number of mark/space entries in one decoded signal.
#define IR_MAX_EDGES 2048
