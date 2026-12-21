# Blaze framing: frames over 64 KB (W2-C)

Written 2026-12-21 for M7 wave 2 ([M7-PLAN.md](../M7-PLAN.md)). Static work only: the game's
decoder in `generated/default/nhllegacy_recomp.*.cpp` (git-ignored), guest image
`out/guest-image.bin` at base 0x82000000. Nothing was run. Addresses and field names only.

## The answer

**The game takes frames longer than 64 KB, and the server may send them.** The 12-byte header's
length is 16 bits, but the BlazeSDK has an extended form: flag **0x10** in the type field (the
low byte of bytes 8-9) and **two more header bytes** that hold the length's high 16 bits. A reply
of 64 KB or more is one frame; paging is not needed for the framing. The most a frame may hold is
**512 KiB (0x80000) at least**; see below for why that is a floor.

The header, then (all big-endian):

| Bytes | Field |
|---|---|
| 0-1 | body length, low 16 bits |
| 2-3 | component |
| 4-5 | command |
| 6-7 | error code (replies) |
| 8 | message type in the high nibble (1 reply, 2 notification, 3 error reply), user index in the low |
| 9 | flags in the high nibble (0x10: the extended length; 0x20 and 0x80: metadata extensions), message id bits 16-19 in the low |
| 10-11 | message id, low 16 bits |
| 12-13 | **only with flag 0x10:** body length bits 16-31 (byte 12 is bits 24-31, byte 13 bits 16-23) |

The body follows the header (12 or 14 bytes).

## Evidence

All in `blazeconnection.cpp` of BlazeSDK 3.19.09 (its source path string is at 0x82332FE8,
referenced from sub_824C76F8).

- **sub_824CBB28, the frame writer.** It reserves a 12-byte header, or 14 when the send buffer's
  capacity is above 0x10000. It writes the length's low 16 bits at bytes 0-1, and when the buffer
  is that large or the length is above 65535 sets flag 0x10 in byte 9 and writes the high 16 bits
  at bytes 12-13.
- **sub_824C8058, the receive dispatch.** Message type is byte 8 >> 4; user index byte 8 & 0xF;
  component bytes 2-3, command 4-5, error 6-7; message id is 20 bits (byte 9 & 0xF, then bytes
  10-11); the length is bytes 0-1 plus ((byte 12 << 8 | byte 13) << 16) when byte 9 & 0x10.
- **sub_824CB308, the receive state machine** (state at conn+3256): the 12-byte header, then
  the extension bytes, then the body.
- **sub_824CB840, the size check and buffer growth.** The header length is
  `12 + (flag 0x10 ? 2 : 0) + (flag 0x20 ? (flag 0x80 ? 8 : 4) : 0)`. If the frame fits the buffer
  space it is taken; if it is larger than the connection's maximum frame size (conn+8) the error
  callback (conn+3208) is called; otherwise the buffer is grown.
- **The maximum frame size.** The constructor sub_824CAE90 stores config[+4] at conn+8. The
  config is built in sub_824C7138: `cfg[0]` is the first size argument (default 0x8000),
  `cfg[1]` is 0x80000 if the second argument is under 0x80000 and else the larger of the two,
  `cfg[2]` is the third argument or 0x80000. So the limit is **never below 0x80000 (512 KiB)**;
  only a larger argument raises it. The caller sub_8251A6E0 passes the hub's fields at +816, +820,
  +824 and +828 (zeroed by the hub constructor sub_835F30A0); the other caller, sub_824CCFA8,
  passes 4096 and 8192, which also gives 0x80000. I did not find code that raises the hub's
  fields, so **512 KiB is the limit unless something sets them: not verified.** Keep replies
  under it (or page them).

Not found: the numeric error code the SDK reports for an oversized frame (the error callback
at conn+3208 was not followed). A reply over the limit would close the connection or fail the
request, not corrupt it.

## What the server does about it

- `server/blaze/tdf.py` (`split_frame`, `decode_packet`, `encode_packet`) and `src/hut/blaze.{h,cpp}`
  (`FrameReader`, `EncodeFrame`) read and write the extended header: a body over 65535 bytes gets
  flag 0x10 and bytes 12-13 automatically; a packet that came with the flag is flagged again when
  it is re-encoded (`Packet.extended`, `Header::extended`), so a frame round trips byte for byte.
- The flag is not part of `type` once decoded (0x1000 is a reply either way).
- Flags 0x20 and 0x80 (metadata the game's decoder skips) are refused: the game's own sender
  never sets them (sub_824CBB28 writes only 0x10), so a frame with them is not from the game.
- Frames over **1 MiB** are refused before their body is read (`kDefaultMaxBody`,
  `MAX_FRAME_BODY`): twice the game's floor, to bound memory. Replies the server makes should stay
  well under 512 KiB.
