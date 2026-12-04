# RP2040 USB IR dongle

## Goal
RP2040 firmware that pretends to be a Tiqiaa Tview / ZaZa USB IR dongle (VID 0x10C4, PID 0x8468)
so the Android IR Blaster app (iodn/android-ir-blaster) can send IR codes and learn them from a
remote. Core 0: USB (TinyUSB vendor class) and session logic. Core 1: IR carrier PWM and receiver
edge timestamping.

## Structure
- `src/tiqiaa_proto.c/.h` framing, message parse/build (no SDK, PC-testable)
- `src/dongle.c/.h` session logic, modes, status replies (no SDK, PC-testable)
- `src/ir_io.c/.h` carrier PWM, TX and RX on core 1
- `src/status_led.c/.h`, `src/ws2812.pio` status LED
- `src/config.h` pins, carrier, receiver tuning, USB strings (single place for tuning)
- `src/main.c`, `src/usb_descriptors.c`, `src/tusb_config.h` USB glue
- `test/` host tests: ports of the app's encoder and learner plus C harnesses
- `dist/*.uf2` release builds (zero, yd, pico). `docs/status.md`, `docs/protocol.md`

## Commands
- Build: `export PICO_SDK_PATH=...; mkdir build && cd build; cmake .. -DIR_BOARD=yd|zero|pico|none; make -j`
  (CMake default board is `yd`). Output `build/ir_dongle.uf2`.
- Flash: hold BOOT, plug in, copy the UF2 to the `RPI-RP2` drive.
- Test (PC, needs gcc and python3): `python3 test/run_tests.py` from the repo root. Prints PASS or FAILED.
- Debug log: UART0 TX (GP0, 115200). USB stdio is disabled because USB belongs to the dongle.

## Decisions
- Carrier is fixed (`IR_CARRIER_HZ`); the Tiqiaa protocol has no frequency field.
- 16 us timing units come from the protocol.
- A send message gets no reply; only mode commands do (see top of `src/dongle.c`).
- One frame per capture; end gap 30 ms. One frame per USB IN packet.
- `src/tiqiaa_proto.*` and `src/dongle.*` stay free of Pico SDK includes so the tests can build them.

## Working rules
- Log findings in `docs/` and commit every turn.
- Run `python3 test/run_tests.py` before committing code changes.
- Keep `dist/*.uf2` as release builds; do not commit the stray root `ir_dongle.uf2` (git-ignored).
- Keep README.md in line with `src/config.h` and `CMakeLists.txt` (pins, default board).
