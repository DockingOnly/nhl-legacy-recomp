// nhllegacy - the local HUT server: the sockets and the thread (docs/hut/inside-design.md).
//
// One host thread listens on 127.0.0.1 and answers the game: the redirector, Blaze and the two
// small HTTP services it calls. Everything the server owns (sockets, sessions, handlers, the save)
// lives on that thread. It never waits on the game, the UI or the SDK, and never reads guest memory;
// what it needs from the game comes through GameInfo.
//
// Plain C++23 and no SDK headers; server.cpp is the only file that uses Winsock.

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "common.h"
#include "dispatch.h"
#include "game_info.h"
#include "save.h"

namespace nhllegacy::hut {

struct HutContext;

// The ports the game connects to on its own. Blaze's port is whatever the redirector names.
inline constexpr u16 kGameRedirectorPort = 42124;
inline constexpr u16 kGameTitleHttpPort = 5077;  // digaprod: GET /?MessageId=100
inline constexpr u16 kGameReportsPort = 8008;    // the bug reporter: POST /bugsentry/session/

// Where the server listens.
struct PortMap {
  u16 redirector = 0, title_http = 0, reports = 0, blaze = 0;

  // The server's port for one of the game's own, or 0 for any other port.
  u16 For(u16 game_port) const {
    switch (game_port) {
      case kGameRedirectorPort: return redirector;
      case kGameTitleHttpPort: return title_http;
      case kGameReportsPort: return reports;
    }
    return 0;
  }
};

// One recipe file's text. Later files go over earlier ones of the same name.
struct RecipeText {
  std::string name;    // "store" for store.toml
  std::string text;
  std::string origin;  // for the log: "built in", or the file's path
};

struct ServerOptions {
  // What the hooks publish. Must outlive the server, and its thread if Stop gave up on it.
  GameInfo* game = nullptr;
  PortMap ports;  // 0: any free port
  std::filesystem::path save_folder;
  std::vector<RecipeText> recipe;
  Clock now;     // empty: the PC's clock
  // Called on the server's thread, and on the caller's in Start and Stop. Must outlive the thread
  // too; nothing is logged after Stop gave up on it, but for a line being written just then.
  LogFn log;
  NoticeFn notice;  // the same goes for it
  u64 seed = 0;  // 0: a random one
  bool log_requests = false;  // a line for every connection, request and reply

  // For tests.
  std::function<std::unique_ptr<SaveStore>()> open_save;  // instead of OpenSaveFolder(save_folder)
  std::function<void(Dispatcher&, HutContext&)> register_handlers;  // instead of RegisterAll
  std::size_t max_unsent = 8u << 20;  // a connection with more waiting to be sent is dropped
  int send_buffer = 0;  // SO_SNDBUF of a connection; 0: Windows' choice
  std::chrono::milliseconds silent_limit{60000};  // a connection that never says what it is
};

// Start's error when another copy of the game has the save folder.
inline constexpr std::string_view kSaveInUse = "another copy of the game is using the save";

class Server {
 public:
  Server() = default;
  ~Server() { Stop(); }
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  // Binds and listens on the calling thread, then starts the server's thread, so a connect made
  // right after this returns is answered. Running already: does nothing and returns the ports it
  // has. A server whose thread ended by itself (the log says why) starts again. An error (a port
  // is taken, no thread) leaves nothing running. Start and Stop are for one thread, the UI's in
  // the game.
  tdf::Expected<PortMap> Start(ServerOptions options);

  // Stops the thread and closes every socket. Takes one poll period (50 ms) and the request in
  // hand; after `limit` it gives up waiting, logs it, and leaves the thread to finish by itself.
  // Returns whether the thread ended. Does nothing when not running.
  bool Stop(std::chrono::milliseconds limit = std::chrono::milliseconds(3000));

  // Its thread is there to answer.
  bool running() const;

 private:
  struct State;  // shared with the thread, so it outlives this object if Stop gave up
  static void ThreadMain(std::shared_ptr<State> state);

  std::shared_ptr<State> state_;
};

}  // namespace nhllegacy::hut
