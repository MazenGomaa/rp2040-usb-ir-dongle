# Tiqiaa bulk protocol as implemented (`src/tiqiaa_proto.c`)

Bulk endpoints: OUT 0x01 (host to dongle), IN 0x81 (dongle to host). One frame per USB packet (max 64 bytes).

## Frame
`sync, L, env, total, index, payload[L-3]`. Frame size = L + 2.
- sync: 0x02 host to dongle, 0x01 dongle to host.
- A message is split into `total` frames (index 1..total, same `env`), at most 56 payload bytes each.
- `PROTO_MAX_PAYLOAD` = 56 x 255 bytes.

## Receive (`proto_feed`)
Byte stream, so frames may be split across reads.
- Hunts for sync 0x02 at frame start; other bytes are skipped.
- Length byte: dropped if L < 3 or frame size > 64; if that byte is itself 0x02 it restarts a frame.
- `handle_frame` drops a frame with total == 0, index == 0 or index > total.
- index 1 always starts a new message and abandons a partial one.
- Later frames need an open message with the same env and total and index == next expected,
  otherwise the partial message is dropped.
- Overflow of the payload buffer drops the message. The callback runs when index == total.

## Messages
All start with `'S' 'T' id` and end with `'E' 'N'`.
- Host mode command: `S T id mode E N` (6 bytes), mode in `LSRHOCV`.
  L idle, S send (also the handshake), R learn, C cancel; H, O, V just report state.
- Host send: `S T id 'D' meta body... E N`, length at least 8. Meta is 0 from the transmitter.
- Dongle status: `S T id type meta E N` (7 bytes); `type` echoes the mode char, state = (meta >> 3) & 3
  (0 idle, 1 send, 2 learn).
- Dongle learned signal: `S T id 'D' 0x00 body... E N`.

## Signal body
One byte per chunk: bit 7 = 1 mark / 0 space, bits 6..0 = duration in 16 us units.
Durations over 127 units continue in following bytes of the same polarity.
- Decode: zero-length chunks skipped, leading spaces skipped, same-polarity chunks merged; output alternates
  mark first. Returns -1 if more than `max_out` entries.
- Encode (learned): units rounded to nearest, minimum 1. If the message would exceed the buffer
  (1024 bytes, `PROTO_IN_MAX_PAYLOAD`), whole entries are kept and the result ends on a mark.

## Session behaviour (`src/dongle.c`)
- Every mode command gets a status reply. R only enters learn state if the receiver starts; otherwise
  the reply reports the unchanged state, and the app aborts.
- A send message gets no reply and stops any learning first.
- Outgoing env counter cycles 1..15; learned-signal id counter cycles 1..255 (never 0).
- A capture ends learning (state back to idle). A stale capture outside learn state is ignored;
  count <= 0 means timeout and sends nothing.
