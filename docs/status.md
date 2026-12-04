# Status (2026-12-04)

## Works and is tested on the PC
`python3 test/run_tests.py` passes (PASS, 145 transmit messages, 26 scripted learn steps).
- Transmit path: handshake, Samsung32, Panasonic/Kaseikyo and 140 random raw signals up to 112 frames,
  counter wraparound, leading garbage bytes. Every decoded timing is compared.
- Learn path (app learner port against `dongle.c` with stubbed hardware): state replies, Samsung and
  Panasonic captures, replay of learned frames, cancel, timeout, busy receiver, stale results,
  oversized capture truncated to the app's 1024-byte buffer, send while listening.

## Not covered by tests
- Real USB behaviour (TinyUSB, one-frame-per-packet IN queue in `src/main.c`).
- Carrier PWM and receiver timing on core 1 (`src/ir_io.c`).
- Status LED patterns, WS2812 colour order.
- Hardware use with the actual Android app. The repo records no hardware test results.

## Open
- `dist/*.uf2` were built at 00:11 on 2026-10-24, before the last `src/config.h` edit (00:23).
  The IR pins inside them are unknown; rebuild or verify before relying on them.
- README had the old pins (TX GP2, RX GP3) and `zero` as default board. Fixed to the code: TX GP15,
  RX GP16, CMake default `yd`.
- `zero` preset: WS2812 on GP16 collides with `IR_RX_PIN` 16. Needs a different RX pin or LED setup.
- Carrier fixed at 38 kHz (Panasonic is 36.7 kHz); one frame per capture; long A/C frames may be truncated.
- VID 0x10C4 belongs to Silicon Labs: personal use only.

## Test harness note
On Windows, `test/test_proto.c` read stdin in text mode (0x1A ends input, CRLF rewriting) and
`run_tests.py` split on `\n`. Both fixed on 2026-12-04; the transmit test failed before that.

## Housekeeping (2026-12-04)
- Project moved to a new local folder. No file named the old path;
  `build/` was deleted and a clean CMake build (Ninja, `yd`, SDK 2.1.1 from `~/.pico-sdk`) succeeded.
- History rewritten with git-filter-repo so every commit uses the GitHub noreply email, then
  force-pushed. Commit ids changed (old `b272c8c` is now `def4266`); re-clone other copies.
