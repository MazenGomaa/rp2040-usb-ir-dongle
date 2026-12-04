// Status LEDs: an onboard WS2812 RGB LED and/or a plain single-colour LED.
// Runs on core 0; call status_led_task() from the main loop.
//
//   RGB                         Single LED
//   dim red      not connected   slow blink
//   dim green    ready           off
//   blue flash   sending         on
//   amber pulse  listening      fast blink
//   green blinks signal learned  3 quick blinks
//   red flash    timeout / busy  one long blink
#pragma once

#include <stdbool.h>

typedef enum {
    STATUS_EVENT_LEARNED = 0,  // a remote was captured
    STATUS_EVENT_FAILED,       // learn timed out or a signal was dropped
} status_event_t;

void status_led_init(void);

// Short one-off pattern that overrides the steady state for a moment.
void status_led_event(status_event_t event);

// Updates the LEDs. `mounted` = USB enumerated by a host, `learning` = listening
// for a remote. Transmit activity is read from the IR module.
void status_led_task(bool mounted, bool learning);
