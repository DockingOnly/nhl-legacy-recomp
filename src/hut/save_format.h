// nhllegacy - the HUT save file's bytes (save_format.cpp): a PlayerSave to a file and back.
//
// A 20-byte header, little-endian, the same for every format version:
//   "NHUT", u32 format version, u64 body size, u32 CRC-32 of (version, size, body)
// and then the body, TDF fields.

#pragma once

#include <span>

#include "save.h"

namespace nhllegacy::hut {

// Goes up with anything an older build must not drop when it writes the file again: a new member
// of PlayerSave, Card or Squad included (their lines are in save_format.cpp).
inline constexpr u32 kSaveVersion = 2;

enum class SaveRead { kOk, kDamaged, kNewer };

// The whole file. Throws std::logic_error when a section's field doesn't fit its type, or when
// the bytes wouldn't read back (sections nested too deep).
tdf::Bytes EncodeSave(const PlayerSave& save);
// Fills `save` only on kOk.
SaveRead DecodeSave(std::span<const u8> file, PlayerSave& save);
// The checksum of a file's header and body as they stand (tests make files of other versions).
u32 SaveChecksum(std::span<const u8> file);

}  // namespace nhllegacy::hut
