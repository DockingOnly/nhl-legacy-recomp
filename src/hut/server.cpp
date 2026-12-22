// nhllegacy - the local HUT server: the sockets and the thread. See server.h.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "server.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <exception>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <thread>
#include <utility>

#include "blaze.h"
#include "context.h"
#include "register.h"

namespace nhllegacy::hut {

namespace {

using std::chrono::steady_clock;

constexpr int kPollMs = 50;
constexpr std::size_t kReadSize = 64 * 1024;
constexpr std::size_t kMaxConnections = 64;           // the game opens four
constexpr std::size_t kMaxHttpHeader = 64 * 1024;
constexpr std::chrono::seconds kHttpLimit{5};         // a whole HTTP exchange, the close included
constexpr std::chrono::seconds kCloseLimit{5};        // the rest of the replies, after the game's end
constexpr int kFramesARound = 16;                     // of one connection, before the others' turn

constexpr std::string_view kHttpOk =
    "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";

class Socket {
 public:
  Socket() = default;
  explicit Socket(SOCKET s) : socket_(s) {}
  ~Socket() { Close(); }
  Socket(Socket&& other) noexcept : socket_(std::exchange(other.socket_, INVALID_SOCKET)) {}
  Socket& operator=(Socket&& other) noexcept {
    if (this != &other) {
      Close();
      socket_ = std::exchange(other.socket_, INVALID_SOCKET);
    }
    return *this;
  }
  SOCKET get() const { return socket_; }
  explicit operator bool() const { return socket_ != INVALID_SOCKET; }
  void Close() {
    if (socket_ != INVALID_SOCKET) closesocket(std::exchange(socket_, INVALID_SOCKET));
  }

 private:
  SOCKET socket_ = INVALID_SOCKET;
};

// Winsock counts its users; the SDK has its own.
struct Winsock {
  Winsock() {
    WSADATA data;
    ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }
  ~Winsock() {
    if (ok) WSACleanup();
  }
  Winsock(const Winsock&) = delete;
  bool ok = false;
};

bool SetNonBlocking(SOCKET s) {
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
}

struct Listener {
  Socket socket;
  u16 port = 0;       // where it listens
  u16 game_port = 0;  // which of the game's ports it stands for; 0 is Blaze's
};

// A listener on 127.0.0.1 only: nothing outside this PC can reach it.
tdf::Expected<Socket> Listen(u16 port, u16& bound) {
  const auto fail = [&](const char* what) {
    return tdf::Expected<Socket>::Fail(
        std::format("{} 127.0.0.1:{} failed (Windows error {})", what, port, WSAGetLastError()));
  };
  Socket s(WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0,
                      WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT));
  if (!s) return fail("a socket for");
  const BOOL exclusive = TRUE;  // no other program can take the port over
  setsockopt(s.get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
             sizeof exclusive);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(s.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0) return fail("binding");
  if (listen(s.get(), SOMAXCONN) != 0) return fail("listening on");
  if (!SetNonBlocking(s.get())) return fail("setting up");
  int size = sizeof address;
  if (getsockname(s.get(), reinterpret_cast<sockaddr*>(&address), &size) != 0) return fail("reading the port of");
  bound = ntohs(address.sin_port);
  return s;
}

struct Connection {
  // What it speaks, known from its first four bytes: a request line, or a Blaze frame.
  enum class Kind { kUnknown, kBlaze, kHttp };

  Socket socket;
  u16 port = 0;
  Kind kind = Kind::kUnknown;
  std::string head;  // the bytes before the kind is known, then an HTTP request's header
  blaze::FrameReader reader;
  Session session;
  blaze::Bytes out;
  std::size_t sent = 0;  // of `out`
  bool answered = false;  // HTTP: the reply is in `out`; what else arrives is thrown away
  bool half_closed = false;  // HTTP: all of it is sent and our side is closed
  bool more = false;     // Blaze: the reader may hold another frame; the next round starts there
  bool closing = false;  // the game sends no more: drop it once all its replies are out
  steady_clock::time_point deadline = steady_clock::time_point::max();
  bool dead = false;

  std::size_t unsent() const { return out.size() - sent; }
};

}  // namespace

struct Server::State {
  // Members go in reverse order, Winsock last.
  Winsock winsock;
  ServerOptions options;
  std::vector<Listener> listeners;
  PortMap ports;
  std::shared_ptr<void> save_folder;  // held while the thread may write to it

  std::atomic<bool> stop{false};
  // Stop gave up on the thread: it logs no more. Shared with the copies of the log handed out.
  std::shared_ptr<std::atomic<bool>> abandoned = std::make_shared<std::atomic<bool>>(false);
  std::mutex mutex;
  std::condition_variable ended_cv;
  bool ended = false;  // under `mutex`
  std::thread thread;  // only Start and Stop touch it

  void Log(LogLevel level, std::string_view text) const {
    if (options.log) options.log(level, text);
  }
  void Verbose(std::string_view text) const {
    if (options.log_requests) Log(LogLevel::kInfo, text);
  }

  void Run();
  // False when Windows can't make another socket now: the listener stays ready, so wait a little.
  bool Accept(const Listener& listener, std::vector<std::unique_ptr<Connection>>& connections);
  void Read(Connection& c, Dispatcher& dispatcher);
  void Frames(Connection& c, Dispatcher& dispatcher);
  void Take(Connection& c, std::span<const u8> data, Dispatcher& dispatcher);
  void TakeHttp(Connection& c, std::string_view data);
  void Queue(Connection& c, std::span<const u8> data);
  void Write(Connection& c);
  void Drop(Connection& c, LogLevel level, std::string_view why);

  u32 next_connection = 1;
  bool said_full = false, said_accept = false;  // once each
};

void Server::State::Drop(Connection& c, LogLevel level, std::string_view why) {
  if (c.dead) return;
  c.dead = true;
  if (level != LogLevel::kInfo || options.log_requests) {
    Log(level, std::format("hut: connection {} closed: {}", c.session.connection, why));
  }
}

bool Server::State::Accept(const Listener& listener, std::vector<std::unique_ptr<Connection>>& connections) {
  for (;;) {
    sockaddr_in peer{};
    int size = sizeof peer;
    Socket s(accept(listener.socket.get(), reinterpret_cast<sockaddr*>(&peer), &size));
    if (!s) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) return true;
      if (error == WSAECONNRESET) continue;  // gone before we got to it
      if (!std::exchange(said_accept, true)) {
        Log(LogLevel::kError, std::format("hut: accept failed (Windows error {})", error));
      }
      return false;
    }
    if (peer.sin_family != AF_INET || (ntohl(peer.sin_addr.s_addr) >> 24) != 127) continue;
    if (connections.size() >= kMaxConnections) {
      if (!std::exchange(said_full, true)) {
        Log(LogLevel::kWarning, std::format("hut: {} connections already; more are refused", connections.size()));
      }
      continue;
    }
    if (!SetNonBlocking(s.get())) continue;
    SetHandleInformation(reinterpret_cast<HANDLE>(s.get()), HANDLE_FLAG_INHERIT, 0);
    const BOOL no_delay = TRUE;
    setsockopt(s.get(), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&no_delay), sizeof no_delay);
    if (options.send_buffer > 0) {
      setsockopt(s.get(), SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&options.send_buffer),
                 sizeof options.send_buffer);
    }
    auto c = std::make_unique<Connection>();
    c->socket = std::move(s);
    c->port = listener.port;
    c->session.connection = next_connection++;
    c->deadline = steady_clock::now() + options.silent_limit;
    Verbose(std::format("hut: connection {} from port {} to {}{}", c->session.connection, ntohs(peer.sin_port),
                        listener.port,
                        listener.game_port ? std::format(" (the game's {})", listener.game_port) : " (Blaze)"));
    connections.push_back(std::move(c));
  }
}

// One read a round, so a busy connection doesn't hold up the others.
void Server::State::Read(Connection& c, Dispatcher& dispatcher) {
  std::array<u8, kReadSize> buffer;
  const int n = recv(c.socket.get(), reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
  if (n > 0) return Take(c, std::span(buffer.data(), static_cast<std::size_t>(n)), dispatcher);
  if (n == 0) {
    if (c.unsent() == 0) return Drop(c, LogLevel::kInfo, "the game closed it");
    c.closing = true;  // it may still read what is on its way
    c.deadline = steady_clock::now() + kCloseLimit;
    return;
  }
  const int error = WSAGetLastError();
  if (error != WSAEWOULDBLOCK) Drop(c, LogLevel::kInfo, std::format("Windows error {}", error));
}

void Server::State::Take(Connection& c, std::span<const u8> data, Dispatcher& dispatcher) {
  if (c.kind == Connection::Kind::kUnknown) {
    c.head.append(reinterpret_cast<const char*>(data.data()), data.size());
    if (c.head.size() < 4) return;
    const std::string first = std::exchange(c.head, {});
    if (first.starts_with("GET ") || first.starts_with("POST")) {
      c.kind = Connection::Kind::kHttp;
      c.deadline = steady_clock::now() + kHttpLimit;
      return TakeHttp(c, first);
    }
    if (first.starts_with("HTTP") || (first[1] == 0x03 && first[0] >= 0x14 && first[0] <= 0x17)) {
      return Drop(c, LogLevel::kWarning, "it speaks TLS or HTTP, not Blaze");
    }
    c.kind = Connection::Kind::kBlaze;
    c.deadline = steady_clock::time_point::max();
    return Take(c, std::span(reinterpret_cast<const u8*>(first.data()), first.size()), dispatcher);
  }
  if (c.kind == Connection::Kind::kHttp) {
    return TakeHttp(c, {reinterpret_cast<const char*>(data.data()), data.size()});
  }

  c.reader.Feed(data);
  Frames(c, dispatcher);
}

void Server::State::Frames(Connection& c, Dispatcher& dispatcher) {
  c.more = false;
  for (int handled = 0; !c.dead && !stop.load(); ++handled) {
    if (handled == kFramesARound) {
      c.more = true;
      return;
    }
    const auto frame = c.reader.Next();
    if (!frame) break;
    if (options.log_requests) {
      Log(LogLevel::kInfo, std::format("hut: connection {}: {} (id {}, {} bytes)", c.session.connection,
                                       dispatcher.Describe(frame->header.component, frame->header.command),
                                       frame->header.id, frame->header.length));
    }
    for (const blaze::Bytes& bytes : dispatcher.Handle(c.session, *frame)) Queue(c, bytes);
  }
  if (c.reader.failed()) Drop(c, LogLevel::kWarning, c.reader.error());
}

// Both HTTP services get an empty 200 once the request's header is in. What follows it (a report's
// body) is read and thrown away: closing with bytes unread would reset the connection, and the
// game could lose the reply.
void Server::State::TakeHttp(Connection& c, std::string_view data) {
  if (c.answered) return;
  c.head.append(data);
  if (c.head.find("\r\n\r\n") == std::string::npos) {
    if (c.head.size() > kMaxHttpHeader) Drop(c, LogLevel::kWarning, "an HTTP header without an end");
    return;
  }
  Verbose(std::format("hut: connection {}: HTTP {}", c.session.connection, c.head.substr(0, c.head.find("\r\n"))));
  c.answered = true;
  c.head.clear();
  Queue(c, std::span(reinterpret_cast<const u8*>(kHttpOk.data()), kHttpOk.size()));
}

void Server::State::Queue(Connection& c, std::span<const u8> data) {
  if (c.dead) return;
  c.out.insert(c.out.end(), data.begin(), data.end());
  // Give the socket what it takes now, so the cap counts only what the game leaves unread.
  Write(c);
  if (!c.dead && c.unsent() > options.max_unsent) {
    Drop(c, LogLevel::kWarning, std::format("{} bytes unread by the game", c.unsent()));
  }
}

void Server::State::Write(Connection& c) {
  while (c.unsent() > 0) {
    const int size = static_cast<int>(std::min<std::size_t>(c.unsent(), 1u << 20));
    const int n = send(c.socket.get(), reinterpret_cast<const char*>(c.out.data() + c.sent), size, 0);
    if (n < 0) {
      const int error = WSAGetLastError();
      if (error != WSAEWOULDBLOCK) return Drop(c, LogLevel::kInfo, std::format("Windows error {}", error));
      break;
    }
    c.sent += static_cast<std::size_t>(n);
  }
  if (c.unsent() == 0) {
    c.out.clear();
    c.sent = 0;
    if (c.answered && !c.half_closed) {
      shutdown(c.socket.get(), SD_SEND);  // the client sees the end; Read waits for its own
      c.half_closed = true;
    }
    if (c.closing) Drop(c, LogLevel::kInfo, "the game closed it");
  } else if (c.sent >= (1u << 20)) {
    c.out.erase(c.out.begin(), c.out.begin() + static_cast<std::ptrdiff_t>(c.sent));
    c.sent = 0;
  }
}

void Server::State::Run() {
  // The save is opened, read and written here, never on the game's or the UI's thread.
  std::unique_ptr<SaveStore> save =
      options.open_save ? options.open_save()
                        : OpenSaveFolder(options.save_folder, options.log, options.notice);
  Recipe recipe;
  for (const RecipeText& r : options.recipe) {
    if (const std::string error = AddRecipeToml(recipe, r.name, r.text); !error.empty()) {
      Log(LogLevel::kWarning, std::format("hut: recipe {} ({}): {}", r.name, r.origin, error));
    }
  }
  const u64 seed = options.seed ? options.seed : (u64{std::random_device{}()} << 32 | std::random_device{}());
  HutContext ctx{*save, *options.game, std::move(recipe), options.now, options.log, std::mt19937_64(seed)};
  ctx.blaze_port = ports.blaze;
  Dispatcher dispatcher(options.log);
  options.register_handlers ? options.register_handlers(dispatcher, ctx) : RegisterAll(dispatcher, ctx);

  std::vector<std::unique_ptr<Connection>> connections;
  std::vector<WSAPOLLFD> polled;
  while (!stop.load()) {
    polled.clear();
    int wait = kPollMs;
    for (const Listener& l : listeners) polled.push_back({l.socket.get(), POLLRDNORM, 0});
    for (const auto& c : connections) {
      if (c->more) wait = 0;
      // A closing one always reports its hang-up, which would keep the loop spinning: leave it out
      // (Windows skips INVALID_SOCKET) and try its send once a round.
      const SOCKET s = c->closing ? INVALID_SOCKET : c->socket.get();
      polled.push_back({s, static_cast<SHORT>(POLLRDNORM | (c->unsent() ? POLLWRNORM : 0)), 0});
    }
    if (WSAPoll(polled.data(), static_cast<ULONG>(polled.size()), wait) == SOCKET_ERROR) {
      Log(LogLevel::kError, std::format("hut: WSAPoll failed (Windows error {}); the server stops", WSAGetLastError()));
      return;
    }
    const std::size_t known = connections.size();  // Accept adds more, not polled yet
    const auto now = steady_clock::now();
    for (std::size_t k = 0; k < known && !stop.load(); ++k) {
      Connection& c = *connections[k];
      const SHORT events = polled[listeners.size() + k].revents;
      try {
        if (c.closing || (events & POLLWRNORM)) Write(c);
        // What it already sent goes first. An error or a hang-up shows in recv, after what came
        // before it.
        if (c.more && !c.dead) Frames(c, dispatcher);
        else if (!c.dead && !c.closing && (events & (POLLRDNORM | POLLERR | POLLHUP | POLLNVAL))) Read(c, dispatcher);
      } catch (const std::exception& e) {
        Drop(c, LogLevel::kError, e.what());
      }
      if (now >= c.deadline) {
        Drop(c, LogLevel::kInfo, c.closing                                 ? "the game didn't read the rest"
                                 : c.kind == Connection::Kind::kUnknown ? "it said nothing"
                                                                        : "the HTTP exchange took too long");
      }
    }
    bool accepting = true;
    try {
      for (std::size_t k = 0; k < listeners.size(); ++k) {
        if (polled[k].revents) accepting &= Accept(listeners[k], connections);
      }
    } catch (const std::exception&) {  // no memory for one more connection
      accepting = false;
    }
    if (!accepting) std::this_thread::sleep_for(std::chrono::milliseconds(kPollMs));
    std::erase_if(connections, [](const auto& c) { return c->dead; });
  }
}

void Server::ThreadMain(std::shared_ptr<State> state) {
  SetThreadDescription(GetCurrentThread(), L"nhllegacy hut server");
  try {
    try {
      state->Run();
    } catch (const std::exception& e) {
      state->Log(LogLevel::kError, std::format("hut: the server stopped: {}", e.what()));
    }
  } catch (...) {  // nothing leaves the thread: that would end the game
  }
  state->listeners.clear();  // refuse connects from here, instead of leaving them unanswered
  {
    std::lock_guard lock(state->mutex);
    state->ended = true;
  }
  state->ended_cv.notify_all();
}

tdf::Expected<PortMap> Server::Start(ServerOptions options) {
  using Result = tdf::Expected<PortMap>;
  if (running()) return state_->ports;
  Stop();  // clears up after a thread that ended by itself
  if (!options.game) return Result::Fail("no GameInfo");
  if (!options.now) options.now = [] { return static_cast<i64>(std::time(nullptr)); };

  auto state = std::make_shared<State>();
  if (!state->winsock.ok) return Result::Fail("Winsock didn't start");
  if (options.log) {
    // Everyone gets this one: the save, the handlers and the dispatcher keep copies.
    options.log = [log = std::move(options.log), gone = state->abandoned](LogLevel level, std::string_view text) {
      if (!gone->load()) log(level, text);
    };
  }
  if (options.notice) {
    options.notice = [notice = std::move(options.notice), gone = state->abandoned](std::string_view text) {
      if (!gone->load()) notice(text);
    };
  }
  if (!options.open_save) {
    state->save_folder = HoldSaveFolder(options.save_folder, std::chrono::seconds(3));
    if (!state->save_folder) return Result::Fail(std::string(kSaveInUse));
  }
  state->options = std::move(options);
  const PortMap& wanted = state->options.ports;
  const struct {
    u16 wanted, game_port;
    u16 PortMap::*bound;
  } all[] = {{wanted.redirector, kGameRedirectorPort, &PortMap::redirector},
             {wanted.title_http, kGameTitleHttpPort, &PortMap::title_http},
             {wanted.reports, kGameReportsPort, &PortMap::reports},
             {wanted.blaze, 0, &PortMap::blaze}};
  for (const auto& one : all) {
    // A free port that is one of the game's own would send its connects to the wrong listener;
    // hold it while asking for another.
    std::vector<Socket> passed_over;
    for (;;) {
      Listener l;
      l.game_port = one.game_port;
      auto socket = Listen(one.wanted, l.port);
      if (!socket) return Result::Fail(socket.error());
      l.socket = std::move(*socket);
      if (one.wanted == 0 && PortMap{1, 1, 1, 1}.For(l.port) != 0) {
        passed_over.push_back(std::move(l.socket));
        continue;
      }
      state->ports.*one.bound = l.port;
      state->listeners.push_back(std::move(l));
      break;
    }
  }
  try {
    state->thread = std::thread(&Server::ThreadMain, state);
  } catch (const std::exception& e) {
    return Result::Fail(std::format("no thread: {}", e.what()));
  }
  state_ = std::move(state);
  return state_->ports;
}

bool Server::running() const {
  if (!state_) return false;
  std::lock_guard lock(state_->mutex);
  return !state_->ended;
}

bool Server::Stop(std::chrono::milliseconds limit) {
  if (!state_) return true;
  const std::shared_ptr<State> state = std::exchange(state_, nullptr);
  state->stop.store(true);
  bool ended;
  {
    std::unique_lock lock(state->mutex);
    ended = state->ended_cv.wait_for(lock, limit, [&] { return state->ended; });
  }
  if (ended) {
    state->thread.join();  // it has nothing left to do but return
    return true;
  }
  state->Log(LogLevel::kError, std::format("hut: the server's thread didn't stop in {} ms; left behind", limit.count()));
  state->abandoned->store(true);
  state->thread.detach();
  return false;
}

}  // namespace nhllegacy::hut
