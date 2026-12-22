// The server's sockets and thread, over real loopback connections.

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "context.h"
#include "fixtures.h"
#include "register.h"
#include "server.h"

using namespace nhllegacy::hut;
using namespace std::chrono_literals;
using std::chrono::steady_clock;

namespace {

constexpr u16 kBig = 0x7;  // a test command of Util's: a reply of SIZE bytes

// Text whose every part is its own place's, so a lost or doubled byte shows.
std::string Pattern(std::size_t size) {
  std::string s(size, 0);
  for (std::size_t k = 0; k < size; ++k) s[k] = static_cast<char>('!' + (k * 7 + k / 91) % 91);
  return s;
}

struct TestServer {
  WSADATA wsa{};
  GameInfo game;
  std::mutex mutex;
  std::vector<std::string> log;
  std::thread::id handler_thread;
  Server server;
  PortMap ports;

  TestServer() { WSAStartup(MAKEWORD(2, 2), &wsa); }
  ~TestServer() {
    server.Stop();
    WSACleanup();
  }
  ServerOptions Options() {
    ServerOptions o;
    o.game = &game;
    o.now = [] { return hut_test::kNow; };
    o.seed = 1;
    o.log = [this](LogLevel, std::string_view text) {
      std::lock_guard lock(mutex);
      log.emplace_back(text);
    };
    o.open_save = [] { return std::make_unique<MemorySaveStore>(); };
    return o;
  }
  bool Start(ServerOptions o) {
    const auto r = server.Start(std::move(o));
    CHECK_MSG(r.ok(), r.error());
    if (r) ports = *r;
    return r.ok();
  }
  bool Logged(std::string_view part) {
    std::lock_guard lock(mutex);
    for (const auto& line : log)
      if (line.find(part) != std::string::npos) return true;
    return false;
  }
};

class Client {
 public:
  explicit Client(u16 port, int receive_buffer = 0) {
    s_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const DWORD timeout = 3000;
    setsockopt(s_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
    if (receive_buffer)
      setsockopt(s_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&receive_buffer), sizeof receive_buffer);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connected = connect(s_, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0;
  }
  ~Client() { Close(); }
  Client(const Client&) = delete;
  void Close() {
    if (s_ != INVALID_SOCKET) closesocket(std::exchange(s_, INVALID_SOCKET));
  }
  bool Send(const void* data, std::size_t size) {
    return send(s_, static_cast<const char*>(data), static_cast<int>(size), 0) == static_cast<int>(size);
  }
  bool Send(const blaze::Bytes& b) { return Send(b.data(), b.size()); }
  // Up to `size` bytes: > 0, 0 for the end, < 0 for an error or 3 s of silence.
  int Receive(char* data, int size) { return recv(s_, data, size, 0); }
  std::optional<blaze::Frame> Next() {
    char buffer[65536];
    for (;;) {
      if (auto frame = reader_.Next()) return frame;
      const int n = Receive(buffer, sizeof buffer);
      if (n <= 0) return std::nullopt;
      reader_.Feed({reinterpret_cast<const u8*>(buffer), static_cast<std::size_t>(n)});
    }
  }
  // Reads and drops everything; true when the server closed the connection (cleanly or not).
  bool ReadToEnd(std::string* text = nullptr) {
    char buffer[65536];
    int n;
    while ((n = Receive(buffer, sizeof buffer)) > 0)
      if (text) text->append(buffer, static_cast<std::size_t>(n));
    return n == 0 || WSAGetLastError() == WSAECONNRESET || WSAGetLastError() == WSAECONNABORTED;
  }
  // The end of what this side sends, or a reset.
  void SendEnd() { shutdown(s_, SD_SEND); }
  void Reset() {
    const linger now{1, 0};
    setsockopt(s_, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&now), sizeof now);
    Close();
  }
  bool connected = false;

 private:
  SOCKET s_ = INVALID_SOCKET;
  blaze::FrameReader reader_{16u << 20};
};

blaze::Bytes Request(u16 component, u16 command, u16 id, const Fields& fields = {}) {
  blaze::Header h;
  h.component = component;
  h.command = command;
  h.id = id;
  return blaze::EncodeFrame(h, tdf::Encode(fields));
}

// Util 7: a reply with SIZE bytes of text. Util 1: how long to sleep (MS) before the reply.
void TestHandlers(Dispatcher& d, HutContext&) {
  d.Add(blaze::kUtil, kBig, "big", [](Session&, const Fields& r) -> Reply {
    return Fields{tdf::S("DATA", Pattern(static_cast<std::size_t>(tdf::Int(r, "SIZE"))))};
  });
  d.Add(blaze::kUtil, 0x1, "slow", [](Session&, const Fields& r) -> Reply {
    std::this_thread::sleep_for(std::chrono::milliseconds(tdf::Int(r, "MS")));
    if (tdf::Int(r, "FAIL")) throw std::runtime_error("told to");  // the dispatcher logs it
    return Fields{};
  });
}

long long Ms(steady_clock::time_point from) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(steady_clock::now() - from).count();
}

}  // namespace

TEST(server_ports_and_the_real_handlers) {
  TestServer t;
  if (!t.Start(t.Options())) return;
  const std::set<u16> all{t.ports.redirector, t.ports.title_http, t.ports.reports, t.ports.blaze};
  CHECK_EQ(all.size(), std::size_t{4});
  CHECK(!all.contains(0));
  CHECK_EQ(t.ports.For(42124), t.ports.redirector);
  CHECK_EQ(t.ports.For(5077), t.ports.title_http);
  CHECK_EQ(t.ports.For(8008), t.ports.reports);
  CHECK_EQ(t.ports.For(80), u16{0});
  for (const u16 port : all) CHECK_EQ(t.ports.For(port), u16{0});

  // The redirector names the port Blaze really has, and a login there works.
  Client redirector(t.ports.redirector);
  redirector.Send(Request(blaze::kRedirector, 0x1, 1));
  const auto where = redirector.Next();
  CHECK(where.has_value());
  if (!where) return;
  const auto fields = tdf::Decode(where->body);
  const auto* u = tdf::Find(*fields, "ADDR")->value.Get<tdf::UnionValue>();
  const u16 blaze_port = static_cast<u16>(tdf::Int(*u->inner[0].value.Get<Fields>(), "PORT"));
  CHECK_EQ(blaze_port, t.ports.blaze);

  Client blaze(blaze_port);
  blaze.Send(Request(blaze::kAuthentication, 0xAA, 2, {tdf::S("GTAG", "One"), tdf::I("XUID", 1)}));
  std::vector<int> types;
  for (int k = 0; k < 5; ++k)
    if (const auto f = blaze.Next()) types.push_back(f->header.type);
  CHECK(types == (std::vector<int>{blaze::kReply, blaze::kNotify, blaze::kNotify, blaze::kNotify, blaze::kNotify}));
}

TEST(server_split_and_joined_frames) {
  TestServer t;
  ServerOptions o = t.Options();
  o.register_handlers = TestHandlers;
  if (!t.Start(std::move(o))) return;
  Client c(t.ports.blaze);
  // One byte at a time, the kind of connection included.
  for (const u8 b : Request(blaze::kUtil, kBig, 1, {tdf::I("SIZE", 5)})) {
    c.Send(&b, 1);
    std::this_thread::sleep_for(1ms);
  }
  auto f = c.Next();
  CHECK(f && f->header.id == 1);
  // Three in one piece, and half of a fourth.
  blaze::Bytes joined;
  for (u16 id = 2; id <= 5; ++id) {
    const auto one = Request(blaze::kUtil, kBig, id, {tdf::I("SIZE", id)});
    joined.insert(joined.end(), one.begin(), one.end());
  }
  c.Send(joined.data(), joined.size() - 6);
  for (int id = 2; id <= 4; ++id) {
    f = c.Next();
    CHECK(f && f->header.id == id);
  }
  c.Send(joined.data() + joined.size() - 6, 6);
  f = c.Next();
  CHECK(f && f->header.id == 5);
  // A reply over 64 KB, in the extended frame.
  c.Send(Request(blaze::kUtil, kBig, 6, {tdf::I("SIZE", 300000)}));
  f = c.Next();
  CHECK(f && f->body.size() > 300000);
}

TEST(server_connections_have_their_own_sessions) {
  TestServer t;
  if (!t.Start(t.Options())) return;
  Client a(t.ports.blaze), b(t.ports.blaze);
  const auto login = [](Client& c, i64 xuid) {
    c.Send(Request(blaze::kAuthentication, 0xAA, 1, {tdf::S("GTAG", "P"), tdf::I("XUID", xuid)}));
    for (int k = 0; k < 5; ++k) CHECK(c.Next().has_value());
  };
  const auto set = [](Client& c, const char* data) {
    c.Send(Request(blaze::kUtil, 0xB, 2, {tdf::S("DATA", data), tdf::S("KEY", "k")}));
    CHECK(c.Next().has_value());
  };
  const auto get = [](Client& c) {
    c.Send(Request(blaze::kUtil, 0xA, 3, {tdf::S("KEY", "k")}));
    const auto f = c.Next();
    return f ? tdf::Str(*tdf::Decode(f->body), "DATA") : std::string("?");
  };
  login(a, 1);
  login(b, 2);
  set(a, "of a");
  set(b, "of b");
  CHECK_EQ(get(a), std::string("of a"));
  CHECK_EQ(get(b), std::string("of b"));
  a.Close();  // the other one stays
  CHECK_EQ(get(b), std::string("of b"));
}

TEST(server_drops_a_reader_over_the_cap_only) {
  TestServer t;
  ServerOptions o = t.Options();
  o.register_handlers = TestHandlers;
  o.max_unsent = 1u << 20;
  o.send_buffer = 4096;
  if (!t.Start(std::move(o))) return;
  Client slow(t.ports.blaze, 4096), other(t.ports.blaze);
  // Under the cap: kept, and all of it arrives once it is read.
  for (u16 id = 1; id <= 3; ++id) slow.Send(Request(blaze::kUtil, kBig, id, {tdf::I("SIZE", 200000)}));
  std::this_thread::sleep_for(200ms);
  CHECK(!t.Logged("unread"));
  for (int id = 1; id <= 3; ++id) {
    const auto f = slow.Next();
    CHECK(f && f->header.id == id && f->body.size() > 200000);
  }
  // Over it: dropped, and nobody else.
  for (u16 id = 4; id <= 20; ++id) slow.Send(Request(blaze::kUtil, kBig, id, {tdf::I("SIZE", 200000)}));
  for (int k = 0; k < 100 && !t.Logged("unread"); ++k) std::this_thread::sleep_for(20ms);
  CHECK(t.Logged("unread by the game"));
  other.Send(Request(blaze::kUtil, kBig, 1, {tdf::I("SIZE", 5)}));
  CHECK(other.Next().has_value());
  CHECK(slow.ReadToEnd());
}

TEST(server_answers_http_and_closes) {
  TestServer t;
  if (!t.Start(t.Options())) return;
  const std::string expected = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
  Client get(t.ports.title_http);
  const std::string request = "GET /?MessageId=100&Platform=5 HTTP/1.1\r\nHost: 127.0.0.1:5077\r\n\r\n";
  get.Send(request.data(), 10);
  std::this_thread::sleep_for(20ms);
  get.Send(request.data() + 10, request.size() - 10);
  std::string reply;
  CHECK(get.ReadToEnd(&reply));
  CHECK_EQ(reply, expected);

  // A body that arrives after the reply doesn't turn the close into a reset.
  Client post(t.ports.reports);
  const std::string head = "POST /bugsentry/session/ HTTP/1.1\r\nContent-Length: 200000\r\n\r\n";
  const std::string body(200000, 'b');
  post.Send(head.data(), head.size());
  std::this_thread::sleep_for(100ms);
  CHECK(post.Send(body.data(), body.size()));
  reply.clear();
  char buffer[256];
  int n;
  while ((n = post.Receive(buffer, sizeof buffer)) > 0) reply.append(buffer, static_cast<std::size_t>(n));
  CHECK_EQ(n, 0);
  CHECK_EQ(reply, expected);
}

TEST(server_drops_what_is_not_blaze) {
  TestServer t;
  if (!t.Start(t.Options())) return;
  Client good(t.ports.blaze), tls(t.ports.blaze), big(t.ports.blaze);
  const u8 hello[] = {0x16, 0x03, 0x01, 0x00, 0x50, 0x01};
  tls.Send(hello, sizeof hello);
  CHECK(tls.ReadToEnd());
  // A frame that claims 16 MiB.
  const u8 huge[] = {0, 0, 0, 9, 0, 2, 0, 0, 0, 0x10, 0, 1, 1, 0};
  big.Send(huge, sizeof huge);
  CHECK(big.ReadToEnd());
  good.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(good.Next().has_value());
}

TEST(server_stops_while_connected) {
  TestServer t;
  if (!t.Start(t.Options())) return;
  Client idle(t.ports.blaze), half(t.ports.blaze), http(t.ports.title_http);
  half.Send("\0\6\0", 3);
  std::this_thread::sleep_for(50ms);
  const auto from = steady_clock::now();
  CHECK(t.server.Stop());
  const long long ms = Ms(from);
  CHECK_MSG(ms < 200, "Stop took " + std::to_string(ms) + " ms");
  CHECK(!t.server.running());
  CHECK(idle.ReadToEnd());
  CHECK(half.ReadToEnd());
  CHECK(!Client(t.ports.blaze).connected);
  CHECK(t.server.Stop());  // again: nothing to do
}

TEST(server_starts_once_and_again_after_a_stop) {
  TestServer t;
  std::atomic<int> opened{0};
  ServerOptions o = t.Options();
  o.open_save = [&] {
    ++opened;
    return std::make_unique<MemorySaveStore>();
  };
  if (!t.Start(o)) return;
  const PortMap first = t.ports;
  if (!t.Start(o)) return;
  CHECK_EQ(t.ports.blaze, first.blaze);
  CHECK_EQ(t.ports.redirector, first.redirector);
  Client c(first.blaze);
  c.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(c.Next().has_value());
  CHECK_EQ(opened.load(), 1);
  c.Close();
  t.server.Stop();
  if (!t.Start(o)) return;
  Client again(t.ports.blaze);
  again.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(again.Next().has_value());
  CHECK_EQ(opened.load(), 2);
}

TEST(server_one_per_save_folder) {
  const auto folder = std::filesystem::temp_directory_path() /
                      ("nhllegacy-hut-server-" + std::to_string(GetCurrentProcessId()));
  {
    TestServer t, other;
    ServerOptions o = t.Options();
    o.open_save = nullptr;
    o.save_folder = folder;
    if (!other.Start(o)) return;
    const auto second = t.server.Start(o);
    CHECK(!second.ok());
    CHECK_EQ(second.error(), std::string(kSaveInUse));
    other.server.Stop();
    CHECK(t.Start(o));
  }
  std::filesystem::remove_all(folder);
}

TEST(server_port_taken) {
  TestServer t, other;
  if (!other.Start(other.Options())) return;
  ServerOptions o = t.Options();
  o.ports.blaze = other.ports.redirector;
  const auto r = t.server.Start(std::move(o));
  CHECK(!r.ok());
  CHECK_MSG(r.error().find(std::to_string(other.ports.redirector)) != std::string::npos, r.error());
  CHECK(!t.server.running());
  // The one that has it is not disturbed, and this one can still start on free ports.
  Client c(other.ports.redirector);
  c.Send(Request(blaze::kRedirector, 0x1, 1));
  CHECK(c.Next().has_value());
  CHECK(t.Start(t.Options()));
}

TEST(server_stop_gives_up_on_a_stuck_handler) {
  std::atomic<bool> closed{false};
  struct Store : MemorySaveStore {
    explicit Store(std::atomic<bool>& c) : closed(c) {}
    ~Store() override { closed = true; }
    std::atomic<bool>& closed;
  };
  TestServer t;
  ServerOptions o = t.Options();
  o.register_handlers = TestHandlers;
  o.open_save = [&] { return std::make_unique<Store>(closed); };
  if (!t.Start(std::move(o))) return;
  Client c(t.ports.blaze);
  c.Send(Request(blaze::kUtil, 0x1, 1, {tdf::I("MS", 600), tdf::I("FAIL", 1)}));
  std::this_thread::sleep_for(100ms);
  const auto from = steady_clock::now();
  CHECK(!t.server.Stop(100ms));
  CHECK(Ms(from) < 400);
  CHECK(t.Logged("left behind"));
  std::size_t lines;
  {
    std::lock_guard lock(t.mutex);
    lines = t.log.size();
  }
  // The thread ends by itself, with what it uses still there, and logs no more.
  for (int k = 0; k < 100 && !closed; ++k) std::this_thread::sleep_for(20ms);
  CHECK(closed.load());
  std::this_thread::sleep_for(50ms);
  std::lock_guard lock(t.mutex);
  CHECK_EQ(t.log.size(), lines);
}

TEST(server_sends_a_long_reply_whole_to_a_slow_reader) {
  // Also when the reader has already closed its own side.
  for (const bool half_closed : {false, true}) {
    TestServer t;
    ServerOptions o = t.Options();
    o.register_handlers = TestHandlers;
    o.send_buffer = 4096;
    if (!t.Start(std::move(o))) return;
    Client c(t.ports.blaze, 4096);
    for (u16 id = 1; id <= 2; ++id) c.Send(Request(blaze::kUtil, kBig, id, {tdf::I("SIZE", 3000000 + id)}));
    if (half_closed) c.SendEnd();
    std::this_thread::sleep_for(200ms);
    for (int id = 1; id <= 2; ++id) {
      const auto f = c.Next();
      CHECK(f && f->header.id == id);
      if (f) CHECK(tdf::Str(*tdf::Decode(f->body), "DATA") == Pattern(static_cast<std::size_t>(3000000 + id)));
    }
    if (half_closed) CHECK(c.ReadToEnd());
  }
}

TEST(server_starts_again_when_its_thread_ended) {
  TestServer t;
  ServerOptions o = t.Options();
  o.open_save = []() -> std::unique_ptr<SaveStore> { throw std::runtime_error("no save"); };
  if (!t.Start(std::move(o))) return;
  for (int k = 0; k < 100 && t.server.running(); ++k) std::this_thread::sleep_for(10ms);
  CHECK(!t.server.running());
  CHECK(t.Logged("no save"));
  CHECK(!Client(t.ports.blaze).connected);
  if (!t.Start(t.Options())) return;
  CHECK(t.server.running());
  Client c(t.ports.blaze);
  c.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(c.Next().has_value());
}

TEST(server_outlives_a_reset_client) {
  TestServer t;
  ServerOptions o = t.Options();
  o.log_requests = true;  // the closes too
  if (!t.Start(std::move(o))) return;
  Client gone(t.ports.blaze), other(t.ports.blaze);
  gone.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(gone.Next().has_value());
  gone.Reset();
  std::this_thread::sleep_for(50ms);
  CHECK(t.Logged("10054"));  // dropped, not polled again and again
  other.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(other.Next().has_value());
}

TEST(server_shares_its_time_and_stops_with_requests_waiting) {
  TestServer t;
  ServerOptions o = t.Options();
  o.register_handlers = TestHandlers;
  if (!t.Start(std::move(o))) return;
  Client busy(t.ports.blaze), other(t.ports.blaze);
  blaze::Bytes many;
  for (u16 id = 1; id <= 200; ++id) {
    const auto one = Request(blaze::kUtil, 0x1, id, {tdf::I("MS", 10)});
    many.insert(many.end(), one.begin(), one.end());
  }
  busy.Send(many);
  std::this_thread::sleep_for(20ms);
  auto from = steady_clock::now();
  other.Send(Request(blaze::kUtil, kBig, 1, {tdf::I("SIZE", 5)}));
  CHECK(other.Next().has_value());
  CHECK_MSG(Ms(from) < 1000, "the other connection waited " + std::to_string(Ms(from)) + " ms");
  // Frames held over from a round are answered without new bytes.
  // The 33rd is the first of the third round.
  for (int id = 1; id <= 33; ++id) {
    const auto f = busy.Next();
    CHECK(f && f->header.id == id);
  }
  from = steady_clock::now();
  CHECK(t.server.Stop());
  // The other 15 of the round would take 150 ms or more.
  CHECK_MSG(Ms(from) < 100, "Stop took " + std::to_string(Ms(from)) + " ms");
}

TEST(server_drops_a_connection_that_says_nothing) {
  TestServer t;
  ServerOptions o = t.Options();
  o.silent_limit = 200ms;
  if (!t.Start(std::move(o))) return;
  Client silent(t.ports.blaze), good(t.ports.blaze);
  good.Send(Request(blaze::kUtil, 0x2, 1));
  CHECK(good.Next().has_value());
  CHECK(silent.ReadToEnd());
  std::this_thread::sleep_for(200ms);
  good.Send(Request(blaze::kUtil, 0x2, 2));  // a Blaze connection may be quiet
  CHECK(good.Next().has_value());
}
