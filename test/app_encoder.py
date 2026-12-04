"""Python port of the Android app's Tiqiaa encoder (UsbProtocolFormatter.kt).

Used to generate exactly the bytes the app sends, so the C decoder can be
tested on a PC without a phone.
"""


class AppEncoder:
    def __init__(self):
        self.e = 1
        self.f = 0

    def _next_e(self):
        self.e = self.e + 1 if self.e < 0x0F else 0x01
        return self.e

    def _next_f(self):
        self.f = self.f + 1 if self.f < 0x7F else 0x01
        return self.f

    def handshake(self):
        e, f = self._next_e(), self._next_f()
        return [bytes([0x02, 0x09, e, 0x01, 0x01, 0x53, 0x54, f, 0x53, 0x45, 0x4E])]

    @staticmethod
    def normalize(pattern):
        if not pattern or len(pattern) % 2 != 0:
            return list(pattern)
        out = list(pattern)
        last = out[-1]
        out[-1] = last - 3000 if last > 3000 else 10
        return out

    def encode(self, pattern):
        p = self.normalize(pattern)
        payload = bytearray([0x53, 0x54, self._next_f(), 0x44, 0x00])
        for i, d in enumerate(p):
            units = d // 16
            if units <= 0:
                units = 1
            on = i % 2 == 0
            while units > 0:
                chunk = min(units, 0x7F)
                units -= chunk
                payload.append(chunk | 0x80 if on else chunk)
        payload += b"\x45\x4E"

        max_chunk = 0x38
        total = max(1, (len(payload) + max_chunk - 1) // max_chunk)
        e = self._next_e()
        frames = []
        offset, index = 0, 1
        while offset < len(payload):
            take = min(max_chunk, len(payload) - offset)
            frames.append(bytes([0x02, take + 3, e, total, index]) + payload[offset:offset + take])
            offset += take
            index += 1
        return frames

    @staticmethod
    def expected(pattern):
        """Durations the dongle should reproduce (16 us quantised, merged polarity)."""
        p = AppEncoder.normalize(pattern)
        out = []
        for i, d in enumerate(p):
            units = max(1, d // 16)
            if out and (len(out) % 2 == 1) == (i % 2 == 0):
                out[-1] += units * 16  # never happens for alternating input
            else:
                out.append(units * 16)
        return out
