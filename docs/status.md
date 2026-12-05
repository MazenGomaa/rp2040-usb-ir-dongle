# Status (2026-12-05)

## Where things stand (2026-12-05)
- GitHub repo is PRIVATE for now (was public). MIT license added (`LICENSE`).
- Code unchanged since the 2026-12-04 UF2 rebuild; next step is the first hardware test (see Open).
- GitHub repo deleted and recreated on 2026-12-05 (private), then `main` pushed: GitHub kept the
  pre-rewrite commits reachable by id, one with a personal email. Checked after: the old ids are gone,
  every commit on GitHub uses the noreply email, no other branches or tags. Safe to make public.
- Before making it public in future after more pushes: run the full-history privacy scan again.

## Works and is tested on the PC
`python3 test/run_tests.py` passes (PASS, 145 transmit messages, 26 scripted learn steps).
- Transmit path: handshake, Samsung32, Panasonic/Kaseikyo and 140 random raw signals up to 112 frames,
  counter wraparound, leading garbage bytes. Every decoded timing is compared.
- Learn path (app learner port against `dongle.c` with stubbed hardware): state replies, Samsung and
  Panasonic captures, replay of learned frames, cancel, timeout, busy receiver, stale results,
  oversized capture truncated to the app's 1024-byte buffer, send while listening.

## Builds
- All three presets (`yd`, `zero`, `pico`) build cleanly with `-Wall -Wextra` (SDK 2.1.1, toolchain
  14_2_Rel1, Ninja). `dist/*.uf2` were rebuilt from the current source on 2026-12-04, so they
  use IR TX GP15 and RX GP16. The earlier October builds predated the last `src/config.h` edit.

## Not covered by tests
- Real USB behaviour (TinyUSB, one-frame-per-packet IN queue in `src/main.c`).
- Carrier PWM and receiver timing on core 1 (`src/ir_io.c`).
- Status LED patterns, WS2812 colour order.
- Hardware use with the actual Android app. The repo records no hardware test results.

## Open
- First hardware test: flash `dist/ir_dongle_yd.uf2`, check sending and learning with the app,
  and record the result here.
- `zero` preset: WS2812 on GP16 collides with `IR_RX_PIN` 16. Needs a different RX pin or LED setup.
- `yd` preset sets `LED_MONO_PIN -1`, so the board's blue GP25 LED is unused and there is no status
  LED until the R68 pads are bridged. Setting it to 25 would give a fallback (code change, not made).
- Carrier fixed at 38 kHz (Panasonic is 36.7 kHz); one frame per capture; long A/C frames may be truncated.
- VID 0x10C4 belongs to Silicon Labs: personal use only.

## Fixed on 2026-12-04
- README had the old pins (TX GP2, RX GP3), `zero` as default board and a GP25 status LED on `yd`.
  Now matches the code: TX GP15, RX GP16, CMake default `yd`, no single LED on `yd`.
- Windows test harness: `test/test_proto.c` read stdin in text mode (0x1A ends input, CRLF rewriting)
  and `run_tests.py` split on `\n`. The transmit test failed before that.

## Housekeeping (2026-12-04)
- Project moved to a new local folder. No file named the old path;
  `build/` was deleted and a clean CMake build succeeded.
- History rewritten with git-filter-repo so every commit uses the GitHub noreply email, then
  force-pushed. The GitHub repo was private during the fix and is public again.

## Privacy cleanup (2026-12-05)
- History rewritten again: a local folder path removed from this file and session links removed
  from commit messages. Commit ids changed again; re-clone other copies.
- `CLAUDE.md` and `.vscode/` are no longer tracked (they stay in older commits). `.gitignore` now
  covers IDE files, secrets files, Claude files and build caches.
