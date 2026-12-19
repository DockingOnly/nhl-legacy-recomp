// nhllegacy - frame timing (--nhllegacy.frame_log, --nhllegacy.frame_csv).
//
// Three clocks decide how smooth the game looks:
//   - the game's frames: its blocking D3D swap (sub_827F0F38), once per frame it finishes;
//   - the guest vblank: the interrupt the SDK raises (sub_827F0C58 counts it), which the game
//     paces its swaps on (each swap waits for a later vblank);
//   - the host presents: IDXGISwapChain::Present, what reaches the screen.
// This file timestamps all three. Every 5 s it logs their rates and spreads, how many presents
// each game frame got, and how evenly new game frames reached the screen. With frame_csv it also
// writes every event to a CSV file.
//
// It also times input to screen (M4, 2026-12-15) for each frame that reaches the screen: the
// game's first pad read after a swap (XamInputGetState), its swap, the swap callback (run when the
// command processor reaches that swap: before it, the frame waits in the ring buffer), the present
// that shows it and the refresh it went out on. Not counted: the pad's own polling and the
// display's processing.
//
// Presents are seen by patching the IDXGISwapChain vtable in dxgi.dll (Present and Present1),
// found from a throwaway D3D12 swap chain on a hidden window. Every swap chain in the process
// shares that vtable, so the SDK's is seen too. The recorder is diagnostic only, off by default;
// the hook is also how refresh_rate=auto (nhllegacy_display.cpp) sees frames reach the screen.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <tlhelp32.h>
#include <dbghelp.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>

#include "nhllegacy_settings.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dbghelp.lib")

namespace nhllegacy {

bool DisplayProbing();  // nhllegacy_display.cpp
void VblankLockOnPresent(int64_t qpc);  // nhllegacy_vblank.cpp
void DisplayOnShown(int64_t qpc, u32 refresh, u32 present_count);

namespace {

enum class Ev : u8 { kSwap, kVblank, kPresent, kDisplay, kGpuWait, kCut, kInput, kSwapDone };

struct Event {
  int64_t qpc;
  Ev type;
  u32 a;  // present: sync interval; swap: guest vblank count; display: the refresh it showed on
  u32 b;  // present: flags
  int64_t dur;  // present: QPC ticks spent inside Present
  u32 c = 0;    // present: the swap chain's present count for it
};
// cut: a = why (1 turn, 2 move, 3 lens, 4 not finite or not rigid), b = 1 when the camera steps
// at the logic rate (cutscenes), 0 when it changes every drawn frame (live play).
// input: the first pad read after a swap. swapdone: the swap callback of a blocking swap.

std::atomic<bool> g_on{false};
int64_t g_qpf = 1;
std::mutex g_mutex;
std::vector<Event> g_events;
std::atomic<u32> g_vblanks{0};
std::atomic<int64_t> g_ring_wait{0};  // QPC ticks the render thread spent waiting for ring space
std::atomic<u32> g_ring_waits{0};
std::atomic<bool> g_input_seen{false};  // a pad read since the last swap
// For the present stall watcher: the last real present, the thread that made it, game swaps.
std::atomic<int64_t> g_last_present{0};
std::atomic<DWORD> g_present_thread{0};
std::atomic<u32> g_swap_count{0};
std::atomic<int64_t> g_last_swap{0};

int64_t Now() {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}

double Ms(int64_t ticks) { return ticks * 1000.0 / static_cast<double>(g_qpf); }

void Push(const Event& e) {
  std::lock_guard lock(g_mutex);
  g_events.push_back(e);
}

// --- DXGI Present hook ------------------------------------------------------------------------

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT,
                                               const DXGI_PRESENT_PARAMETERS*);
PresentFn g_present = nullptr;
Present1Fn g_present1 = nullptr;

// After each present: the swap chain's description once, then the frame statistics, which name
// the last present that reached the screen, the refresh it went out on and that refresh's time.
std::atomic<IDXGISwapChain*> g_described{nullptr};
UINT g_last_present_count = 0;

// Refreshes between consecutive presents reaching the screen, for the vblank lock: on a fixed
// 120 Hz display a 60 fps frame stays up 2 refreshes; with VRR (G-Sync, FreeSync) the display
// refreshes when each frame arrives, so 1. Counted over the last 120 consecutive pairs.
std::atomic<u32> g_one_refresh{0}, g_pairs{0};
UINT g_vrr_last_count = 0, g_vrr_last_refresh = 0;

void CountRefreshesPerFrame(IDXGISwapChain* self) {
  DXGI_FRAME_STATISTICS st = {};
  if (FAILED(self->GetFrameStatistics(&st)) || st.PresentCount == g_vrr_last_count) return;
  if (st.PresentCount == g_vrr_last_count + 1 && st.PresentRefreshCount > g_vrr_last_refresh) {
    if (g_pairs.load(std::memory_order_relaxed) >= 120) {
      g_pairs.store(0, std::memory_order_relaxed);
      g_one_refresh.store(0, std::memory_order_relaxed);
    }
    g_pairs.fetch_add(1, std::memory_order_relaxed);
    if (st.PresentRefreshCount - g_vrr_last_refresh == 1) {
      g_one_refresh.fetch_add(1, std::memory_order_relaxed);
    }
  }
  g_vrr_last_count = st.PresentCount;
  g_vrr_last_refresh = st.PresentRefreshCount;
}

void AfterPresent(IDXGISwapChain* self, UINT sync, UINT flags, int64_t t0) {
  if (!(flags & DXGI_PRESENT_TEST)) {
    VblankLockOnPresent(t0);
    CountRefreshesPerFrame(self);
  }
  const bool probe = DisplayProbing();
  if ((!g_on && !probe) || (flags & DXGI_PRESENT_TEST)) return;
  if (g_on) {
    UINT count = 0;
    self->GetLastPresentCount(&count);
    const int64_t done = Now();
    Push({t0, Ev::kPresent, sync, flags, done - t0, count});
    g_present_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    g_last_present.store(done, std::memory_order_release);
  }
  if (g_on && g_described.exchange(self) != self) {
    DXGI_SWAP_CHAIN_DESC d = {};
    self->GetDesc(&d);
    BOOL fullscreen = FALSE;
    self->GetFullscreenState(&fullscreen, nullptr);
    UINT latency = 0;
    IDXGISwapChain2* chain2 = nullptr;
    if (SUCCEEDED(self->QueryInterface(IID_PPV_ARGS(&chain2)))) {
      chain2->GetMaximumFrameLatency(&latency);
      chain2->Release();
    }
    REXLOG_INFO("nhllegacy: frames: swap chain {}x{}, {} buffers, swap effect {}, flags {:X}{}, "
                "exclusive fullscreen {}, frame latency {}, sync interval {}, present flags {:X}",
                d.BufferDesc.Width, d.BufferDesc.Height, d.BufferCount,
                static_cast<int>(d.SwapEffect), d.Flags,
                (d.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) ? " (tearing allowed)" : "",
                fullscreen ? "yes" : "no", latency, sync, flags);
  }
  DXGI_FRAME_STATISTICS st = {};
  if (SUCCEEDED(self->GetFrameStatistics(&st)) && st.PresentCount != g_last_present_count) {
    g_last_present_count = st.PresentCount;
    if (g_on) {
      Push({st.SyncQPCTime.QuadPart, Ev::kDisplay, st.PresentRefreshCount, st.PresentCount, 0});
    }
    if (probe) DisplayOnShown(st.SyncQPCTime.QuadPart, st.PresentRefreshCount, st.PresentCount);
  }
}

HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* self, UINT sync, UINT flags) {
  const int64_t t0 = Now();
  const HRESULT hr = g_present(self, sync, flags);
  AfterPresent(self, sync, flags, t0);
  return hr;
}

HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1* self, UINT sync, UINT flags,
                                       const DXGI_PRESENT_PARAMETERS* params) {
  const int64_t t0 = Now();
  const HRESULT hr = g_present1(self, sync, flags, params);
  AfterPresent(self, sync, flags, t0);
  return hr;
}

bool Patch(void** slot, void* hook, void** original) {
  DWORD old = 0;
  if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
  *original = *slot;
  *slot = hook;
  VirtualProtect(slot, sizeof(void*), old, &old);
  return true;
}

std::string HookPresents() {
  HWND hwnd = CreateWindowExW(0, L"STATIC", L"nhllegacy-frametime", WS_OVERLAPPEDWINDOW, 0, 0,
                              64, 64, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!hwnd) return "no window";
  std::string result;
  ID3D12Device* device = nullptr;
  ID3D12CommandQueue* queue = nullptr;
  IDXGIFactory2* factory = nullptr;
  IDXGISwapChain1* chain = nullptr;
  do {
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
      result = "D3D12CreateDevice failed";
      break;
    }
    D3D12_COMMAND_QUEUE_DESC qd = {};
    if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)))) {
      result = "CreateCommandQueue failed";
      break;
    }
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) {
      result = "CreateDXGIFactory2 failed";
      break;
    }
    DXGI_SWAP_CHAIN_DESC1 sd = {};
    sd.Width = 64;
    sd.Height = 64;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(factory->CreateSwapChainForHwnd(queue, hwnd, &sd, nullptr, nullptr, &chain))) {
      result = "CreateSwapChainForHwnd failed";
      break;
    }
    void** vtable = *reinterpret_cast<void***>(chain);
    // IDXGISwapChain::Present is slot 8, IDXGISwapChain1::Present1 slot 22.
    if (!Patch(&vtable[8], reinterpret_cast<void*>(&HookPresent),
               reinterpret_cast<void**>(&g_present)) ||
        !Patch(&vtable[22], reinterpret_cast<void*>(&HookPresent1),
               reinterpret_cast<void**>(&g_present1))) {
      result = "VirtualProtect failed";
    }
  } while (false);
  if (chain) chain->Release();
  if (factory) factory->Release();
  if (queue) queue->Release();
  if (device) device->Release();
  DestroyWindow(hwnd);
  return result;
}

// --- Stats --------------------------------------------------------------------------------------

struct Spread {
  size_t n = 0;
  double mean = 0, median = 0, p99 = 0, max = 0;
  size_t over = 0;  // intervals over 1.5x the median
};

Spread SpreadOf(const std::vector<double>& d) {
  Spread s;
  if (d.empty()) return s;
  s.n = d.size();
  double sum = 0;
  for (double v : d) sum += v;
  s.mean = sum / d.size();
  std::vector<double> sorted = d;
  std::sort(sorted.begin(), sorted.end());
  s.median = sorted[sorted.size() / 2];
  s.p99 = sorted[std::min(sorted.size() - 1, sorted.size() * 99 / 100)];
  s.max = sorted.back();
  for (double v : d) s.over += v > 1.5 * s.median;
  return s;
}

Spread Intervals(const std::vector<int64_t>& times) {
  std::vector<double> d;
  for (size_t i = 1; i < times.size(); ++i) d.push_back(Ms(times[i] - times[i - 1]));
  return SpreadOf(d);
}

std::string Text(const Spread& s) {
  if (!s.n) return "none";
  return std::format("{:.1f}/s, mean {:.2f} median {:.2f} p99 {:.2f} max {:.2f} ms, {} over "
                     "1.5x median",
                     1000.0 / s.mean, s.mean, s.median, s.p99, s.max, s.over);
}

// --- Threads ------------------------------------------------------------------------------------
// CPU time per thread over each report period: the thread near 100% is the one that sets the
// frame rate. Names come from SetThreadDescription (the SDK names guest and host threads).

struct ThreadCpu {
  std::string name;
  uint64_t cpu = 0;  // 100 ns units, kernel + user
};
std::map<DWORD, ThreadCpu> g_threads;

std::string ThreadName(HANDLE thread) {
  PWSTR wide = nullptr;
  std::string name;
  if (SUCCEEDED(GetThreadDescription(thread, &wide)) && wide) {
    for (const wchar_t* c = wide; *c; ++c) name.push_back(*c < 128 ? static_cast<char>(*c) : '?');
    LocalFree(wide);
  }
  return name;
}

std::string ThreadReport(double seconds) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return "no snapshot";
  const DWORD pid = GetCurrentProcessId();
  std::map<DWORD, ThreadCpu> now;
  THREADENTRY32 te = {sizeof(te)};
  for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
    if (te.th32OwnerProcessID != pid) continue;
    HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
    if (!h) continue;
    FILETIME c, e, k, u;
    if (GetThreadTimes(h, &c, &e, &k, &u)) {
      ThreadCpu t;
      t.cpu = (static_cast<uint64_t>(k.dwHighDateTime) << 32 | k.dwLowDateTime) +
              (static_cast<uint64_t>(u.dwHighDateTime) << 32 | u.dwLowDateTime);
      t.name = ThreadName(h);
      now[te.th32ThreadID] = t;
    }
    CloseHandle(h);
  }
  CloseHandle(snap);
  std::vector<std::pair<double, std::string>> busy;
  double total = 0;
  for (auto& [id, t] : now) {
    auto it = g_threads.find(id);
    const uint64_t before = it != g_threads.end() ? it->second.cpu : 0;
    const double pct = (t.cpu - before) / 1e7 / seconds * 100.0;
    total += pct;
    if (pct >= 3.0) {
      busy.push_back({pct, std::format("{} {}", t.name.empty() ? "?" : t.name, id)});
    }
  }
  g_threads = std::move(now);
  std::sort(busy.rbegin(), busy.rend());
  std::string text = std::format("{:.0f}% of a core in all;", total);
  for (size_t i = 0; i < busy.size() && i < 10; ++i) {
    text += std::format(" {} {:.0f}%{}", busy[i].second, busy[i].first,
                        i + 1 < busy.size() && i < 9 ? "," : "");
  }
  return text;
}

std::thread g_thread;
std::mutex g_wake_mutex;
std::condition_variable g_wake;
bool g_stop = false;
FILE* g_csv = nullptr;
int64_t g_start = 0;

// --- Present stalls -----------------------------------------------------------------------------
// Runs of 0.3-2 s with no present while the game kept swapping (M4, 2026-12-15: about one a run
// in the frame CSVs). The thread that presents is busy elsewhere then, so when presents stop for
// kStallMs while swaps go on, this samples that thread's stack and logs it, named from the PDBs.

constexpr double kStallMs = 150.0;
std::thread g_stall_thread;
std::atomic<bool> g_stall_stop{false};
HANDLE g_sym_process = nullptr;

// The thread's return addresses, innermost first. While the thread is suspended nothing here
// allocates or locks (it may hold the heap or loader lock): x64 unwind data only.
size_t SampleStack(DWORD tid, DWORD64* pcs, size_t max) {
  HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
                        FALSE, tid);
  if (!h) return 0;
  size_t n = 0;
  if (SuspendThread(h) != static_cast<DWORD>(-1)) {
    CONTEXT ctx = {};
    ctx.ContextFlags = CONTEXT_FULL;
    if (GetThreadContext(h, &ctx)) {
      while (n < max && ctx.Rip) {
        pcs[n++] = ctx.Rip;
        DWORD64 base = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &base, nullptr);
        if (!fn) {  // a leaf function: the return address is on top of the stack
          if (!ctx.Rsp) break;
          ctx.Rip = *reinterpret_cast<DWORD64*>(ctx.Rsp);
          ctx.Rsp += 8;
        } else {
          void* handler_data = nullptr;
          DWORD64 frame = 0;
          RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, ctx.Rip, fn, &ctx, &handler_data, &frame,
                           nullptr);
        }
      }
    }
    ResumeThread(h);
  }
  CloseHandle(h);
  return n;
}

std::string SymbolText(DWORD64 pc) {
  if (!g_sym_process) {
    // A handle of our own, so the SDK's or a crash handler's dbghelp session isn't disturbed.
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
                    &g_sym_process, 0, FALSE, DUPLICATE_SAME_ACCESS);
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(g_sym_process, nullptr, TRUE);
  }
  IMAGEHLP_MODULE64 module = {};
  module.SizeOfStruct = sizeof(module);
  std::string mod = SymGetModuleInfo64(g_sym_process, pc, &module) ? module.ModuleName : "?";
  alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256] = {};
  auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
  symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
  symbol->MaxNameLen = 255;
  DWORD64 displacement = 0;
  if (SymFromAddr(g_sym_process, pc, &displacement, symbol)) {
    return std::format("{}!{}+{:X}", mod, symbol->Name, displacement);
  }
  return std::format("{}+{:X}", mod, pc - module.BaseOfImage);
}

// The thread that owns the game's visible window: the UI thread, which the SDK's present loop
// waits for when it draws the overlays (UISystem::DrawOverlays runs ImGui there).
DWORD WindowThread() {
  struct Find {
    DWORD pid;
    DWORD tid = 0;
  } find{GetCurrentProcessId()};
  EnumWindows(
      [](HWND hwnd, LPARAM param) -> BOOL {
        auto* f = reinterpret_cast<Find*>(param);
        DWORD pid = 0;
        const DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
        if (pid != f->pid || !IsWindowVisible(hwnd)) return TRUE;
        f->tid = tid;
        return FALSE;
      },
      reinterpret_cast<LPARAM>(&find));
  return find.tid;
}

std::string StackText(DWORD tid) {
  DWORD64 pcs[64];
  const size_t n = SampleStack(tid, pcs, 64);
  std::string text;
  for (size_t i = 0; i < n && i < 40; ++i) text += (i ? " < " : "") + SymbolText(pcs[i]);
  return text;
}

// Every other thread of the process that is inside a window manager or GDI call (innermost frame
// in win32u or gdi32): the UI thread was seen waiting in NtUserMessageCall during a stall, so
// this shows who it waits for, when that's in the process.
void LogWin32kThreads(DWORD skip_a, DWORD skip_b) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return;
  const DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
  std::vector<DWORD> tids;
  THREADENTRY32 te = {sizeof(te)};
  for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
    if (te.th32OwnerProcessID == pid && te.th32ThreadID != self && te.th32ThreadID != skip_a &&
        te.th32ThreadID != skip_b) {
      tids.push_back(te.th32ThreadID);
    }
  }
  CloseHandle(snap);
  u32 seen = 0;
  for (DWORD tid : tids) {
    DWORD64 pcs[64];
    const size_t n = SampleStack(tid, pcs, 64);
    if (!n) continue;
    const std::string top = SymbolText(pcs[0]);
    if (top.rfind("win32u", 0) != 0 && top.rfind("gdi32", 0) != 0) continue;
    ++seen;
    std::string name;
    if (HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid)) {
      name = ThreadName(h);
      CloseHandle(h);
    }
    std::string text;
    for (size_t i = 0; i < n && i < 24; ++i) text += (i ? " < " : "") + SymbolText(pcs[i]);
    REXLOG_INFO("nhllegacy: frames: present stall; thread {} ({}) in win32k: {}", tid,
                name.empty() ? "?" : name, text);
  }
  REXLOG_INFO("nhllegacy: frames: present stall; {} of {} other threads in win32k", seen,
              tids.size());
}

// The messages the UI thread is inside, sent to its windows (by SendMessage, from this thread or
// another; posted messages don't pass these hooks): a WH_CALLWNDPROC / WH_CALLWNDPROCRET pair on
// that thread, so a stall says what the window was handling while the UI thread blocked.
struct SentMessage {
  std::atomic<u32> message{0};
  std::atomic<bool> other_thread{false};
  std::atomic<int64_t> since{0};
};
constexpr int kSentDepth = 8;
SentMessage g_sent[kSentDepth];
std::atomic<int> g_sent_depth{0};
HHOOK g_call_hook = nullptr;
HHOOK g_ret_hook = nullptr;

LRESULT CALLBACK CallWndHook(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HC_ACTION) {
    const auto* cwp = reinterpret_cast<const CWPSTRUCT*>(lparam);
    const int depth = g_sent_depth.load(std::memory_order_relaxed);
    if (depth < kSentDepth) {
      g_sent[depth].message.store(cwp->message, std::memory_order_relaxed);
      g_sent[depth].other_thread.store(wparam == 0, std::memory_order_relaxed);
      g_sent[depth].since.store(Now(), std::memory_order_relaxed);
    }
    g_sent_depth.store(depth + 1, std::memory_order_release);
  }
  return CallNextHookEx(nullptr, code, wparam, lparam);
}

LRESULT CALLBACK CallWndRetHook(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HC_ACTION) {
    const int depth = g_sent_depth.load(std::memory_order_relaxed);
    if (depth > 0) g_sent_depth.store(depth - 1, std::memory_order_release);
  }
  return CallNextHookEx(nullptr, code, wparam, lparam);
}

std::string MessageName(u32 message) {
  switch (message) {
    case 0x0006: return "WM_ACTIVATE";
    case 0x0007: return "WM_SETFOCUS";
    case 0x0008: return "WM_KILLFOCUS";
    case 0x000C: return "WM_SETTEXT";
    case 0x0018: return "WM_SHOWWINDOW";
    case 0x001A: return "WM_SETTINGCHANGE";
    case 0x001C: return "WM_ACTIVATEAPP";
    case 0x0046: return "WM_WINDOWPOSCHANGING";
    case 0x0047: return "WM_WINDOWPOSCHANGED";
    case 0x007E: return "WM_DISPLAYCHANGE";
    case 0x007F: return "WM_GETICON";
    case 0x0080: return "WM_SETICON";
    case 0x0083: return "WM_NCCALCSIZE";
    case 0x0085: return "WM_NCPAINT";
    case 0x0086: return "WM_NCACTIVATE";
    case 0x0281: return "WM_IME_SETCONTEXT";
    case 0x0282: return "WM_IME_NOTIFY";
    case 0x02E0: return "WM_DPICHANGED";
    case 0x031A: return "WM_THEMECHANGED";
    case 0x031E: return "WM_DWMCOMPOSITIONCHANGED";
    case 0x031F: return "WM_DWMNCRENDERINGCHANGED";
    case 0x0320: return "WM_DWMCOLORIZATIONCOLORCHANGED";
    default: return std::format("0x{:04X}", message);
  }
}

// "WM_NCACTIVATE from another thread 420 ms < ..." (innermost first), or empty.
std::string SentMessagesText() {
  const int depth = std::min(g_sent_depth.load(std::memory_order_acquire), kSentDepth);
  const int64_t now = Now();
  std::string text;
  for (int i = depth - 1; i >= 0; --i) {
    text += std::format("{}{} from {} thread {:.0f} ms", text.empty() ? "" : " < ",
                        MessageName(g_sent[i].message.load(std::memory_order_relaxed)),
                        g_sent[i].other_thread.load(std::memory_order_relaxed) ? "another" : "its own",
                        Ms(now - g_sent[i].since.load(std::memory_order_relaxed)));
  }
  return text;
}

// --- Game hitches -------------------------------------------------------------------------------
// One game frame of 0.75 and 2.6 s in live play on 2026-12-18 (stoppages route, 120 fps): the
// game stopped swapping while two of its own threads stayed busy, so presents stopped too. When
// no swap comes for kHitchMs after the game has been swapping, this finds the process's busiest
// threads over 100 ms and logs their stacks (guest code shows as its recompiled sub_ names).

constexpr double kHitchMs = 300.0;

std::map<DWORD, uint64_t> ThreadCpuTimes() {
  std::map<DWORD, uint64_t> out;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return out;
  const DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
  THREADENTRY32 te = {sizeof(te)};
  for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
    if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
    HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
    if (!h) continue;
    FILETIME c, e, k, u;
    if (GetThreadTimes(h, &c, &e, &k, &u)) {
      out[te.th32ThreadID] = (static_cast<uint64_t>(k.dwHighDateTime) << 32 | k.dwLowDateTime) +
                             (static_cast<uint64_t>(u.dwHighDateTime) << 32 | u.dwLowDateTime);
    }
    CloseHandle(h);
  }
  CloseHandle(snap);
  return out;
}

void LogGameHitch(double ms_without_swap) {
  const auto before = ThreadCpuTimes();
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  const auto after = ThreadCpuTimes();
  std::vector<std::pair<uint64_t, DWORD>> busy;
  for (const auto& [tid, cpu] : after) {
    auto it = before.find(tid);
    if (it != before.end() && cpu > it->second) busy.push_back({cpu - it->second, tid});
  }
  std::sort(busy.rbegin(), busy.rend());
  REXLOG_INFO("nhllegacy: frames: game hitch: no swap for {:.0f} ms; the busiest threads over "
              "100 ms follow",
              ms_without_swap);
  for (size_t i = 0; i < busy.size() && i < 3; ++i) {
    const DWORD tid = busy[i].second;
    std::string name;
    if (HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid)) {
      name = ThreadName(h);
      CloseHandle(h);
    }
    DWORD64 pcs[64];
    const size_t n = SampleStack(tid, pcs, 64);
    std::string text;
    for (size_t j = 0; j < n && j < 24; ++j) text += (j ? " < " : "") + SymbolText(pcs[j]);
    REXLOG_INFO("nhllegacy: frames: game hitch; thread {} ({}) {:.0f}% of a core: {}", tid,
                name.empty() ? "?" : name, busy[i].first / 1e4, text);
  }
}

void StallWatch() {
  bool stalled = false;
  int64_t hitch_logged_for = 0;  // the last swap a hitch was logged for
  u32 hitches = 0;
  DWORD ui_thread = 0;
  std::string last_ui;
  int64_t stall_from = 0;
  u32 swaps_at = 0, samples = 0;
  uint64_t last_hash = 0;
  int64_t next_sample = 0;
  while (!g_stall_stop.load(std::memory_order_relaxed)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    if (!ui_thread) {
      ui_thread = WindowThread();
      if (ui_thread) {
        // hMod null: the procedures are in this module and the thread is this process's.
        g_call_hook = SetWindowsHookExW(WH_CALLWNDPROC, CallWndHook, nullptr, ui_thread);
        g_ret_hook = SetWindowsHookExW(WH_CALLWNDPROCRET, CallWndRetHook, nullptr, ui_thread);
        if (!g_call_hook || !g_ret_hook) {
          REXLOG_INFO("nhllegacy: frames: no message hooks on the UI thread ({})", GetLastError());
        }
      }
    }
    const int64_t last = g_last_present.load(std::memory_order_acquire);
    const DWORD tid = g_present_thread.load(std::memory_order_relaxed);
    if (!last || !tid) continue;
    const int64_t now = Now();
    // A game hitch: swaps stopped after at least 600 (5 s at 120) since the watch began, at most
    // 20 logged a session, one per hitch.
    const int64_t last_swap = g_last_swap.load(std::memory_order_acquire);
    if (last_swap && last_swap != hitch_logged_for && hitches < 20 &&
        g_swap_count.load(std::memory_order_relaxed) > 600 && Ms(now - last_swap) >= kHitchMs) {
      hitch_logged_for = last_swap;
      ++hitches;
      LogGameHitch(Ms(now - last_swap));
      continue;
    }
    if (stalled) {
      if (last > stall_from) {
        REXLOG_INFO("nhllegacy: frames: present stall over: {:.0f} ms with no present, {} game "
                    "swaps meanwhile, {} stack samples",
                    Ms(last - stall_from), g_swap_count.load() - swaps_at, samples);
        stalled = false;
        continue;
      }
    } else {
      if (Ms(now - last) < kStallMs) {
        swaps_at = g_swap_count.load(std::memory_order_relaxed);
        continue;
      }
      // Only while the game goes on swapping: in a load the game itself stops.
      if (g_swap_count.load(std::memory_order_relaxed) - swaps_at < 3) continue;
      stalled = true;
      stall_from = last;
      samples = 0;
      last_hash = 0;
      next_sample = now;
    }
    if (now < next_sample || samples >= 12) continue;
    next_sample = now + g_qpf / 10;  // every 100 ms
    DWORD64 pcs[64];
    const size_t n = SampleStack(tid, pcs, 64);
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) hash = (hash ^ pcs[i]) * 1099511628211ull;
    ++samples;
    if (hash == last_hash) continue;  // the same stack as the last sample: not logged again
    last_hash = hash;
    std::string name;
    if (HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid)) {
      name = ThreadName(h);
      CloseHandle(h);
    }
    std::string text;
    for (size_t i = 0; i < n && i < 32; ++i) text += (i ? " < " : "") + SymbolText(pcs[i]);
    REXLOG_INFO("nhllegacy: frames: present stall {:.0f} ms, {} swaps; presenting thread {} ({}): "
                "{}",
                Ms(now - stall_from), g_swap_count.load() - swaps_at, tid,
                name.empty() ? "?" : name, text);
    if (ui_thread && ui_thread != tid) {
      std::string ui = StackText(ui_thread);
      if (ui != last_ui) {
        REXLOG_INFO("nhllegacy: frames: present stall {:.0f} ms; UI thread {}: {}",
                    Ms(now - stall_from), ui_thread, ui);
        last_ui = std::move(ui);
      }
    }
    if (ui_thread) {
      const std::string sent = SentMessagesText();
      REXLOG_INFO("nhllegacy: frames: present stall {:.0f} ms; UI thread inside {}",
                  Ms(now - stall_from), sent.empty() ? "no sent message" : sent);
    }
    if (samples == 1) LogWin32kThreads(tid, ui_thread);
  }
  if (g_call_hook) UnhookWindowsHookEx(g_call_hook);
  if (g_ret_hook) UnhookWindowsHookEx(g_ret_hook);
  g_call_hook = g_ret_hook = nullptr;
}

// Input to screen. The report thread follows each game frame from its swap to its present; the
// state carries over from one report to the next.
struct LatencyFrame {
  int64_t input = 0, swap = 0, done = 0, present = 0;
  u32 ahead = 0;  // swaps the command processor had yet to reach when the game made this one
  u32 count = 0;  // its present's count, once presented
};
std::deque<LatencyFrame> g_lat_pending;  // swapped, not yet reached by the command processor
LatencyFrame g_lat_ready;                // reached, waiting for a present
bool g_lat_have_ready = false;
int64_t g_lat_input = 0;                 // the frame being made: its first pad read
LatencyFrame g_lat_presented[64];        // by present count
// Over the session: input to swap, swap to command processor, to present, to screen, input to
// screen (ms), and how far ahead the game was.
std::vector<double> g_session_lat[5];
u64 g_session_ahead[3] = {};

std::string LatencyText(std::vector<double>& v) {
  if (v.empty()) return "none";
  std::sort(v.begin(), v.end());
  return std::format("{:.1f} (p99 {:.1f})", v[v.size() / 2],
                     v[std::min(v.size() - 1, v.size() * 99 / 100)]);
}

// Totals over the session, logged when the game stops: how much of it ran at 144, 120, 60 or 30
// fps, how many game frames came late (over 1.5x their period's median) and how evenly frames
// showed.
struct Totals {
  u32 periods = 0, at144 = 0, at120 = 0, at60 = 0, at30 = 0, other = 0;
  u64 frames = 0, late = 0;
  u64 refreshes[5] = {};
  u64 cuts = 0, cuts_late = 0;
} g_totals;

void LogTotals(const char* what) {
  const Totals& t = g_totals;
  const u64 shown = t.refreshes[0] + t.refreshes[1] + t.refreshes[2] + t.refreshes[3] +
                    t.refreshes[4];
  if (!g_session_lat[4].empty() || !g_session_lat[1].empty()) {
    REXLOG_INFO("nhllegacy: frames: {}: latency medians (p99) in ms: input to swap {}, swap to "
                "command processor {}, to present {}, to screen {}; input to screen {}; game "
                "ahead of the command processor by 0 frames {}, 1 {}, 2+ {}",
                what, LatencyText(g_session_lat[0]), LatencyText(g_session_lat[1]),
                LatencyText(g_session_lat[2]), LatencyText(g_session_lat[3]),
                LatencyText(g_session_lat[4]), g_session_ahead[0], g_session_ahead[1],
                g_session_ahead[2]);
  }
  REXLOG_INFO("nhllegacy: frames: {}: {} periods of 5 s: {}{} at 120 fps, {} at 60, {} at 30, {} "
              "mixed or other; {} of {} game frames late (over 1.5x the median); refreshes each "
              "displayed frame stayed up: 1:{} 2:{} 3:{} 4:{} 5+:{} of {}; camera cuts {}, {} "
              "with a late frame",
              what, t.periods, t.at144 ? std::format("{} at 144 fps, ", t.at144) : std::string(),
              t.at120, t.at60, t.at30, t.other, t.late, t.frames, t.refreshes[0],
              t.refreshes[1], t.refreshes[2], t.refreshes[3], t.refreshes[4], shown, t.cuts,
              t.cuts_late);
}

// When each recent present was made, by its present count, to time how long it took to reach the
// screen (present to the refresh it went out on: the frames queued ahead of it, plus the wait
// for that refresh).
struct PresentTime {
  u32 count = 0;
  int64_t qpc = 0;
};
PresentTime g_present_times[64];

void Report(std::vector<Event>& events) {
  std::vector<int64_t> swaps, vblanks, presents, fresh, cuts;
  std::vector<double> to_screen;  // ms from Present to the refresh it showed on
  std::vector<double> shown;  // how long each displayed present stayed on screen, ms
  int64_t last_shown_qpc = 0;
  u32 refreshes[5] = {};  // refreshes each displayed present stayed on screen: 1, 2, 3, 4, 5+
  u32 last_refresh = 0, last_count = 0;
  bool have_display = false;
  std::vector<u32> per_frame;  // presents each game frame got
  u32 since_swap = 0;
  bool new_frame = false;
  double in_present = 0, in_present_max = 0;
  std::vector<double> lat[5];  // as g_session_lat, this period's frames that reached the screen
  u32 ahead[3] = {}, replaced = 0;
  for (const Event& e : events) {
    switch (e.type) {
      case Ev::kInput:
        g_lat_input = e.qpc;
        break;
      case Ev::kSwapDone:
        if (!g_lat_pending.empty()) {
          if (g_lat_have_ready) ++replaced;
          g_lat_ready = g_lat_pending.front();
          g_lat_pending.pop_front();
          g_lat_ready.done = e.qpc;
          g_lat_have_ready = true;
        }
        break;
      case Ev::kSwap: {
        LatencyFrame f;
        f.input = g_lat_input;
        f.swap = e.qpc;
        f.ahead = static_cast<u32>(g_lat_pending.size());
        g_lat_input = 0;
        // More than a few means swap callbacks went unseen: start over.
        if (g_lat_pending.size() >= 8) g_lat_pending.clear();
        g_lat_pending.push_back(f);
      }
        swaps.push_back(e.qpc);
        if (new_frame || !swaps.empty()) per_frame.push_back(since_swap);
        since_swap = 0;
        new_frame = true;
        break;
      case Ev::kVblank:
        vblanks.push_back(e.qpc);
        break;
      case Ev::kDisplay: {
        const PresentTime& p = g_present_times[e.b % 64];
        if (p.count == e.b && p.qpc && e.qpc > p.qpc) to_screen.push_back(Ms(e.qpc - p.qpc));
        LatencyFrame& f = g_lat_presented[e.b % 64];
        if (f.count == e.b && f.present && e.qpc > f.present) {
          if (f.input) lat[0].push_back(Ms(f.swap - f.input));
          lat[1].push_back(Ms(f.done - f.swap));
          lat[2].push_back(Ms(f.present - f.done));
          lat[3].push_back(Ms(e.qpc - f.present));
          if (f.input) lat[4].push_back(Ms(e.qpc - f.input));
          ++ahead[std::min<u32>(f.ahead, 2)];
          f.count = 0;
        }
      }
        // Only consecutive presents (b = PresentCount) say how long the earlier one stayed up.
        if (have_display && e.b == last_count + 1 && e.a > last_refresh) {
          ++refreshes[std::min<u32>(e.a - last_refresh, 5) - 1];
          shown.push_back(Ms(e.qpc - last_shown_qpc));
        }
        have_display = true;
        last_shown_qpc = e.qpc;
        last_refresh = e.a;
        last_count = e.b;
        break;
      case Ev::kPresent:
        g_present_times[e.c % 64] = {e.c, e.qpc};
        // The newest frame the command processor finished, if this present began after it did.
        if (g_lat_have_ready && e.qpc > g_lat_ready.done) {
          g_lat_ready.present = e.qpc;
          g_lat_ready.count = e.c;
          g_lat_presented[e.c % 64] = g_lat_ready;
          g_lat_have_ready = false;
        }
        presents.push_back(e.qpc);
        ++since_swap;
        if (new_frame) fresh.push_back(e.qpc);
        new_frame = false;
        in_present += Ms(e.dur);
        in_present_max = std::max(in_present_max, Ms(e.dur));
        break;
      case Ev::kGpuWait:
        break;
      case Ev::kCut:
        cuts.push_back(e.qpc);
        break;
    }
    if (g_csv) {
      static const char* kNames[] = {"swap", "vblank", "present", "display",
                                     "gpuwait", "cut", "input", "swapdone"};
      std::fprintf(g_csv, "%.3f,%s,%u,%u,%.3f\n", Ms(e.qpc - g_start),
                   kNames[static_cast<int>(e.type)], e.a, e.b, Ms(e.dur));
    }
  }
  if (g_csv) std::fflush(g_csv);
  u32 hist[5] = {};  // 0, 1, 2, 3, 4+ presents per game frame
  for (size_t i = 1; i < per_frame.size(); ++i) ++hist[std::min<u32>(per_frame[i], 4)];
  const Spread game = Intervals(swaps);
  if (game.n) {
    const double fps = 1000.0 / game.mean;
    ++g_totals.periods;
    if (fps > 137 && fps < 151) {
      ++g_totals.at144;
    } else if (fps > 114 && fps < 126) {
      ++g_totals.at120;
    } else if (fps > 57 && fps < 63) {
      ++g_totals.at60;
    } else if (fps > 28 && fps < 32) {
      ++g_totals.at30;
    } else {
      ++g_totals.other;
    }
    g_totals.frames += game.n;
    g_totals.late += game.over;
  }
  for (int i = 0; i < 5; ++i) g_totals.refreshes[i] += refreshes[i];
  REXLOG_INFO("nhllegacy: frames: game {}", Text(game));
  if (!cuts.empty() && game.n) {
    // A cut's frames: the game frames that end within 4 frames' time after it. One over 1.5x the
    // median there is a late frame at the cut; the rest of the period's late frames are elsewhere.
    const double late_ms = 1.5 * game.median;
    u32 cut_late = 0;
    double cut_worst = 0;
    std::vector<bool> at_cut(swaps.size(), false);
    for (int64_t c : cuts) {
      double worst = 0;
      for (size_t i = 1; i < swaps.size(); ++i) {
        if (swaps[i] < c) continue;
        if (Ms(swaps[i] - c) > 4.5 * game.median) break;
        at_cut[i] = true;
        worst = std::max(worst, Ms(swaps[i] - swaps[i - 1]));
      }
      cut_late += worst > late_ms;
      cut_worst = std::max(cut_worst, worst);
    }
    u32 late_elsewhere = 0;
    for (size_t i = 1; i < swaps.size(); ++i)
      late_elsewhere += !at_cut[i] && Ms(swaps[i] - swaps[i - 1]) > late_ms;
    g_totals.cuts += cuts.size();
    g_totals.cuts_late += cut_late;
    REXLOG_INFO("nhllegacy: frames: camera cuts {}: {} with a late frame (worst {:.1f} ms); late "
                "frames away from cuts {}",
                cuts.size(), cut_late, cut_worst, late_elsewhere);
  }
  REXLOG_INFO("nhllegacy: frames: vblank {}", Text(Intervals(vblanks)));
  REXLOG_INFO("nhllegacy: frames: present {}; {:.1f} ms in Present (max {:.2f})",
              Text(Intervals(presents)), in_present, in_present_max);
  REXLOG_INFO("nhllegacy: frames: new frame on screen {}", Text(Intervals(fresh)));
  REXLOG_INFO("nhllegacy: frames: presents per game frame: 0:{} 1:{} 2:{} 3:{} 4+:{}", hist[0],
              hist[1], hist[2], hist[3], hist[4]);
  REXLOG_INFO("nhllegacy: frames: on the display {}; refreshes each frame stayed up: 1:{} 2:{} 3:{} "
              "4:{} 5+:{}",
              Text(SpreadOf(shown)), refreshes[0], refreshes[1], refreshes[2], refreshes[3],
              refreshes[4]);
  if (!to_screen.empty()) {
    std::sort(to_screen.begin(), to_screen.end());
    double sum = 0;
    for (double v : to_screen) sum += v;
    REXLOG_INFO("nhllegacy: frames: present to screen mean {:.1f} median {:.1f} p99 {:.1f} max "
                "{:.1f} ms ({} frames)",
                sum / to_screen.size(), to_screen[to_screen.size() / 2],
                to_screen[std::min(to_screen.size() - 1, to_screen.size() * 99 / 100)],
                to_screen.back(), to_screen.size());
  }
  if (!lat[1].empty()) {
    for (int i = 0; i < 5; ++i) {
      g_session_lat[i].insert(g_session_lat[i].end(), lat[i].begin(), lat[i].end());
    }
    for (int i = 0; i < 3; ++i) g_session_ahead[i] += ahead[i];
    REXLOG_INFO("nhllegacy: frames: latency of {} frames shown, medians (p99) in ms: input to "
                "swap {}, swap to command processor {}, to present {}, to screen {}; input to "
                "screen {}; game ahead by 0 frames {}, 1 {}, 2+ {}; {} replaced before a present",
                lat[1].size(), LatencyText(lat[0]), LatencyText(lat[1]), LatencyText(lat[2]),
                LatencyText(lat[3]), LatencyText(lat[4]), ahead[0], ahead[1], ahead[2], replaced);
  }
  const int64_t ring = g_ring_wait.exchange(0);
  const u32 ring_n = g_ring_waits.exchange(0);
  REXLOG_INFO("nhllegacy: frames: render thread waited {:.0f} ms for the GPU ({:.0f}%, {} waits)",
              Ms(ring), Ms(ring) / 50.0, ring_n);
  REXLOG_INFO("nhllegacy: frames: threads: {}", ThreadReport(5.0));
  if (g_totals.periods && g_totals.periods % 12 == 0) LogTotals("session so far");
}

void Run(u32 seconds) {
  std::unique_lock lock(g_wake_mutex);
  while (!g_wake.wait_for(lock, std::chrono::seconds(seconds), [] { return g_stop; })) {
    std::vector<Event> events;
    {
      std::lock_guard events_lock(g_mutex);
      events.swap(g_events);
    }
    Report(events);
  }
}

std::string RefreshText() {
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode)) return "unknown";
  return std::format("{}x{} at {} Hz", mode.dmPelsWidth, mode.dmPelsHeight,
                     mode.dmDisplayFrequency);
}

}  // namespace

// Of the last 100-120 consecutive presents that reached the screen, the share that stayed up
// exactly one refresh, or -1 before there are 100.
double ShareOfFramesOnOneRefresh() {
  const u32 pairs = g_pairs.load(std::memory_order_relaxed);
  if (pairs < 100) return -1;
  return static_cast<double>(g_one_refresh.load(std::memory_order_relaxed)) / pairs;
}

void FrameTimeOnSwap() {
  if (!g_on) return;
  g_input_seen.store(false, std::memory_order_relaxed);
  g_swap_count.fetch_add(1, std::memory_order_relaxed);
  g_last_swap.store(Now(), std::memory_order_release);
  Push({Now(), Ev::kSwap, g_vblanks.load(), 0, 0});
}

// The game reads its pads (XamInputGetState): the first read after a swap starts a frame's input
// to screen time.
void FrameTimeOnInput() {
  if (g_on && !g_input_seen.exchange(true, std::memory_order_relaxed)) {
    Push({Now(), Ev::kInput, 0, 0, 0});
  }
}

// The swap callback of a blocking swap: the command processor reached the swap.
void FrameTimeOnSwapDone() {
  if (g_on) Push({Now(), Ev::kSwapDone, 0, 0, 0});
}

void FrameTimeOnVblank() {
  if (!g_on) return;
  ++g_vblanks;
  Push({Now(), Ev::kVblank, 0, 0, 0});
}

bool FrameTimeEnabled() { return g_on; }

// Patches the vtable once, however many callers ask: patching twice would make the hook call
// itself. Returns the reason it failed, empty when hooked.
std::string HookPresentsOnce() {
  static std::mutex mutex;
  static bool done = false;
  static std::string result;
  std::lock_guard lock(mutex);
  if (!done) {
    result = HookPresents();
    done = true;
  }
  return result;
}

int64_t FrameTimeNow() { return Now(); }

void FrameTimeOnCut(u32 reason, bool stepped) {
  if (g_on) Push({Now(), Ev::kCut, reason, stepped ? 1u : 0u, 0});
}

void FrameTimeOnRingWait(int64_t start) {
  const int64_t now = Now();
  // Only the CSV keeps each wait; the 5 s report sums them.
  if (g_csv && now - start > g_qpf / 2000) Push({start, Ev::kGpuWait, 0, 0, now - start});
  g_ring_wait += now - start;
  ++g_ring_waits;
}

void StartFrameTime() {
  const Settings& settings = GetSettings();
  const std::string csv = settings.frame_csv.Get();
  if (!settings.frame_log.Get() && csv.empty()) return;
  LARGE_INTEGER f;
  QueryPerformanceFrequency(&f);
  g_qpf = f.QuadPart;
  g_start = Now();
  const std::string hooked = HookPresentsOnce();
  if (!csv.empty()) {
    g_csv = std::fopen(csv.c_str(), "w");
    if (g_csv) std::fprintf(g_csv, "ms,event,a,b,dur_ms\n");
  }
  REXLOG_INFO("nhllegacy: frame timing on, display {}, presents {}{}", RefreshText(),
              hooked.empty() ? "hooked" : "not hooked: " + hooked,
              g_csv ? ", events to " + csv : std::string());
  g_stop = false;
  g_on = true;
  g_thread = std::thread(Run, 5u);
  g_stall_stop = false;
  g_stall_thread = std::thread(StallWatch);
}

void StopFrameTime() {
  if (!g_thread.joinable()) return;
  LogTotals("session");
  {
    std::lock_guard lock(g_wake_mutex);
    g_stop = true;
  }
  g_wake.notify_all();
  g_thread.join();
  g_stall_stop = true;
  if (g_stall_thread.joinable()) g_stall_thread.join();
  g_on = false;
  if (g_csv) {
    std::fclose(g_csv);
    g_csv = nullptr;
  }
}

}  // namespace nhllegacy
