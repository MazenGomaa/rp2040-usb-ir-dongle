# Project status

## Works
- **On hardware:** tested with the Android IR Blaster app on a VCC-GND Studio YD-RP2040
  (`yd` preset): sending codes and learning them from a remote both worked (2026-12-07). The `zero` and `pico` builds have not been tested
  on hardware.
- **On the PC:** `python3 test/run_tests.py` passes (145 transmit messages, 26 scripted learn steps).
  - Transmit path: handshake, Samsung32, Panasonic/Kaseikyo and 140 random raw signals up to 112
    frames, counter wraparound, leading garbage bytes. Every decoded timing is compared.
  - Learn path (a port of the app's learner against `src/dongle.c` with stubbed hardware): state
    replies, Samsung and Panasonic captures, replay of learned frames, cancel, timeout, busy
    receiver, stale results, oversized capture truncated to the app's 1024-byte buffer, send while
    listening.

## Builds
- All three presets (`yd`, `zero`, `pico`) build cleanly with `-Wall -Wextra` (Pico SDK 2.1.1,
  toolchain 14_2_Rel1).
- Prebuilt UF2 files are attached to the GitHub Releases. They use IR TX on GP15 and RX on GP16.

## Known limitations
- `zero` preset: the WS2812 LED on GP16 collides with `IR_RX_PIN` 16, so learning and the status LED
  cannot both work. Move the receiver to another pin in `src/config.h` if you use that board.
- `yd` preset: `LED_MONO_PIN` is -1, so the board's blue GP25 LED is unused, and there is no status
  LED until the R68 pads are bridged.
- The carrier is fixed at 38 kHz (Panasonic uses 36.7 kHz; most receivers accept it anyway).
- One frame per capture: very long A/C frames may be truncated.
- VID 0x10C4 belongs to Silicon Labs: build it for personal use only.
