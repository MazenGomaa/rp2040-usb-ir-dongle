> **Note:** This is a vibe coded project and was built by Claude Code, working iteratively with the project owner across design, implementation, review, testing, and fixes, feel free to add your own tests and verification, open issues or reuse.

# RP2040 USB IR Dongle

USB IR transmitter and learner for the
[Android IR Blaster app](https://github.com/iodn/android-ir-blaster).
The RP2040 identifies itself as a Tiqiaa Tview / ZaZa dongle (VID `0x10C4`, PID `0x8468`)
and speaks the same bulk protocol the app uses, so the app sees it as a supported dongle,
for both sending codes and learning them from a physical remote.

- Core 0 runs USB (TinyUSB vendor class) and the session logic (modes, status replies).
- Core 1 does the IR work: hardware PWM carrier for sending, and edge timestamping of a
  demodulating receiver for learning, both at about 1 µs resolution.
- Tested against byte-exact ports of the app's encoder and learner (`test/`).

## Hardware

Any RP2040 board works: RP2040-Zero, Raspberry Pi Pico, etc.

```
Transmitter                                 Receiver (for learning)

USB 5V (VBUS) ──┬────────────┐              3V3  ──────── VS    TSOP38238
                │            │              GP16 ──────── OUT   (or VS1838B)
              220µF       IR LED 1          GND  ──────── GND
                │            │
               GND        IR LED 2          Optional: 100 Ω in series with VS
                             │              and 10 µF from VS to GND for a
                            15 Ω            cleaner supply.
                             │
                           Drain
GP15 ──100 Ω──┬───────── Gate   AO3400
              │            Source
            100 kΩ           │
              │              │
             GND            GND
```

- LED current: with 2 LEDs in series from 5 V, R = (5 − 2×1.35) / I. 15 Ω ≈ 150 mA peak.
  The average is far lower (33% carrier duty plus gaps), so a 1/4 W resistor is fine.
- The 100 kΩ pull-down keeps the LEDs off while the RP2040 boots.
- Receiver OUT goes to GP16, except on the RP2040-Zero (`zero` preset), where GP16 drives the
  onboard RGB LED and the receiver goes to **GP17** instead.
- Check your receiver's pinout. TSOP38238 is OUT-GND-VS from the front, but VS1838B
  modules vary. The RX pin uses the internal pull-up, so no external resistor is needed.
- Plug into the phone with a USB-C OTG adapter or a USB-C to USB-C cable.

Pins, polarity and receiver tuning are set in `src/config.h`.

## Status LED

The onboard LED is driven according to the board preset chosen at build time (`IR_BOARD`).

| Preset | Board | RGB LED | Single LED |
| --- | --- | --- | --- |
| `zero` | Waveshare RP2040-Zero | WS2812 on GP16 (RGB order) | none |
| `yd` (default) | VCC-GND Studio YD-RP2040 | WS2812 on GP23, **bridge the R68 pads** | none (blue GP25 LED not used) |
| `pico` | Raspberry Pi Pico | none | green on GP25 |
| `none` | anything else | none | none |

| State | RGB LED | Single LED |
| --- | --- | --- |
| Not connected to a host | dim red | short blink every 2 s |
| Ready | dim green | off |
| Sending | blue (at least 80 ms per signal) | on |
| Listening for a remote | amber pulse | fast blink |
| Signal learned | 3 green blinks | 3 quick blinks |
| Learn timed out / signal dropped | red flash | one long blink |

At power-up the RGB LED shows **red, green, blue** in turn. If the first two come out
swapped, change `LED_WS2812_ORDER` in `src/config.h`. Brightness is `LED_BRIGHTNESS` (default
40 of 255), and the boot test can be turned off with `LED_BOOT_TEST`.

On the YD-RP2040 the WS2812 is not connected from the factory: put a solder blob across the
two R68 pads near the LED. Until then there is no status LED: the `yd` preset does not drive
the blue LED on GP25 (set `LED_MONO_PIN 25` in `src/config.h` to use it).

## Build

Requires the Pico SDK 2.x, CMake and `arm-none-eabi-gcc`.

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
mkdir build && cd build
cmake .. -DIR_BOARD=yd       # default; or zero, pico, none
make -j
```

With the Raspberry Pi Pico VS Code extension (SDK 2.1.1, toolchain 14_2_Rel1 under
`~/.pico-sdk`), use **Import Project** on the folder (it writes its own `.vscode/` settings, which
are not committed), then run the **Compile Project** task; it builds with Ninja.

Output: `build/ir_dongle.uf2`. Prebuilt files are attached to the
[GitHub Releases](https://github.com/MazenGomaa/rp2040-usb-ir-dongle/releases): `ir_dongle_yd.uf2`,
`ir_dongle_zero.uf2`, `ir_dongle_pico.uf2` (IR TX on GP15; RX on GP16, or GP17 on `zero`).

## Flash

1. Hold BOOT and plug the board into a PC. It mounts as `RPI-RP2`.
2. Copy the UF2 for your board onto it. The board reboots as the dongle.

## Use with the app

1. Plug the dongle into the phone. Android asks to allow the IR Blaster app to access the
   USB device. Allow it (tick "always" if offered).
2. **Sending:** Settings → IR hardware & learning → IR Transmitter → **USB**
   (or enable Auto Switch, which prefers USB when a dongle is attached).
3. **Learning:** use the app's Learning Mode with the dongle attached. Point the original
   remote at the receiver from 5–30 cm and press the button once. The app shows the captured
   signal and can replay and save it.

The status LED shows what the dongle is doing (see above). The optional debug log on UART0 TX
(GP0, 115200 baud) prints sends, learn sessions and errors.

## How learning works

1. The app sends mode `R`. The dongle starts listening and replies with state 2 (learn).
2. Core 1 waits for the line to be idle for 5 ms, then timestamps every edge from the first
   mark until a space longer than 30 ms (`IR_RX_END_GAP_US`). Captures with fewer than 7
   entries are treated as noise and listening continues.
3. The receiver's mark stretching is compensated (`IR_RX_MARK_EXCESS_US`, default 50 µs).
4. The capture goes back to the app as a learned-signal message in 16 µs units. Captures too
   long for the app's 1024-byte buffer are cut at a whole entry, ending on a mark.
5. The app sends mode `L`, or `C` to cancel. The dongle also gives up on its own after
   60 s (`IR_LEARN_TIMEOUT_MS`).

## Test (PC, no hardware)

```bash
python3 test/run_tests.py    # on Windows: python test/run_tests.py
```

Needs `gcc` and Python 3. It prints `PASS` or `FAILED`.

- **Transmit:** app-encoded traffic (port of `UsbProtocolFormatter.kt`). That's a handshake,
  Samsung32, Panasonic/Kaseikyo and 140 long random raw signals of up to 112 frames each,
  plus counter wraparound and garbage bytes. Every decoded timing is checked.
- **Learn:** the app's learner flow (port of `TiqiaaUsbLearner.kt`) against the session logic
  with stubbed hardware. It covers state replies, Samsung and Panasonic captures parsed by the
  app's own parser, replay of the learned frames, cancel, timeout, a busy receiver, stale
  results, an oversized capture, and a send arriving while listening.

## Limits

- **Carrier is fixed** (`IR_CARRIER_HZ`, default 38 kHz). The app never sends a frequency to
  Tiqiaa-type dongles, and a demodulating receiver can't measure one. 38 kHz works for Samsung
  and is normally accepted by Panasonic receivers (36.7 kHz). Set it to 36700 if one of your
  Panasonic devices is picky.
- **Timing resolution is 16 µs** in both directions, which comes from the protocol. That's fine
  for consumer IR.
- **One frame per capture.** The 30 ms end gap keeps a single frame for Samsung, NEC and
  Panasonic, and the repeats Sony needs. Protocols with longer internal gaps would need a
  larger `IR_RX_END_GAP_US`.
- **Stateful A/C remotes** with very long frames may exceed the app's 1024-byte learned-signal
  buffer and get truncated.
- `0x10C4` is Silicon Labs' vendor ID. Copying it is fine for a personal device but not for a
  product you sell.

## Project status

The firmware has been tested on hardware with the app on a YD-RP2040 (`yd` preset): sending and learning both work. The protocol and session
logic also pass the PC tests. What is tested and the known limitations are in
[`docs/status.md`](docs/status.md); the wire format is in [`docs/protocol.md`](docs/protocol.md).

## Files

| File | Purpose |
| --- | --- |
| `src/config.h` | Pins, polarity, carrier, receiver tuning, USB strings |
| `src/tiqiaa_proto.c/.h` | Framing, message parsing and building (no SDK dependencies) |
| `src/dongle.c/.h` | Session logic: modes, status replies, learn results (no SDK dependencies) |
| `src/ir_io.c/.h` | Carrier PWM, transmitter and receiver on core 1 |
| `src/status_led.c/.h`, `src/ws2812.pio` | Status patterns, PIO WS2812 driver, single LED |
| `src/usb_descriptors.c` | VID/PID, one vendor interface, bulk EP 0x01 / 0x81 |
| `src/main.c` | USB loop, one-frame-per-packet IN queue, glue |
| `test/` | Host harnesses and ports of the app's encoder and learner |

## License

MIT, see [`LICENSE`](LICENSE). The license covers this code only: the USB VID belongs to
Silicon Labs, so a device built from it is for personal use (see above).
