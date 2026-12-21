// nhllegacy - what the boot art built on the player's PC shares: nhllegacy_artbuild.cpp (the
// logo) and nhllegacy_promptbuild.cpp (the PlayStation and Switch prompts) read the disc's
// archives and write the boot-art folder's files with these.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nhllegacy_image.h"

namespace rex::kernel {
class TitleRuntime;
}

namespace nhllegacy::artbuild {

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;

constexpr u32 kHeaderSize = 0x60u;  // XPR2 header + texture header; texels follow

// A range of an archive on the disc (a movie, a file), as the game has it: mods aren't read.
std::optional<std::vector<u8>> ReadMovie(rex::kernel::TitleRuntime& title, const char* archive,
                                         u32 offset, u32 size);

// EA's RefPack, as exitmenu-check.py refpack() reads it.
std::optional<std::vector<u8>> RefPack(std::span<const u8> src);

// A BIGF archive's files (an APT movie), RefPack unpacked, as exitmenu-check.py bigf_files has
// them: a dict, so a name that comes twice keeps its first place and its last data.
std::vector<std::pair<std::string, std::vector<u8>>> BigfFiles(std::span<const u8> bigf);
std::optional<std::vector<u8>> BigfFile(std::span<const u8> bigf, std::string_view name);

// The XPR2 if it's the one a recipe was made from (texels' size and hash), else empty.
std::optional<std::vector<u8>> CheckedTexture(std::optional<std::vector<u8>> xpr, u32 texels,
                                              u64 hash);

u64 TexelHash(const u8* data, size_t size);  // BootArtHash: FNV-1a of big-endian 8-byte words

// Written to a .tmp file, then renamed: a file is there whole or not at all.
bool WriteFile(const std::filesystem::path& path, std::span<const u8> a,
               std::span<const u8> b = {});

std::string Utf8(const std::filesystem::path& path);

// --nhllegacy.boot_art_dump: pictures as they are before they're encoded, for the checks
// against the Python builders (width, height as u32, then RGBA).
std::filesystem::path DumpFolder();
void Dump(const std::filesystem::path& folder, const std::string& stem, const image::Rgba& picture);

// nhllegacy_promptbuild.cpp: prompts-playstation.bin and prompts-switch.bin into `folder`.
// Returns a line for the log.
std::string BuildPrompts(rex::kernel::TitleRuntime& title, const std::filesystem::path& folder,
                         const std::filesystem::path& dump);

}  // namespace nhllegacy::artbuild
