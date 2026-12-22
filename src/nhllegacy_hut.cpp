// nhllegacy - ReXGlue Recompiled Project
//
// The glue between the local HUT server (src/hut, plain C++) and the game: settings, the log, the
// recipe, and start and stop. The design is docs/hut/inside-design.md.
//
// The server's thread never waits on the game, the UI or the SDK, and never reads guest memory.
// Keep it so: what it needs from here is handed over in ServerOptions, before it starts, or
// published in GameInfo by a hook.

#include "nhllegacy_hut.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <dock/rex13/dock_toasts.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>

#include "hut/roster.h"
#include "hut/server.h"
#include "nhllegacy_settings.h"

namespace nhllegacy {

namespace {

namespace fs = std::filesystem;

constexpr u32 kLoopback = 0x7F000001;
constexpr std::string_view kRecipePrefix = "NHLLEGACY_HUT_";

// Written by StartHutServer while no guest thread runs, then only read.
hut::PortMap g_ports;

// Never destroyed: a thread that Stop gave up on may still use what it was given.
hut::Server& Server() {
  static hut::Server* const server = new hut::Server;
  return *server;
}

// "a.b.c.d" as a host-order address.
std::optional<u32> ParseIp(std::string_view text) {
  u32 value = 0;
  const char* p = text.data();
  const char* const end = p + text.size();
  for (int part = 0; part < 4; ++part) {
    if (part && (p == end || *p++ != '.')) return std::nullopt;
    u32 octet = 0;
    const auto [next, ec] = std::from_chars(p, end, octet);
    if (ec != std::errc() || octet > 255) return std::nullopt;
    value = (value << 8) | octet;
    p = next;
  }
  return p == end ? std::optional(value) : std::nullopt;
}

struct HutServerSetting {
  bool internal = true;
  u32 ip = kLoopback;
};

const HutServerSetting& ServerSetting() {
  static const HutServerSetting setting = [] {
    const std::string text = GetSettings().hut_server.Get();
    if (text == "internal") return HutServerSetting{};
    if (const auto ip = ParseIp(text)) return HutServerSetting{false, *ip};
    REXLOG_WARN("hut: hut_server '{}' is neither 'internal' nor an IPv4 address; using the "
                "server inside the game", text);
    return HutServerSetting{};
  }();
  return setting;
}

std::string PathText(const fs::path& path) {
  const std::u8string text = path.generic_u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

std::string Lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// The recipe files built into the exe (assets/hut/recipe), then the player's own in `folder`,
// which go over them.
std::vector<hut::RecipeText> ReadRecipe(const fs::path& folder) {
  std::vector<hut::RecipeText> recipe;
  EnumResourceNamesA(
      nullptr, MAKEINTRESOURCEA(10),  // RT_RCDATA
      [](HMODULE, LPCSTR, LPSTR name, LONG_PTR out) -> BOOL {
        if (IS_INTRESOURCE(name) || !std::string_view(name).starts_with(kRecipePrefix)) return TRUE;
        const HRSRC found = FindResourceA(nullptr, name, MAKEINTRESOURCEA(10));
        const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
        const void* data = loaded ? LockResource(loaded) : nullptr;
        if (!data) return TRUE;
        reinterpret_cast<std::vector<hut::RecipeText>*>(out)->push_back(
            {.name = Lower(std::string_view(name).substr(kRecipePrefix.size())),
             .text = std::string(static_cast<const char*>(data), SizeofResource(nullptr, found)),
             .origin = "built in"});
        return TRUE;
      },
      reinterpret_cast<LONG_PTR>(&recipe));
  const size_t built_in = recipe.size();

  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    const fs::path& path = it->path();
    if (Lower(PathText(path.extension())) != ".toml") continue;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
      REXLOG_WARN("hut: can't read {}", PathText(path));
      continue;
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    recipe.push_back({Lower(PathText(path.stem())), std::move(text), PathText(path)});
  }
  std::string own;
  for (size_t k = built_in; k < recipe.size(); ++k) own += " " + recipe[k].name;
  REXLOG_INFO("hut: {} recipe files built in, {} of the player's{}{}", built_in,
              recipe.size() - built_in, own.empty() ? "" : ":", own);
  return recipe;
}

void LogLine(hut::LogLevel level, std::string_view text) {
  switch (level) {
    case hut::LogLevel::kInfo: REXLOG_INFO("{}", text); break;
    case hut::LogLevel::kWarning: REXLOG_WARN("{}", text); break;
    case hut::LogLevel::kError: REXLOG_ERROR("{}", text); break;
  }
}

void Notice(std::string_view text) {
  dock::rex13::ShowNotice({.caption = "Hockey Ultimate Team", .text = std::string(text)});
}

double MsSince(std::chrono::steady_clock::time_point from) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
}

}  // namespace

bool HutOn() {
  static const bool on = GetSettings().hut.Get();
  return on;
}

u32 HutServerIp() { return ServerSetting().ip; }

u16 HutPort(u16 game_port) { return g_ports.For(game_port); }

hut::GameInfo& HutGameInfo() {
  static hut::GameInfo* const info = new hut::GameInfo;
  return *info;
}

void PublishHutRoster(const u8* guest_base, const std::string& version) {
  if (version.empty()) {
    REXLOG_WARN("hut: the roster check made no version string; the roster isn't read");
    return;
  }
  HutGameInfo().SetRosterVersion(version);
  const auto from = std::chrono::steady_clock::now();
  std::string why;
  if (hut::PublishRoster(guest_base, version, HutGameInfo(), why)) {
    REXLOG_INFO("hut: roster '{}' published in {:.1f} ms", version, MsSince(from));
  } else {
    REXLOG_WARN("hut: roster '{}' not read: {}", version, why);
  }
}

void StartHutServer() {
  if (!HutOn()) return;
  ResetLiveSignIn();
  if (!ServerSetting().internal) {
    REXLOG_INFO("hut: on, with the server at {} (hut_server), on the game's own ports",
                GetSettings().hut_server.Get());
    return;
  }
  if (Server().running()) return;
  const fs::path folder = REX_PATHS().user_root.Get() / "hut";
  hut::ServerOptions options;
  options.game = &HutGameInfo();
  options.save_folder = folder;
  options.recipe = ReadRecipe(folder / "recipe");
  options.log = LogLine;
  options.notice = Notice;
  options.log_requests = GetSettings().net_log.Get();
  g_ports = {};
  const auto ports = Server().Start(std::move(options));
  if (!ports) {
    // The game's connects are refused, and it says itself that EA's servers can't be reached.
    REXLOG_ERROR("hut: the server didn't start: {}", ports.error());
    Notice(ports.error() == hut::kSaveInUse
               ? "Another copy of the game is using your Ultimate Team. Close it, then start this one again."
               : "HUT isn't available this session: its server didn't start.");
    return;
  }
  g_ports = *ports;
  REXLOG_INFO("hut: server on 127.0.0.1: redirector {} -> {}, title {} -> {}, reports {} -> {}, "
              "Blaze {}; saves in {}",
              hut::kGameRedirectorPort, ports->redirector, hut::kGameTitleHttpPort,
              ports->title_http, hut::kGameReportsPort, ports->reports, ports->blaze,
              PathText(folder));
}

void StopHutServer() {
  const bool was_running = Server().running();
  const auto from = std::chrono::steady_clock::now();
  if (Server().Stop() && was_running) REXLOG_INFO("hut: server stopped in {:.0f} ms", MsSince(from));
}

}  // namespace nhllegacy
