"""Host tests for the dongle firmware's protocol and session logic.

1. Transmit: app-encoded traffic (port of UsbProtocolFormatter.kt) through the
   frame decoder, checking every decoded timing.
2. Learn: the app's learner flow (port of TiqiaaUsbLearner.kt) against the
   session logic in dongle.c with stubbed hardware: learn, capture, replay,
   cancel, timeout, busy, oversized captures, stale results.

Run from the repo root:  python3 test/run_tests.py
"""

import os
import random
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from app_encoder import AppEncoder  # noqa: E402
from app_learner import AppLearner  # noqa: E402

SRC = os.path.join(HERE, "..", "src")
PROTO_BIN = os.path.join(HERE, "test_proto")
DONGLE_BIN = os.path.join(HERE, "test_dongle")

FAILURES = []


def check(cond, msg):
    if not cond:
        FAILURES.append(msg)
        print("  FAIL:", msg)


def build():
    flags = ["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-I", SRC]
    subprocess.run(flags + ["-o", PROTO_BIN, os.path.join(HERE, "test_proto.c"),
                            os.path.join(SRC, "tiqiaa_proto.c")], check=True)
    subprocess.run(flags + ["-o", DONGLE_BIN, os.path.join(HERE, "test_dongle.c"),
                            os.path.join(SRC, "dongle.c"), os.path.join(SRC, "tiqiaa_proto.c")], check=True)


# ---------------------------------------------------------------------------
# Signals
# ---------------------------------------------------------------------------

def samsung32(address, command):
    bits = []
    for byte in (address, address, command, command ^ 0xFF):
        bits += [(byte >> i) & 1 for i in range(8)]
    p = [4500, 4500]
    for b in bits:
        p += [560, 1690 if b else 560]
    p += [560, 46000]
    return p


def kaseikyo_panasonic():
    data = [0x02, 0x20, 0x80, 0x00, 0x3D, 0xBD]
    p = [3456, 1728]
    for byte in data:
        for i in range(8):
            p += [432, 1296 if (byte >> i) & 1 else 432]
    p += [432, 74000]
    return p


def as_capture(pattern, rng):
    """What core 1 hands over: jittered timings, ending on the last mark."""
    return [max(16, d + rng.randrange(-20, 21)) for d in pattern[:-1]]


def quantise(us):
    return [max(1, (d + 8) // 16) * 16 for d in us]


# ---------------------------------------------------------------------------
# 1. Transmit path
# ---------------------------------------------------------------------------

def test_transmit():
    print("transmit path")
    enc = AppEncoder()
    rng = random.Random(1)
    stream = bytearray()
    expected = []

    for f in enc.handshake():
        stream += f
    expected.append("M S")

    cases = [samsung32(0x07, 0x02), kaseikyo_panasonic(), [9000, 4500, 560, 40000]]
    for _ in range(140):  # long raw signals, enough messages to wrap the counters
        n = rng.randrange(2, 400) * 2  # stays under the protocol's 255-frame limit
        cases.append([rng.randrange(16, 30000) for _ in range(n)])
    cases.append([560])  # odd length (trailing mark), not normalised by the app

    for c in cases:
        for f in enc.encode(c):
            stream += f
        expected.append("D " + " ".join(str(v) for v in AppEncoder.expected(c)))

    stream = bytes([0x55, 0xAA, 0x00]) + bytes(stream)  # garbage must be skipped
    out = subprocess.run([PROTO_BIN], input=stream, capture_output=True, check=True)
    got = out.stdout.decode().strip().splitlines()  # splitlines: Windows stdout has CRLF

    check(len(got) == len(expected), f"{len(got)} messages decoded, expected {len(expected)}")
    bad = [i for i, (g, e) in enumerate(zip(got, expected)) if g != e]
    check(not bad, f"message {bad[0] if bad else 0} differs")
    max_frames = max(len(enc.encode(c)) for c in cases)
    print(f"  {len(expected)} messages (handshake + {len(cases)} signals, up to {max_frames} frames each); "
          + out.stderr.decode().strip())


# ---------------------------------------------------------------------------
# 2. Learn path
# ---------------------------------------------------------------------------

class Session:
    """Runs a scripted exchange through test_dongle in one batch."""

    def __init__(self):
        self.steps = []

    def out(self, frames, label):
        self.steps.append((label, "OUT " + b"".join(frames).hex()))

    def raw(self, line, label):
        self.steps.append((label, line))

    def run(self):
        script = "\n".join(s for _, s in self.steps) + "\n"
        res = subprocess.run([DONGLE_BIN], input=script.encode(), capture_output=True, check=True)
        blocks, cur = [], []
        for line in res.stdout.decode().splitlines():
            if line == "SYNC":
                blocks.append(cur)
                cur = []
            else:
                cur.append(line)
        return {label: block for (label, _), block in zip(self.steps, blocks)}


def in_messages(app, lines):
    """Feeds IN frames to the app's parser, one USB packet each."""
    msgs = []
    for line in lines:
        if not line.startswith("IN "):
            continue
        pkt = bytes.fromhex(line[3:])
        check(len(pkt) <= 64 and pkt[0] == 0x01, f"IN frame must fit one packet and start 0x01: {line[:20]}")
        parsed = app.receive_packet(pkt)
        if parsed:
            msgs.append(parsed)
    return msgs


def tx_of(lines):
    return [list(map(int, ln.split()[1:])) for ln in lines if ln.startswith("TX")]


def test_learn():
    print("learn path")
    rng = random.Random(7)
    app = AppLearner()
    enc = AppEncoder()
    s = Session()

    samsung_cap = as_capture(samsung32(0x07, 0x02), rng)
    pana_cap = as_capture(kaseikyo_panasonic(), rng)
    huge_cap = [rng.randrange(300, 9000) for _ in range(2047)]

    # transmitter handshake, then the learner's normal flow
    s.out(enc.handshake(), "handshake")
    s.out(app.mode(2), "learn")
    s.raw("LEARNED " + " ".join(map(str, samsung_cap)), "captured")
    s.out(app.mode(0), "idle_after_learn")
    # learn Panasonic too
    s.out(app.mode(2), "learn2")
    s.raw("LEARNED " + " ".join(map(str, pana_cap)), "captured2")
    s.out(app.mode(0), "idle2")
    # cancel while listening
    s.out(app.mode(2), "learn_cancel")
    s.out(app.mode(6), "cancel")
    s.out(app.mode(0), "idle3")
    # timeout on the dongle side, then the app's cancel + idle
    s.out(app.mode(2), "learn_timeout")
    s.raw("TIMEOUT", "timeout")
    s.out(app.mode(6), "cancel_after_timeout")
    # stale result while idle
    s.raw("LEARNED 9000 4500 560 560 560 560 560", "stale")
    # receiver busy
    s.raw("BUSY 1", "busy_on")
    s.out(app.mode(2), "learn_busy")
    s.raw("BUSY 0", "busy_off")
    # capture too long for the app's 1024-byte inbound buffer
    s.out(app.mode(2), "learn_huge")
    s.raw("LEARNED " + " ".join(map(str, huge_cap)), "captured_huge")
    s.out(app.mode(0), "idle4")
    # a send arriving while listening stops listening and transmits
    s.out(app.mode(2), "learn_then_send")
    s.out(enc.encode(samsung32(0x07, 0x02)), "send_during_learn")

    # replay steps depend on the learned frame, so run in two batches
    r1 = s.run()

    m = in_messages(app, r1["handshake"])
    check(len(m) == 1 and m[0]["type"] == 1 and m[0]["status"] == 1, "handshake: status reply, send state")

    check("LEARN_START" in r1["learn"], "learn: receiver started")
    m = in_messages(app, r1["learn"])
    check(len(m) == 1 and m[0]["type"] == 2 and m[0]["status"] == 2, "learn: reply reports state 2")

    m = in_messages(app, r1["captured"])
    check(len(m) == 1 and m[0]["type"] == 5, "captured: one learned 'D' message")
    learned_samsung = m[0]["payload"] if m else b""
    if m:
        check(AppLearner.decode_preview(learned_samsung) == quantise(samsung_cap),
              "captured: app preview matches the capture (16 us units)")

    m = in_messages(app, r1["idle_after_learn"])
    check(len(m) == 1 and m[0]["status"] == 0 and "LEARN_STOP" not in r1["idle_after_learn"],
          "idle after learn: state 0, receiver already stopped")

    m = in_messages(app, r1["captured2"])
    learned_pana = m[0]["payload"] if m else b""
    check(len(m) == 1 and AppLearner.decode_preview(learned_pana) == quantise(pana_cap),
          "Panasonic capture round-trips")

    check("LEARN_STOP" in r1["cancel"], "cancel: receiver stopped")
    m = in_messages(app, r1["cancel"])
    check(len(m) == 1 and m[0]["type"] == 6 and m[0]["status"] == 0, "cancel: reply reports state 0")

    check(not in_messages(app, r1["timeout"]), "timeout: nothing sent")
    m = in_messages(app, r1["cancel_after_timeout"])
    check(len(m) == 1 and m[0]["status"] == 0 and "LEARN_STOP" not in r1["cancel_after_timeout"],
          "cancel after timeout: state 0, no second stop")

    check(not r1["stale"], "stale capture while idle is ignored")

    m = in_messages(app, r1["learn_busy"])
    check(len(m) == 1 and m[0]["status"] != 2, "busy receiver: reply does not claim learn state")

    m = in_messages(app, r1["captured_huge"])
    check(len(m) == 1 and m[0]["type"] == 5, "huge capture: still one valid message")
    if m:
        check(len(m[0]["payload"]) <= 1024, "huge capture: fits the app's 1024-byte buffer")
        prev = AppLearner.decode_preview(m[0]["payload"])
        check(prev == quantise(huge_cap)[:len(prev)] and len(prev) % 2 == 1,
              f"huge capture: truncated cleanly to {len(prev)} entries ending on a mark")

    lines = r1["send_during_learn"]
    check("LEARN_STOP" in lines and len(tx_of(lines)) == 1, "send during learn: stop, then transmit")
    check(not in_messages(app, lines), "send: no reply on the IN endpoint")

    # replay the learned frames the way the app does
    s2 = Session()
    s2.out(app.mode(1), "send_mode")
    s2.out(app.replay(learned_samsung), "replay_samsung")
    s2.out(app.replay(learned_pana), "replay_pana")
    s2.out(app.mode(0), "idle_after_replay")
    r2 = s2.run()

    m = in_messages(app, r2["send_mode"])
    check(len(m) == 1 and m[0]["status"] == 1, "replay: send mode acknowledged")
    check(tx_of(r2["replay_samsung"]) == [quantise(samsung_cap)], "replay: Samsung transmitted as learned")
    check(tx_of(r2["replay_pana"]) == [quantise(pana_cap)], "replay: Panasonic transmitted as learned")
    check(not in_messages(app, r2["replay_samsung"]), "replay: no ack (the app accepts none)")
    m = in_messages(app, r2["idle_after_replay"])
    check(len(m) == 1 and m[0]["status"] == 0, "replay: back to idle")

    print(f"  {len(s.steps) + len(s2.steps)} scripted steps checked")


def main():
    build()
    test_transmit()
    test_learn()
    for b in (PROTO_BIN, DONGLE_BIN):
        if os.path.exists(b):
            os.remove(b)
    if FAILURES:
        print(f"FAILED: {len(FAILURES)} check(s)")
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
