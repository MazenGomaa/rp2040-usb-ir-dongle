"""Python port of the Android app's Tiqiaa learner (TiqiaaUsbLearner.kt).

Covers what the app sends (mode commands, replay of a learned frame) and how it
parses what the dongle sends back (processInboundPacket, parseFrame,
decodePreviewPattern), so the firmware's replies can be checked on a PC.
"""

MODE_BYTES = b"LSRHOLCV"  # index = the app's mode number: 0 idle, 1 send, 2 learn, 6 cancel
TYPES = {"L": 0, "S": 1, "R": 2, "H": 3, "O": 4, "D": 5, "C": 6, "V": 7, "B": 8}
MAX_CHUNK = 0x38


class AppLearner:
    def __init__(self):
        self.seq = 0
        self.envelope_seq = 1
        self.inbound_envelope = 0
        self.inbound_count = 0
        self.inbound_next = 0
        self.aggregate = bytearray()

    # ---- host -> dongle -------------------------------------------------
    def _next_seq(self):
        self.seq = (self.seq + 1) & 0xFF
        if self.seq == 0:
            self.seq = 1
        return self.seq

    def _next_env(self):
        self.envelope_seq = self.envelope_seq + 1 if self.envelope_seq < 0x0F else 0x01
        return self.envelope_seq

    def wrap(self, payload):
        total = max(1, (len(payload) + MAX_CHUNK - 1) // MAX_CHUNK)
        env = self._next_env()
        frames, offset, index = [], 0, 1
        while offset < len(payload):
            take = min(MAX_CHUNK, len(payload) - offset)
            frames.append(bytes([0x02, take + 3, env, total, index]) + payload[offset:offset + take])
            offset += take
            index += 1
        return frames

    def mode(self, mode):
        payload = bytes([0x53, 0x54, self._next_seq(), MODE_BYTES[mode], 0x45, 0x4E])
        return self.wrap(payload)

    def replay(self, opaque_frame):
        fresh = bytearray(opaque_frame)
        fresh[2] = self._next_seq()
        return self.wrap(bytes(fresh))

    # ---- dongle -> host -------------------------------------------------
    def receive_packet(self, data):
        """Returns a parsed frame dict when a message completes, else None."""
        if len(data) < 5 or data[0] != 1:
            self.aggregate = bytearray()
            return None
        chunk_len = data[1] - 3
        if chunk_len <= 0 or chunk_len > MAX_CHUNK or 5 + chunk_len > len(data):
            self.aggregate = bytearray()
            return None
        envelope, count, index = data[2], data[3], data[4]
        if count == 0 or not (1 <= index <= count):
            self.aggregate = bytearray()
            return None
        if index == 1:
            self.inbound_envelope, self.inbound_count = envelope, count
            self.aggregate = bytearray()
        elif (not self.aggregate or envelope != self.inbound_envelope
              or count != self.inbound_count or index != self.inbound_next):
            self.aggregate = bytearray()
            return None
        if len(self.aggregate) + chunk_len > 0x400:
            self.aggregate = bytearray()
            return None
        self.aggregate += data[5:5 + chunk_len]
        self.inbound_next = index + 1
        if index == count:
            frame = bytes(self.aggregate)
            self.aggregate = bytearray()
            return self.parse_frame(frame)
        return None

    @staticmethod
    def decode_preview(frame):
        if len(frame) < 8:
            return []
        out, polarity, units = [], True, 0
        for b in frame[5:len(frame) - 2]:
            pol, value = (b & 0x80) != 0, b & 0x7F
            if value == 0:
                continue
            if units == 0 and not out and not pol:
                return []
            if pol == polarity:
                units += value
            else:
                if units > 0:
                    out.append(max(1, units * 16))
                polarity, units = pol, value
        if units > 0:
            out.append(max(1, units * 16))
        return out

    @classmethod
    def parse_frame(cls, frame):
        if len(frame) < 7 or frame[0:2] != b"ST" or frame[-2:] != b"EN":
            return None
        meta = frame[4]
        t = TYPES.get(chr(frame[3]))
        if t is None:
            return None
        if t == 5:
            if not cls.decode_preview(frame):
                return None
            return {"type": 5, "status": 2, "payload": frame, "meta": meta}
        return {"type": t, "status": (meta >> 3) & 3, "payload": frame[5:-2], "meta": meta}
