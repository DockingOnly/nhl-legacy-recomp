// nhllegacy - the game's own button prompts follow the pad: PlayStation art on a DualSense or
// DualShock, Switch letters on a Switch pad, Xbox otherwise.
//
// The game draws every prompt (the help bar, the menus' A, the pause menu, the loading screens)
// from a small APT movie per button in boot.big (a.big, b.big, lb.big, start.big ...): one 32x32
// to 64x64 DXT5 texture each, which every other movie imports. The game redraws them for each pad
// at its first start (nhllegacy_promptbuild.cpp, scripts/button_prompts.py ported) and writes the
// texels into the boot-art folder (prompts-playstation.bin, prompts-switch.bin: they keep the
// game's outlines, so they are built from the player's disc like the rest of the boot art, never
// shipped). The APT loader hook (nhllegacy_bootart.cpp) hands
// every XPR2 it loads to PromptsTextureLoaded; a button's texture is known by its header and the
// hash of its texels, as the logos are.
//
// The XPR2 is only the file as read: the parser (sub_82748A20, hooked below) copies the texels
// into a 4 KB-aligned block of its own and returns the texture's header, whose fetch constant
// holds the block's address (in the 0xE0000000 view, as the CPU wrote it). The texels are
// swapped in the XPR2 before that copy, and the copy is what is remembered.
//
// Switching pads rewrites the texels of every remembered button in guest memory. The GPU's
// texture cache watches the memory it uploaded textures from (the page protection the SDK's
// shared memory sets up): the write invalidates the cached copy and the next draw loads the new
// texels, so the prompts change on the next frame without an SDK patch. Before a write, the place
// is checked again (the hash of what we last put there): a movie that was unloaded leaves memory
// that may hold something else by now, and is forgotten instead.
//
// The Game Manual's controls pages are 1024x1024 pictures with the Xbox icons drawn in
// (nhllegacy_promptbuild.cpp redraws them, as scripts/manual_prompts.py does). They load through APT like the buttons, but a page is
// 1 MB, so its entries are sparse: only the 16-byte chunks a style changes, with the game's bytes
// beside them. A switch puts the game's bytes back where the old style changed them, then the new
// style's; nothing keeps a copy of the page.
//
// Words: the loading screens' "Press START" is a string, looked up by id like all the game's text
// through the string service (sub_8296B2A8, hooked below: it writes the text, NUL-ended, into the
// caller's buffer). For the ids in kWords the text is the pad's word instead. A screen looks its
// text up when it shows, so a word changes the next time its screen comes up, not on the spot.
//
// Textures outside APT: the practice rink's "LS" and "RS" under the stick dials are RenderWare
// textures (cacherender.big rendering/controllervis/texlib_0.rx2), loaded by the engine's own
// streamer. The SDK's texture load filter (patch 0022) shows the title each texture as the GPU is
// about to load it from guest memory; one whose size, format and texels match an entry with a
// RAWTEX01 header (scripts/prompt_pictures.py: RawTexture) gets the style's texels there, and is
// remembered like the buttons, so a pad switch rewrites it too.
//
// What decides the style: nhllegacy.button_prompts. "auto" follows the pad used last, as the F1
// menu's hints do (nhllegacy_menu.cpp: NotePad, by SDL's pad type); keys count only with the
// keyboard playing as a controller (hid.mnk_mode), and give Xbox prompts. Before anything is
// pressed, the first pad connected decides.

#include "generated/default/nhllegacy_funcs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <rex/gpu/texture_load_filter.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/settings_registry.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {

std::span<const u8> BootArtData(const char* name);  // nhllegacy_bootart.cpp: the boot-art folder
u64 BootArtHash(const u8* data, size_t size);      // nhllegacy_bootart.cpp: Fnv1a64Words

enum class PromptStyle : u8 { kXbox, kPlayStation, kSwitch };

namespace {

// --- checked by scripts/button_prompts.py: keep in sync -----------------------------------------
constexpr char kPromptMagic[] = "NHLPRM01";
constexpr u32 kHeaderSize = 0x60u;  // XPR2 header + texture header
constexpr char kRawMagic[] = "RAWTEX01";  // a texture outside APT: then u32 w, h, format, tiled
constexpr u32 kSparse = 0x80000000u;  // in an entry's size: only the chunks that change follow
constexpr size_t kChunk = 16;         // a sparse entry's unit: u32 offset, then the game's and ours
constexpr size_t kPruneAt = 128;    // live textures kept before checking which are gone
// -------------------------------------------------------------------------------------------------

constexpr const char* kStyleFiles[] = {nullptr, "NHLLEGACY_PROMPTS_PLAYSTATION",
                                       "NHLLEGACY_PROMPTS_SWITCH"};
constexpr const char* kStyleNames[] = {"Xbox", "PlayStation", "Switch"};
constexpr size_t kStyles = std::size(kStyleNames);

// The game's strings that name an Xbox button, and what the other pads say (nullptr: the game's
// text). Found by logging every id the screens on docs/BUTTON-PROMPTS.md look up.
struct Word {
  const char* id;
  std::array<const char*, kStyles> text;
};
constexpr Word kWords[] = {
    {"PressStart", {nullptr, "Press OPTIONS", "Press +"}},  // the loading screens' footer
};

// One of the game's button textures, and what each style puts in it (empty: the Xbox texels).
struct Button {
  const u8* header = nullptr;
  u32 size = 0;
  u64 xbox_hash = 0;
  std::vector<u8> xbox;  // copied from the game the first time it loads
  std::array<std::span<const u8>, kStyles> texels{};
  std::array<u64, kStyles> hashes{};
  // A big texture (a manual page) keeps only the chunks each style changes: u32 offset, the
  // game's kChunk bytes, ours. Its xbox copy stays empty.
  bool sparse = false;
  std::array<std::span<const u8>, kStyles> chunks{};
};
constexpr size_t kChunkEntry = 4 + 2 * kChunk;

// A button texture the game has loaded: where its texels are, and the style they're in now.
struct Live {
  u32 address;
  u16 button;
  PromptStyle style;
};

std::mutex g_mutex;
std::vector<Button> g_buttons;
std::vector<Live> g_live;
u8* g_base = nullptr;
PromptStyle g_style = PromptStyle::kXbox;  // what the textures show
std::atomic<PromptStyle> g_pad{PromptStyle::kXbox};  // the pad used last, for "auto"
// A button XPR2 between the loader hook and its parse, on this thread (loaders run on several):
// where it was, which button, in what style.
struct Pending {
  u32 address;
  u16 button;
  PromptStyle style;
};
thread_local std::optional<Pending> g_pending;
bool g_loaded = false;

// The raw textures' kinds, filled by Load before g_ready (and not changed after), so the texture
// load filter can turn away every other texture without the lock.
struct RawKind {
  u32 width, height, format, size;
};
std::vector<RawKind> g_raw_kinds;
std::atomic<bool> g_ready{false};

bool IsRaw(const Button& b) {
  return std::memcmp(b.header, kRawMagic, sizeof(kRawMagic) - 1) == 0;
}

PromptStyle Wanted() {
  const std::string setting = GetSettings().button_prompts.Get();
  if (setting == "xbox") return PromptStyle::kXbox;
  if (setting == "playstation") return PromptStyle::kPlayStation;
  if (setting == "switch") return PromptStyle::kSwitch;
  return g_pad.load();
}

// The boot-art files, read once (under g_mutex).
void Load() {
  if (g_loaded) return;
  g_loaded = true;
  g_style = Wanted();  // the setting's style from the first texture on
  for (size_t style = 1; style < kStyles; ++style) {
    const std::span<const u8> data = BootArtData(kStyleFiles[style]);
    if (data.empty()) {
      REXLOG_INFO("nhllegacy: button prompts: no {} art in the boot-art folder (the game builds it "
                  "from the disc when it's missing: see the boot art lines above); those pads get "
                  "Xbox prompts",
                  kStyleNames[style]);
      continue;
    }
    size_t at = sizeof(kPromptMagic) - 1 + 4;
    u32 count = 0;
    if (data.size() < at || std::memcmp(data.data(), kPromptMagic, at - 4) != 0) {
      REXLOG_WARN("nhllegacy: button prompts: {} art doesn't parse", kStyleNames[style]);
      continue;
    }
    std::memcpy(&count, data.data() + at - 4, 4);
    size_t found = 0;
    for (u32 i = 0; i < count; ++i) {
      u32 size = 0;
      u64 hash = 0;
      if (at + 12 + kHeaderSize > data.size()) break;
      std::memcpy(&size, data.data() + at, 4);
      std::memcpy(&hash, data.data() + at + 4, 8);
      const u8* header = data.data() + at + 12;
      const u8* texels = header + kHeaderSize;
      const bool sparse = (size & kSparse) != 0;
      size &= ~kSparse;
      if (size == 0 || size > 0x100000u) break;
      u64 new_hash = 0;
      u32 chunk_count = 0;
      if (sparse) {
        if (texels + 12 > data.data() + data.size()) break;
        std::memcpy(&new_hash, texels, 8);
        std::memcpy(&chunk_count, texels + 8, 4);
        texels += 12;
        const size_t length = size_t(chunk_count) * kChunkEntry;
        if (length > size_t(data.data() + data.size() - texels)) break;
        bool inside = true;
        for (u32 c = 0; c < chunk_count && inside; ++c) {
          u32 offset = 0;
          std::memcpy(&offset, texels + c * kChunkEntry, 4);
          inside = offset % kChunk == 0 && offset + kChunk <= size;
        }
        if (!inside) break;
        at = size_t(texels - data.data()) + length;
      } else {
        if (texels + size > data.data() + data.size()) break;
        at += 12 + kHeaderSize + size;
      }
      Button* b = nullptr;
      for (Button& c : g_buttons) {
        if (c.size == size && c.xbox_hash == hash && !std::memcmp(c.header, header, kHeaderSize)) {
          b = &c;
        }
      }
      if (!b) {
        b = &g_buttons.emplace_back();
        b->header = header;
        b->size = size;
        b->xbox_hash = hash;
        b->hashes[0] = hash;
      }
      if (sparse) {
        b->sparse = true;
        b->chunks[style] = {texels, size_t(chunk_count) * kChunkEntry};
        b->hashes[style] = new_hash;
      } else {
        b->texels[style] = {texels, size};
        b->hashes[style] = BootArtHash(texels, size);
      }
      ++found;
    }
    if (found != count) {
      REXLOG_WARN("nhllegacy: button prompts: {} art is cut short ({} of {})", kStyleNames[style],
                  found, count);
    }
    REXLOG_INFO("nhllegacy: button prompts: {} {} button textures", found, kStyleNames[style]);
  }
  for (const Button& b : g_buttons) {
    if (!IsRaw(b)) continue;
    RawKind kind{0, 0, 0, b.size};
    std::memcpy(&kind.width, b.header + 8, 4);
    std::memcpy(&kind.height, b.header + 12, 4);
    std::memcpy(&kind.format, b.header + 16, 4);
    if (std::none_of(g_raw_kinds.begin(), g_raw_kinds.end(), [&](const RawKind& k) {
          return std::memcmp(&k, &kind, sizeof(k)) == 0;
        })) {
      g_raw_kinds.push_back(kind);
    }
  }
  g_ready.store(true, std::memory_order_release);
}

// The texels `style` puts in button b: its own, else the Xbox ones (when known).
std::span<const u8> TexelsFor(const Button& b, PromptStyle style) {
  const std::span<const u8> own = b.texels[size_t(style)];
  if (!own.empty()) return own;
  return {b.xbox.data(), b.xbox.size()};
}

u64 HashFor(const Button& b, PromptStyle style) {
  const size_t s = size_t(style);
  return b.texels[s].empty() && b.chunks[s].empty() ? b.xbox_hash : b.hashes[s];
}

// A live texture's memory may be gone by the time a pad switch comes: when the game frees it, the
// SDK takes its pages away (no access), and touching them crashed the game (2026-12-16, the
// user's DualSense test). So these look first, and catch the fault if the game frees it between
// the look and the touch. (A write to a watched page still faults into the SDK's own handler
// first, which runs before this one.)
bool Present(const u8* p, size_t n) {
#ifdef _WIN32
  const u8* end = p + n;
  while (p < end) {
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(p, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || info.Protect == 0) {
      return false;
    }
    p = static_cast<const u8*>(info.BaseAddress) + info.RegionSize;
  }
#endif
  return true;
}

bool LiveHash(const u8* p, size_t n, u64* out) {
  if (!Present(p, n)) return false;
#ifdef _WIN32
  __try {
    *out = BootArtHash(p, n);
  } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                               : EXCEPTION_CONTINUE_SEARCH) {
    return false;
  }
#else
  *out = BootArtHash(p, n);
#endif
  return true;
}

bool LiveCopy(u8* to, const u8* from, size_t n) {
  if (!Present(to, n)) return false;
#ifdef _WIN32
  __try {
    std::memcpy(to, from, n);
  } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                               : EXCEPTION_CONTINUE_SEARCH) {
    return false;
  }
#else
  std::memcpy(to, from, n);
#endif
  return true;
}

// A sparse texture from `from` to `to` in place: the game's bytes back where `from` changed them,
// then `to`'s.
void PutChunks(u8* texels, const Button& b, PromptStyle from, PromptStyle to) {
  const std::span<const u8> undo = b.chunks[size_t(from)], put = b.chunks[size_t(to)];
  for (size_t c = 0; c < undo.size(); c += kChunkEntry) {
    u32 offset = 0;
    std::memcpy(&offset, undo.data() + c, 4);
    std::memcpy(texels + offset, undo.data() + c + 4, kChunk);
  }
  for (size_t c = 0; c < put.size(); c += kChunkEntry) {
    u32 offset = 0;
    std::memcpy(&offset, put.data() + c, 4);
    std::memcpy(texels + offset, put.data() + c + 4 + kChunk, kChunk);
  }
}

bool LiveChunks(u8* texels, const Button& b, PromptStyle from, PromptStyle to) {
  if (!Present(texels, b.size)) return false;
#ifdef _WIN32
  __try {
    PutChunks(texels, b, from, to);
  } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                               : EXCEPTION_CONTINUE_SEARCH) {
    return false;
  }
#else
  PutChunks(texels, b, from, to);
#endif
  return true;
}

// Whether a live texture still holds the button as we left it.
bool StillThere(const Live& live) {
  const Button& b = g_buttons[live.button];
  u64 hash = 0;
  return LiveHash(g_base + live.address, b.size, &hash) && hash == HashFor(b, live.style);
}

// Puts `style` into a live texture; false (and nothing written) if the place no longer holds
// the button as we left it.
bool Rewrite(Live& live, PromptStyle style) {
  const Button& b = g_buttons[live.button];
  if (!StillThere(live)) return false;
  if (b.sparse) {
    if (style != live.style && !LiveChunks(g_base + live.address, b, live.style, style)) {
      return false;
    }
    live.style = style;
    return true;
  }
  const std::span<const u8> wanted = TexelsFor(b, style);
  if (wanted.size() != b.size) return false;
  if (HashFor(b, style) != HashFor(b, live.style)) {
    // A watched page faults here, and the SDK's handler drops the GPU's copy of the texture.
    if (!LiveCopy(g_base + live.address, wanted.data(), b.size)) return false;
  }
  live.style = style;
  return true;
}


void Apply() {
  const PromptStyle style = Wanted();
  std::lock_guard lock(g_mutex);
  if (style == g_style) return;
  g_style = style;
  if (!g_base) {
    REXLOG_INFO("nhllegacy: button prompts: {}", kStyleNames[size_t(style)]);
    return;
  }
  size_t done = 0, gone = 0;
  std::erase_if(g_live, [&](Live& live) {
    if (Rewrite(live, style)) {
      ++done;
      return false;
    }
    ++gone;
    return true;
  });
  REXLOG_INFO("nhllegacy: button prompts: {} ({} textures rewritten, {} unloaded)",
              kStyleNames[size_t(style)], done, gone);
}

}  // namespace

// The APT image loader hook (nhllegacy_bootart.cpp): an XPR2 the game just loaded, before it
// parses it. A button's texels are swapped here already, so the copy the parse makes (below)
// starts in the style in use.
void PromptsTextureLoaded(u8* base, u32 address) {
  if (address == 0) return;
  std::lock_guard lock(g_mutex);
  Load();
  if (g_buttons.empty()) return;
  g_base = base;
  u8* xpr = base + address;
  u32 hashed_size = 0;
  u64 hash = 0;
  for (size_t i = 0; i < g_buttons.size(); ++i) {
    Button& b = g_buttons[i];
    if (std::memcmp(xpr, b.header, kHeaderSize) != 0) continue;
    if (hashed_size != b.size) {
      hash = BootArtHash(xpr + kHeaderSize, b.size);
      hashed_size = b.size;
    }
    if (hash != b.xbox_hash) continue;
    if (b.xbox.empty() && !b.sparse) b.xbox.assign(xpr + kHeaderSize, xpr + kHeaderSize + b.size);
    Live live{address + kHeaderSize, u16(i), PromptStyle::kXbox};
    if (g_style != PromptStyle::kXbox) Rewrite(live, g_style);
    g_pending = {address, live.button, live.style};
    return;
  }
}

// The SDK's texture load filter (patch 0022), on the GPU thread: a texture about to be loaded
// from guest memory at `texels`. One of the raw textures (the stick labels) gets the style's
// texels there before the GPU reads them, and is remembered for a switch.
void TextureAboutToLoad(const rex::gpu::TextureLoadInfo& info, u8* texels) {
  if (!g_ready.load(std::memory_order_acquire)) {
    std::lock_guard lock(g_mutex);
    Load();
  }
  if (std::none_of(g_raw_kinds.begin(), g_raw_kinds.end(), [&](const RawKind& k) {
        return k.width == info.width && k.height == info.height && k.format == info.format &&
               k.size <= info.size;
      })) {
    return;
  }
  u8 header[kHeaderSize]{};
  const u32 fields[] = {info.width, info.height, info.format, info.tiled ? 1u : 0u};
  std::memcpy(header, kRawMagic, sizeof(kRawMagic) - 1);
  std::memcpy(header + 8, fields, sizeof(fields));
  std::lock_guard lock(g_mutex);
  u32 hashed_size = 0;
  u64 hash = 0;
  for (size_t i = 0; i < g_buttons.size(); ++i) {
    Button& b = g_buttons[i];
    if (b.size > info.size || std::memcmp(header, b.header, kHeaderSize) != 0) continue;
    if (hashed_size != b.size) {
      hash = BootArtHash(texels, b.size);
      hashed_size = b.size;
    }
    // A reload after a switch (our own write invalidates the GPU's copy) finds a pad's texels.
    std::optional<PromptStyle> found;
    for (size_t s = 0; s < kStyles && !found; ++s) {
      if (hash == HashFor(b, PromptStyle(s))) found = PromptStyle(s);
    }
    if (!found) continue;
    if (*found == PromptStyle::kXbox && b.xbox.empty()) b.xbox.assign(texels, texels + b.size);
    if (*found != g_style) {
      const std::span<const u8> wanted = TexelsFor(b, g_style);
      if (wanted.size() != b.size) return;
      std::memcpy(texels, wanted.data(), b.size);
    }
    // Remembered by its guest address, as the APT textures are, for a switch to rewrite. The SDK
    // hands us its raw view of physical memory, which no write watch covers; the game sees the
    // same memory at 0xA0000000 + p (64 KB pages), 0xC0000000 + p (16 MB) and
    // 0xE0000000 + p - 0x1000 (4 KB), and only the view it allocated from is open (SDK
    // memory.cpp, kViewRanges). A write there faults into the watch, which reloads the texture.
    // g_base is known from the first APT movie, long before the rink.
    if (!g_base) return;
    const u32 p = info.address & 0x1FFFFFFFu;
    const u32 views[] = {p >= 0x1000u ? 0xE0000000u + p - 0x1000u : 0u, 0xA0000000u + p,
                         0xC0000000u + p};
    u32 address = 0;
    for (const u32 v : views) {
      if (v && Present(g_base + v, b.size)) {
        address = v;
        break;
      }
    }
    if (!address) {
      REXLOG_WARN("nhllegacy: button prompts: no guest view of the texture at physical {:08X}; "
                  "a pad switch won't reach it",
                  p);
      return;
    }
    std::erase_if(g_live, [&](const Live& l) { return l.address == address; });
    g_live.push_back({address, u16(i), g_style});
    return;
  }
}

// The XPR2 parser hook (below): it copied the texels of the XPR2 at `address` into memory of
// its own, 4 KB aligned, and returned the texture's header there, whose fetch constant (word 1,
// at +32) holds their physical address. That copy is what the GPU reads and what a switch
// rewrites.
void PromptsTextureParsed(u8* base, u32 address, u32 texture) {
  std::lock_guard lock(g_mutex);
  if (!g_pending || g_pending->address != address) return;
  Live live{0, g_pending->button, g_pending->style};
  g_pending.reset();
  if (texture == 0) return;
  live.address = REX_LOAD_U32(texture + 32) & 0xFFFFF000u;
  const Button& b = g_buttons[live.button];
  if (BootArtHash(base + live.address, b.size) != HashFor(b, live.style)) {
    REXLOG_WARN("nhllegacy: button prompts: a button's texels aren't at {:08X} (from XPR2 at "
                "{:08X}): it keeps them",
                live.address, address);
    return;
  }
  std::erase_if(g_live, [&](const Live& l) { return l.address == live.address; });
  // The game loads a button's movie again on most screens: forget the ones that are gone now and
  // then, so the list stays short between switches.
  if (g_live.size() >= kPruneAt) {
    std::erase_if(g_live, [](const Live& l) { return !StillThere(l); });
  }
  g_live.push_back(live);
  // The game may have changed style while it loaded (a pad press during a load).
  if (live.style != g_style) Rewrite(g_live.back(), g_style);
}

// The string service wrote the text of `id` into `out` (`size` bytes): the pad's word for a
// button's name instead.
void PromptWordLookedUp(u8* base, u32 out, u32 id, u32 size) {
  if (out == 0 || id == 0) return;
  const PromptStyle style = Wanted();
  if (style == PromptStyle::kXbox) return;
  for (const Word& w : kWords) {
    u32 i = 0;
    while (w.id[i] && REX_LOAD_U8(id + i) == static_cast<u8>(w.id[i])) ++i;
    if (w.id[i] != 0 || REX_LOAD_U8(id + i) != 0) continue;
    const char* text = w.text[size_t(style)];
    if (!text) return;
    const u32 n = static_cast<u32>(std::strlen(text));
    if (n >= size) return;
    for (u32 k = 0; k <= n; ++k) {
      REX_STORE_U8(out + k, static_cast<u8>(text[k]));
    }
    return;
  }
}

// UI thread: the pad used last (or, before anything is pressed, the first one connected).
void SetPadPromptStyle(PromptStyle style) {
  if (g_pad.exchange(style) != style) Apply();
}

// The style the F1 menu's own hints should use: the setting's, or the pad's with "auto".
PromptStyle CurrentPromptStyle() { return Wanted(); }

// After nhllegacy.button_prompts changes (the F1 menu).
void ApplyPromptSetting() { Apply(); }

// At launch: the texture load filter, for the prompt textures outside APT.
void InstallPromptTextures() {
#ifdef REX_GPU_HAS_TEXTURE_LOAD_FILTER
  rex::gpu::SetTextureLoadFilter(&TextureAboutToLoad);
#else
  REXLOG_INFO("nhllegacy: button prompts: the stick labels stay LS and RS, the SDK has no texture "
              "load filter (patch 0022)");
#endif
}

}  // namespace nhllegacy

// The XPR2 parser: sub_82748A20(r3, r4 = the XPR2) copies its texels into an aligned block and
// returns the texture's header (r3). APT's loader (sub_8282B500) calls it, as do other loaders;
// only a button XPR2 the loader hook just saw is followed.
REX_HOOK_RAW(sub_82748A20) {
  const u32 xpr = ctx.r4.u32;
  __imp__sub_82748A20(ctx, base);
  nhllegacy::PromptsTextureParsed(base, xpr, ctx.r3.u32);
}

// The string service's lookup: sub_8296B2A8(r3 = service, r4 = out, r5 = id, r6 = out's size,
// r7) writes the id's text into out. ION_Localization.LocalizeString (sub_826F3830) reaches it
// through the localizer (sub_829AF510), as the C++ screens do.
REX_HOOK_RAW(sub_8296B2A8) {
  const u32 out = ctx.r4.u32, id = ctx.r5.u32, size = ctx.r6.u32;
  __imp__sub_8296B2A8(ctx, base);
  nhllegacy::PromptWordLookedUp(base, out, id, size);
}
