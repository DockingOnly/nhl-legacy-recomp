// nhllegacy - the shader cache, built from the player's own disc (M6, 2026-12-20).
//
// The SDK keeps the shaders it has seen in cache\shaders\shareable (pipeline_cache.cpp):
// - 454109EC.xsh: each shader's microcode, as the game gave it to the GPU, under its XXH3;
// - 454109EC.rtv.d3d12.xpso: the pipelines made from them (shader hashes and render states);
// - 454109EC.rtv.d3d12.xrtp: the render target cache's own pipelines (SDK patch 0017).
// At start it translates every shader the pipeline file names and makes those pipelines, so a
// match draws everything from its first frame. Without the files a first match translates its
// shaders as it plays and skips the draws whose pipeline isn't ready yet (whole skaters, LOG
// 2026-12-12). The testers' package ships this PC's files, but a release can't: the .xsh holds
// the game's microcode.
//
// So the exe carries a shader list (assets/shaders/454109EC.shaders, a resource) and builds the
// .xsh from the player's disc when the title launches:
// - of this PC's 866 shaders, 863 are in boot.big as they are and 3 in the game's own image
//   (the xex, in guest memory by then: they're its D3D's own small shaders);
// - a pixel shader is the disc's byte for byte;
// - a vertex shader is the disc's as the game's D3D binds it to a vertex declaration: it fills in
//   each vertex fetch's layout (format, offset, stride), turns the code for an element the
//   declaration doesn't have into its no-op, rewrites at most an instruction or two (the element's
//   default value), and copies the shader with whatever followed it in memory after its last
//   instruction. The list holds the fetches' changed bits as XOR masks, and for the rest the bound
//   shader's own dwords (no-ops, the rewritten instructions, the filler), never anything of the
//   disc's: the writer checks every changed dword against the shader's control flow and takes
//   only those kinds, at most 2 rewritten instructions a shader;
// - the NHL 94 star shader is the disc's with the title's own fix (nhllegacy_shaderfix.cpp).
// So the list holds where each shader is, its size, its hash and those binding changes, plus this
// PC's pipeline descriptions: hashes and render states. No microcode of the game's.
//
// At launch (OnTitleLaunch: the disc is mounted and the image loaded, and the GPU opens these
// files only after it, in TitleRuntime::Launch) the shaders the .xsh lacks are read from the
// disc, each checked against its hash, and added; the list's pipeline descriptions the files
// lack are added too. Whatever the player's own runs added stays. A shader that doesn't check
// out (another release of the game, a damaged disc) is left out and logged, and the game
// translates it when it's first drawn, as it would without a cache. The disc is read as it is:
// mods don't change what goes in the cache (ReadOriginalFiles in nhllegacy_mods.cpp).
//
// The list is written on this PC: --nhllegacy.shader_list=<file> matches the cache's shaders
// against boot.big and the image as the game starts and writes it (scripts/shader-list.ps1). It
// was written 2026-12-20 from 866 shaders: 863 in boot.big, 3 in the image, all matched.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <rex/filesystem/file_system.h>
#include <rex/hash.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/xenos/ucode.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {

void ReadOriginalFiles(bool on);  // nhllegacy_mods.cpp: mods off for this thread's opens
// nhllegacy_shaderfix.cpp: the title's own fixes, on a shader read from the disc.
bool FixShaderFromDisc(uint32_t shader_type, uint32_t* ucode, uint32_t dword_count);
// The game's own copy of a file on its disc, mods or not (below; the boot art reads it too).
std::optional<std::vector<u8>> ReadGameFile(rex::kernel::TitleRuntime& title, const char* path,
                                            u64 offset, size_t size);

namespace {

namespace fs = std::filesystem;

constexpr u32 kTitleId = 0x454109EC;
constexpr char kBootBig[] = "game:\\boot.big";

// The SDK's files (pipeline_cache.cpp, render_target_cache.cpp), all little-endian but the .xsh
// header's version.
constexpr size_t kXshHeader = 8;        // 'XESH', the version (big-endian)
constexpr size_t kXshRecordHeader = 12; // the ucode's XXH3, dword count | type << 31
constexpr size_t kXpsoHeader = 12;      // 'XEPS', 'DXRT' or 'DXRO', the version
constexpr size_t kXrtpHeader = 8;       // 'XRTP', the version
constexpr size_t kXrtpRecord = 8;       // kind, key

// The shader list (version 1), little-endian:
//   +0  'NHSL', +4 version, +8 title ID, +12 shader count, +16 the SDK's .xsh header (8 bytes),
//   +24 the .xpso's size, +28 its record size, +32 the .xrtp's size, +36 0.
//   Then each shader: XXH3 (8), dword count | type << 31 (4), offset in boot.big or guest
//   address (4), source (1: 0 boot.big, 1 the image), flags (1: 1 the title's fix), patch count
//   (2), then each patch: dword index (2), kind (1: 0 XOR the disc's dword with the value, 1 the
//   value replaces it), 0 (1), the value (4).
//   Then the .xpso and the .xrtp as the SDK wrote them (their bad tails left out).
constexpr char kListMagic[4] = {'N', 'H', 'S', 'L'};
constexpr u32 kListVersion = 1;
constexpr size_t kListHeader = 40;
constexpr size_t kListShader = 20;
constexpr size_t kListPatch = 8;
constexpr u8 kSourceBootBig = 0;
constexpr u8 kSourceImage = 1;
constexpr u8 kFlagTitleFix = 1;
constexpr u8 kPatchXor = 0;  // a vertex fetch's layout bits
constexpr u8 kPatchSet = 1;  // the bound shader's dword (a no-op, a rewritten instruction, filler)

struct Patch {
  u16 dword;
  u8 kind;
  u32 value;
};

struct ListShader {
  u64 hash;
  u32 dwords_and_type;
  u32 offset;
  u8 source;
  u8 flags;
  std::vector<Patch> patches;

  u32 Dwords() const { return dwords_and_type & 0x7FFFFFFFu; }
  u32 Type() const { return dwords_and_type >> 31; }
};

struct List {
  u8 xsh_header[kXshHeader];
  std::vector<ListShader> shaders;
  std::span<const u8> xpso;
  u32 xpso_record = 0;
  std::span<const u8> xrtp;
};

template <typename T>
T Get(std::span<const u8> data, size_t at) {
  T value;
  std::memcpy(&value, data.data() + at, sizeof(T));
  return value;
}

template <typename T>
void Put(std::vector<u8>& out, T value) {
  const auto* bytes = reinterpret_cast<const u8*>(&value);
  out.insert(out.end(), bytes, bytes + sizeof(T));
}

u64 Hash(std::span<const u8> data) { return rex::HashXXH3(data); }

std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

double MsSince(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
      .count();
}

std::optional<std::vector<u8>> ReadHostFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  return std::vector<u8>(std::istreambuf_iterator<char>(in), {});
}

// Written beside it, then moved over it, so a crash never leaves the SDK half a file.
bool WriteHostFile(const fs::path& path, std::span<const u8> data) {
  fs::path temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out.write(reinterpret_cast<const char*>(data.data()),
                   static_cast<std::streamsize>(data.size()))) {
      return false;
    }
  }
  std::error_code ec;
  fs::rename(temp, path, ec);
  if (ec) {
    fs::remove(temp, ec);
    return false;
  }
  return true;
}

// The .xsh's valid records: the SDK reads them in order and drops everything from the first one
// whose hash doesn't match its microcode.
struct XshContents {
  size_t valid_end = 0;
  std::set<u64> hashes;
};

XshContents ReadXsh(std::span<const u8> file) {
  XshContents out;
  if (file.size() < kXshHeader) return out;
  size_t at = kXshHeader;
  while (at + kXshRecordHeader <= file.size()) {
    const u64 hash = Get<u64>(file, at);
    const size_t bytes = size_t{Get<u32>(file, at + 8) & 0x7FFFFFFFu} * 4;
    if (at + kXshRecordHeader + bytes > file.size() ||
        Hash(file.subspan(at + kXshRecordHeader, bytes)) != hash) {
      break;
    }
    out.hashes.insert(hash);
    at += kXshRecordHeader + bytes;
  }
  out.valid_end = at;
  return out;
}

// The size of one .xpso record: its first 8 bytes are the XXH3 of the rest (PipelineStoredDescription,
// private to the SDK).
u32 XpsoRecordSize(std::span<const u8> file) {
  if (file.size() < kXpsoHeader + 16) return 0;
  const size_t body = file.size() - kXpsoHeader;
  const u64 first = Get<u64>(file, kXpsoHeader);
  for (u32 size = 16; size <= 4096 && size <= body; size += 4) {
    if (body % size == 0 && Hash(file.subspan(kXpsoHeader + 8, size - 8)) == first) return size;
  }
  return 0;
}

// How many whole records with good hashes a .xpso starts with (the SDK keeps those).
size_t XpsoValidRecords(std::span<const u8> file, u32 record) {
  size_t count = 0;
  for (size_t at = kXpsoHeader; at + record <= file.size(); at += record, ++count) {
    if (Hash(file.subspan(at + 8, record - 8)) != Get<u64>(file, at)) break;
  }
  return count;
}

// What a shader's control flow says about its instructions: which dwords are vertex fetches, and
// which instructions an exec reaches. `guest` is in the console's byte order, as the cache holds
// it.
struct Layout {
  std::vector<bool> fetch;    // per dword
  std::vector<bool> reached;  // per instruction (3 dwords)
};

Layout ShaderLayout(const u32* guest, u32 dword_count) {
  namespace uc = rex::xenos::ucode;
  std::vector<u32> host(guest, guest + dword_count);
  for (u32& word : host) word = std::byteswap(word);
  const u32* ucode = host.data();
  Layout layout{std::vector<bool>(dword_count, false),
                std::vector<bool>(dword_count / 3 + 1, false)};
  u32 cf_bound = dword_count / 3;
  for (u32 i = 0; i < cf_bound; ++i) {
    layout.reached[i] = true;  // control flow
    uc::ControlFlowInstruction cf[2];
    uc::UnpackControlFlowInstructions(ucode + size_t{i} * 3, cf);
    for (const uc::ControlFlowInstruction& c : cf) {
      u32 address, count, sequence;
      switch (c.GetOpcode()) {
        case uc::ControlFlowOpcode::kExec:
        case uc::ControlFlowOpcode::kExecEnd:
          address = c.exec.GetAddress(), count = c.exec.GetCount(), sequence = c.exec.GetSequence();
          break;
        case uc::ControlFlowOpcode::kCondExec:
        case uc::ControlFlowOpcode::kCondExecEnd:
        case uc::ControlFlowOpcode::kCondExecPredClean:
        case uc::ControlFlowOpcode::kCondExecPredCleanEnd:
          address = c.cond_exec.GetAddress(), count = c.cond_exec.GetCount(),
          sequence = c.cond_exec.GetSequence();
          break;
        case uc::ControlFlowOpcode::kCondExecPred:
        case uc::ControlFlowOpcode::kCondExecPredEnd:
          address = c.cond_exec_pred.GetAddress(), count = c.cond_exec_pred.GetCount(),
          sequence = c.cond_exec_pred.GetSequence();
          break;
        default:
          continue;
      }
      cf_bound = std::min(cf_bound, address);
      for (u32 k = 0; k < count; ++k) {
        const size_t at = size_t{address + k} * 3;
        if (at + 3 > dword_count) break;
        layout.reached[address + k] = true;
        if (!((sequence >> (k * 2)) & 1)) continue;  // ALU
        uc::FetchInstruction fetch;
        std::memcpy(&fetch, ucode + at, sizeof(fetch));
        if (fetch.GetOpcode() == uc::FetchOpcode::kVertexFetch) {
          layout.fetch[at] = layout.fetch[at + 1] = layout.fetch[at + 2] = true;
        }
      }
    }
  }
  return layout;
}

// The ALU no-op the game's D3D puts in place of a vertex element's code (host byte order).
bool IsNop(const u32* guest_instruction) {
  return std::byteswap(guest_instruction[0]) == 0xC8000000u && guest_instruction[1] == 0 &&
         std::byteswap(guest_instruction[2]) == 0x02000000u;
}

// --- the list in the exe ----------------------------------------------------------------------

std::optional<List> ParseList(std::span<const u8> data) {
  if (data.size() < kListHeader || std::memcmp(data.data(), kListMagic, 4) != 0 ||
      Get<u32>(data, 4) != kListVersion || Get<u32>(data, 8) != kTitleId) {
    return std::nullopt;
  }
  List list;
  const u32 count = Get<u32>(data, 12);
  std::memcpy(list.xsh_header, data.data() + 16, kXshHeader);
  const u32 xpso_size = Get<u32>(data, 24);
  list.xpso_record = Get<u32>(data, 28);
  const u32 xrtp_size = Get<u32>(data, 32);
  size_t at = kListHeader;
  list.shaders.reserve(count);
  for (u32 i = 0; i < count; ++i) {
    if (at + kListShader > data.size()) return std::nullopt;
    ListShader shader;
    shader.hash = Get<u64>(data, at);
    shader.dwords_and_type = Get<u32>(data, at + 8);
    shader.offset = Get<u32>(data, at + 12);
    shader.source = data[at + 16];
    shader.flags = data[at + 17];
    const u16 patches = Get<u16>(data, at + 18);
    at += kListShader;
    if (at + size_t{patches} * kListPatch > data.size()) return std::nullopt;
    for (u16 p = 0; p < patches; ++p, at += kListPatch) {
      shader.patches.push_back({Get<u16>(data, at), data[at + 2], Get<u32>(data, at + 4)});
    }
    list.shaders.push_back(std::move(shader));
  }
  if (at + size_t{xpso_size} + xrtp_size > data.size()) return std::nullopt;
  list.xpso = data.subspan(at, xpso_size);
  list.xrtp = data.subspan(at + xpso_size, xrtp_size);
  return list;
}

std::span<const u8> ListResource() {
  if (HRSRC found = FindResourceA(nullptr, "NHLLEGACY_SHADER_LIST", MAKEINTRESOURCEA(10))) {
    HGLOBAL loaded = LoadResource(nullptr, found);
    if (const void* data = loaded ? LockResource(loaded) : nullptr) {
      return {static_cast<const u8*>(data), SizeofResource(nullptr, found)};
    }
  }
  return {};
}

fs::path ShareableFolder() {
  const fs::path root = REX_PATHS().cache_root.Get();
  return root.empty() ? fs::path() : root / "shaders" / "shareable";
}

fs::path XshPath(const fs::path& folder) { return folder / std::format("{:08X}.xsh", kTitleId); }
fs::path XpsoPath(const fs::path& folder) {
  return folder / std::format("{:08X}.rtv.d3d12.xpso", kTitleId);
}
fs::path XrtpPath(const fs::path& folder) {
  return folder / std::format("{:08X}.rtv.d3d12.xrtp", kTitleId);
}

// --- building the cache at launch -------------------------------------------------------------

// The .xsh with the list's shaders it lacks, from the disc. Returns how many were added.
struct ShadersAdded {
  size_t from_disc = 0, from_image = 0, left_out = 0, already = 0;
};

ShadersAdded AddShaders(rex::kernel::TitleRuntime& title, const List& list,
                        const fs::path& path) {
  ShadersAdded result;
  std::vector<u8> file = ReadHostFile(path).value_or(std::vector<u8>());
  XshContents contents;
  if (file.size() >= kXshHeader && std::memcmp(file.data(), list.xsh_header, kXshHeader) == 0) {
    contents = ReadXsh(file);
    file.resize(contents.valid_end);
  } else {
    // None yet, or another SDK's, which the SDK would empty anyway.
    file.assign(list.xsh_header, list.xsh_header + kXshHeader);
  }
  std::vector<const ListShader*> missing;
  u32 low = UINT32_MAX, high = 0;
  for (const ListShader& shader : list.shaders) {
    if (contents.hashes.count(shader.hash)) {
      ++result.already;
      continue;
    }
    missing.push_back(&shader);
    if (shader.source == kSourceBootBig) {
      low = std::min(low, shader.offset);
      high = std::max(high, shader.offset + shader.Dwords() * 4);
    }
  }
  if (missing.empty()) return result;

  std::optional<std::vector<u8>> boot;
  if (low < high) {
    boot = ReadGameFile(title, kBootBig, low, high - low);
    if (!boot) REXLOG_WARN("nhllegacy: shader cache: {} can't be read", kBootBig);
  }
  const rex::memory::GuestMembase membase = title.GetMembase();
  std::vector<u32> ucode;
  for (const ListShader* shader : missing) {
    const size_t bytes = size_t{shader->Dwords()} * 4;
    ucode.assign(shader->Dwords(), 0);
    if (shader->source == kSourceBootBig && boot) {
      std::memcpy(ucode.data(), boot->data() + (shader->offset - low), bytes);
    } else if (shader->source == kSourceImage) {
      std::memcpy(ucode.data(), membase.TranslateVirtual<const u8*>(shader->offset), bytes);
    } else {
      ++result.left_out;
      continue;
    }
    for (const Patch& patch : shader->patches) {
      if (patch.dword >= ucode.size()) continue;
      u32& word = ucode[patch.dword];
      word = patch.kind == kPatchXor ? word ^ patch.value : patch.value;
    }
    if (shader->flags & kFlagTitleFix) {
      FixShaderFromDisc(shader->Type(), ucode.data(), shader->Dwords());
    }
    const std::span<const u8> made(reinterpret_cast<const u8*>(ucode.data()), bytes);
    if (Hash(made) != shader->hash) {
      if (++result.left_out <= 5) {
        REXLOG_WARN("nhllegacy: shader cache: shader {:016X} ({} at {:08X}) isn't the one "
                    "expected, left out",
                    shader->hash, shader->source == kSourceImage ? "the image" : kBootBig,
                    shader->offset);
      }
      continue;
    }
    Put(file, shader->hash);
    Put(file, shader->dwords_and_type);
    file.insert(file.end(), made.begin(), made.end());
    ++(shader->source == kSourceImage ? result.from_image : result.from_disc);
  }
  if (result.from_disc + result.from_image && !WriteHostFile(path, file)) {
    REXLOG_WARN("nhllegacy: shader cache: {} can't be written", Utf8(path));
    result.from_disc = result.from_image = 0;
  }
  return result;
}

// A pipeline file with the list's records it lacks (same header only: another SDK's file is the
// SDK's to empty). A record's identity is its first 8 bytes; with `hashed` they're the XXH3 of the
// rest, and the file is cut at the first record that doesn't match, where the SDK stops reading.
// Returns how many were added.
size_t AddRecords(const fs::path& path, std::span<const u8> shipped, size_t header, size_t record,
                  bool hashed) {
  if (shipped.size() < header || record == 0) return 0;
  std::vector<u8> file = ReadHostFile(path).value_or(std::vector<u8>());
  if (file.size() < header) {
    file.assign(shipped.begin(), shipped.begin() + header);
  } else if (std::memcmp(file.data(), shipped.data(), header) != 0) {
    return 0;
  }
  size_t have = (file.size() - header) / record;
  if (hashed) have = std::min(have, XpsoValidRecords(file, static_cast<u32>(record)));
  file.resize(header + have * record);
  std::set<u64> keys;
  for (size_t i = 0; i < have; ++i) keys.insert(Get<u64>(file, header + i * record));
  size_t added = 0;
  for (size_t at = header; at + record <= shipped.size(); at += record) {
    const std::span<const u8> one = shipped.subspan(at, record);
    if (keys.insert(Get<u64>(one, 0)).second) {
      file.insert(file.end(), one.begin(), one.end());
      ++added;
    }
  }
  if (added && !WriteHostFile(path, file)) {
    REXLOG_WARN("nhllegacy: shader cache: {} can't be written", Utf8(path));
    return 0;
  }
  return added;
}

// --- writing the list on this PC --------------------------------------------------------------

struct Haystack {
  std::span<const u8> data;
  u8 source;
  u32 base;  // the offset or guest address of data[0]
};

// Every 4-byte-aligned place where `needle` sits in `hay`, at most `limit`.
void FindAll(const Haystack& hay, std::span<const u8> needle, size_t limit,
             const std::function<void(size_t)>& found) {
  const std::boyer_moore_horspool_searcher searcher(needle.begin(), needle.end());
  auto it = hay.data.begin();
  size_t n = 0;
  while (n < limit) {
    it = std::search(it, hay.data.end(), searcher);
    if (it == hay.data.end()) break;
    const size_t at = static_cast<size_t>(it - hay.data.begin());
    if (at % 4 == 0) {
      found(at);
      ++n;
    }
    ++it;
  }
}

struct Match {
  u8 source;
  u32 offset;
  u8 flags = 0;
  std::vector<Patch> patches;
  u32 rewritten = 0;  // instructions the binding rewrote
  u32 nops = 0;       // dwords of no-ops
  u32 filler = 0;     // dwords after the last instruction
};

constexpr u32 kMaxRewritten = 2;

// The disc's shader at `disc` as the binding left it in `bound`: only vertex fetch bits, no-ops,
// filler and at most kMaxRewritten rewritten instructions may differ.
std::optional<Match> Bind(const u32* disc, const u32* bound, u32 dwords, const Layout& layout) {
  Match match{};
  std::set<u32> rewritten;
  for (u32 i = 0; i < dwords; ++i) {
    if (disc[i] == bound[i]) continue;
    if (i > 0xFFFF) return std::nullopt;
    const u32 instruction = i / 3;
    if (layout.fetch[i]) {
      match.patches.push_back({static_cast<u16>(i), kPatchXor, disc[i] ^ bound[i]});
      continue;
    }
    if (!layout.reached[instruction] || instruction * 3 + 3 > dwords) {
      ++match.filler;
    } else if (IsNop(bound + size_t{instruction} * 3)) {
      ++match.nops;
    } else {
      rewritten.insert(instruction);
      if (rewritten.size() > kMaxRewritten) return std::nullopt;
    }
    match.patches.push_back({static_cast<u16>(i), kPatchSet, bound[i]});
  }
  match.rewritten = static_cast<u32>(rewritten.size());
  return match;
}

// Where a cached shader comes from: the same bytes, the disc's as the binding left it, or the
// title's fix of a disc shader.
std::optional<Match> FindShader(std::span<const u8> ucode, u32 type,
                                const std::vector<Haystack>& hays) {
  const u32 dwords = static_cast<u32>(ucode.size() / 4);
  const auto* words = reinterpret_cast<const u32*>(ucode.data());
  for (const Haystack& hay : hays) {
    std::optional<size_t> exact;
    FindAll(hay, ucode, 1, [&](size_t at) { exact = at; });
    if (exact) return Match{hay.source, static_cast<u32>(hay.base + *exact)};
  }
  const Layout layout = ShaderLayout(words, dwords);
  std::optional<Match> best;
  std::vector<u32> disc(dwords);
  for (const Haystack& hay : hays) {
    std::set<size_t> starts;
    const u32 window = std::min<u32>(dwords, 8);
    const u32 step = std::max<u32>(1, (dwords - window) / 6);
    for (u32 w = 0; w + window <= dwords; w += step) {
      u32 zeros = 0;
      for (u32 i = w; i < w + window; ++i) zeros += words[i] == 0;
      if (zeros * 2 > window) continue;
      FindAll(hay, ucode.subspan(size_t{w} * 4, size_t{window} * 4), 64, [&](size_t at) {
        if (at >= size_t{w} * 4) starts.insert(at - size_t{w} * 4);
      });
    }
    for (size_t start : starts) {
      if (start + ucode.size() > hay.data.size()) continue;
      std::memcpy(disc.data(), hay.data.data() + start, ucode.size());
      std::vector<u32> fixed = disc;
      if (FixShaderFromDisc(type, fixed.data(), dwords) &&
          std::memcmp(fixed.data(), words, ucode.size()) == 0) {
        Match match{hay.source, static_cast<u32>(hay.base + start)};
        match.flags = kFlagTitleFix;
        return match;
      }
      std::optional<Match> match = Bind(disc.data(), words, dwords, layout);
      if (!match) continue;
      match->source = hay.source;
      match->offset = static_cast<u32>(hay.base + start);
      // Fewest rewritten instructions, then fewest changes.
      if (!best || std::pair(match->rewritten, match->patches.size()) <
                       std::pair(best->rewritten, best->patches.size())) {
        best = std::move(match);
      }
    }
  }
  return best;
}

void WriteList(rex::kernel::TitleRuntime& title, u32 image_base, u32 image_data_end,
               const fs::path& out_path) {
  const auto start = std::chrono::steady_clock::now();
  const fs::path folder = ShareableFolder();
  const std::optional<std::vector<u8>> xsh = ReadHostFile(XshPath(folder));
  if (!xsh || xsh->size() < kXshHeader) {
    REXLOG_ERROR("nhllegacy: shader list: no shader cache at {}", Utf8(XshPath(folder)));
    return;
  }
  const std::optional<std::vector<u8>> boot = ReadGameFile(title, kBootBig, 0, SIZE_MAX);
  if (!boot) {
    REXLOG_ERROR("nhllegacy: shader list: {} can't be read", kBootBig);
    return;
  }
  const u8* image = title.GetMembase().TranslateVirtual<const u8*>(image_base);
  const std::vector<Haystack> hays = {
      {*boot, kSourceBootBig, 0},
      {std::span<const u8>(image, image_data_end - image_base), kSourceImage, image_base}};

  std::vector<u8> shaders;
  u32 count = 0, from_image = 0, patched = 0, fixed = 0, missing = 0;
  size_t fetch_dwords = 0, set_dwords = 0, nops = 0, filler = 0, rewritten = 0,
         rewritten_shaders = 0;
  const std::span<const u8> file(*xsh);
  const XshContents contents = ReadXsh(file);
  for (size_t at = kXshHeader; at < contents.valid_end;) {
    const u64 hash = Get<u64>(file, at);
    const u32 dwords_and_type = Get<u32>(file, at + 8);
    const size_t bytes = size_t{dwords_and_type & 0x7FFFFFFFu} * 4;
    const std::span<const u8> ucode = file.subspan(at + kXshRecordHeader, bytes);
    at += kXshRecordHeader + bytes;
    const std::optional<Match> match = FindShader(ucode, dwords_and_type >> 31, hays);
    if (!match) {
      ++missing;
      REXLOG_WARN("nhllegacy: shader list: shader {:016X} ({} dwords, {}) isn't on the disc, left "
                  "out",
                  hash, bytes / 4, dwords_and_type >> 31 ? "pixel" : "vertex");
      continue;
    }
    Put(shaders, hash);
    Put(shaders, dwords_and_type);
    Put(shaders, match->offset);
    Put(shaders, match->source);
    Put(shaders, match->flags);
    Put(shaders, static_cast<u16>(match->patches.size()));
    for (const Patch& patch : match->patches) {
      Put(shaders, patch.dword);
      Put(shaders, patch.kind);
      Put(shaders, u8{0});
      Put(shaders, patch.value);
      ++(patch.kind == kPatchXor ? fetch_dwords : set_dwords);
    }
    ++count;
    from_image += match->source == kSourceImage;
    patched += !match->patches.empty();
    fixed += (match->flags & kFlagTitleFix) != 0;
    nops += match->nops;
    filler += match->filler;
    rewritten += match->rewritten;
    rewritten_shaders += match->rewritten != 0;
  }

  // The pipeline files, each record once: the SDK appends a pipeline again when a run makes it
  // anew (this PC's .xpso had 1,287 records, 571 of them different).
  const auto unique = [](const std::vector<u8>& from, size_t header, size_t record,
                         size_t count) {
    std::vector<u8> out(from.begin(), from.begin() + header);
    std::set<u64> keys;
    for (size_t i = 0; i < count; ++i) {
      const std::span<const u8> one = std::span<const u8>(from).subspan(header + i * record, record);
      if (keys.insert(Get<u64>(one, 0)).second) out.insert(out.end(), one.begin(), one.end());
    }
    return out;
  };
  std::vector<u8> xpso = ReadHostFile(XpsoPath(folder)).value_or(std::vector<u8>());
  const u32 record = XpsoRecordSize(xpso);
  xpso = record ? unique(xpso, kXpsoHeader, record, XpsoValidRecords(xpso, record))
                : std::vector<u8>();
  std::vector<u8> xrtp = ReadHostFile(XrtpPath(folder)).value_or(std::vector<u8>());
  xrtp = xrtp.size() >= kXrtpHeader
             ? unique(xrtp, kXrtpHeader, kXrtpRecord, (xrtp.size() - kXrtpHeader) / kXrtpRecord)
             : std::vector<u8>();

  std::vector<u8> out;
  out.insert(out.end(), kListMagic, kListMagic + 4);
  Put(out, kListVersion);
  Put(out, kTitleId);
  Put(out, count);
  out.insert(out.end(), xsh->begin(), xsh->begin() + kXshHeader);
  Put(out, static_cast<u32>(xpso.size()));
  Put(out, record);
  Put(out, static_cast<u32>(xrtp.size()));
  Put(out, u32{0});
  out.insert(out.end(), shaders.begin(), shaders.end());
  out.insert(out.end(), xpso.begin(), xpso.end());
  out.insert(out.end(), xrtp.begin(), xrtp.end());
  std::error_code ec;
  if (out_path.has_parent_path()) fs::create_directories(out_path.parent_path(), ec);
  if (!WriteHostFile(out_path, out)) {
    REXLOG_ERROR("nhllegacy: shader list: {} can't be written", Utf8(out_path));
    return;
  }
  REXLOG_INFO("nhllegacy: shader list: {} ({} bytes): {} shaders, {} in the image, {} bound by "
              "the game's D3D ({} vertex fetch dwords XORed; {} dwords set: {} of no-ops, {} of "
              "filler, {} rewritten instructions in {} shaders), {} with the title's fix, {} left "
              "out; {} pipelines ({} bytes each), {} render target pipelines; {:.0f} ms",
              Utf8(out_path), out.size(), count, from_image, patched, fetch_dwords, set_dwords,
              nops, filler, rewritten, rewritten_shaders, fixed, missing,
              record ? (xpso.size() - kXpsoHeader) / record : 0, record,
              xrtp.size() >= kXrtpHeader ? (xrtp.size() - kXrtpHeader) / kXrtpRecord : 0,
              MsSince(start));
}

}  // namespace

// The game's own copy of a file on its disc, mods or not: a range of it, or all of it
// (size SIZE_MAX). The mods overlay is skipped for this open.
std::optional<std::vector<u8>> ReadGameFile(rex::kernel::TitleRuntime& title, const char* path,
                                            u64 offset, size_t size) {
  ReadOriginalFiles(true);
  auto opened = title.GetFileSystem().Open(path, {});
  ReadOriginalFiles(false);
  if (!opened || !opened->file) return std::nullopt;
  if (size == SIZE_MAX) {
    const u64 length = opened->file->GetInfo().size;
    if (offset > length) return std::nullopt;
    size = static_cast<size_t>(length - offset);
  }
  std::vector<u8> data(size);
  size_t done = 0;
  while (done < size) {
    auto read = opened->file->Read(std::span<u8>(data).subspan(done), offset + done);
    if (!read || *read == 0) return std::nullopt;
    done += *read;
  }
  return data;
}

void BuildShaderCache(rex::kernel::TitleRuntime& title, u32 image_base, u32 image_data_end) {
  if (const std::string out = GetSettings().shader_list.Get(); !out.empty()) {
    WriteList(title, image_base, image_data_end, fs::path(std::u8string(out.begin(), out.end())));
  }
  if (!GetSettings().shader_cache_from_disc.Get()) {
    REXLOG_INFO("nhllegacy: shader cache: not built from the disc (shader_cache_from_disc off)");
    return;
  }
  const auto start = std::chrono::steady_clock::now();
  const std::optional<List> list = ParseList(ListResource());
  const fs::path folder = ShareableFolder();
  if (!list || folder.empty()) {
    REXLOG_WARN("nhllegacy: shader cache: {}", list ? "no cache folder" : "no shader list in the exe");
    return;
  }
  std::error_code ec;
  fs::create_directories(folder, ec);
  const ShadersAdded shaders = AddShaders(title, *list, XshPath(folder));
  size_t pipelines = 0, rt = 0;
  if (list->xpso_record) {
    pipelines = AddRecords(XpsoPath(folder), list->xpso, kXpsoHeader, list->xpso_record, true);
  }
  rt = AddRecords(XrtpPath(folder), list->xrtp, kXrtpHeader, kXrtpRecord, false);
  const size_t added = shaders.from_disc + shaders.from_image;
  if (added || pipelines || rt || shaders.left_out) {
    REXLOG_INFO("nhllegacy: shader cache: {} shaders added from the disc ({} from boot.big, {} "
                "from the game's image), {} were there, {} left out; {} pipelines and {} render "
                "target pipelines added; {:.0f} ms ({})",
                added, shaders.from_disc, shaders.from_image, shaders.already, shaders.left_out,
                pipelines, rt, MsSince(start), Utf8(folder));
  } else {
    REXLOG_INFO("nhllegacy: shader cache: all {} of the list's shaders and pipelines are there "
                "({:.0f} ms)",
                list->shaders.size(), MsSince(start));
  }
}

}  // namespace nhllegacy
