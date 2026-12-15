// nhllegacy - a small in-process sampling profiler (--nhllegacy.sample_seconds).
//
// Every 2 ms it suspends each of the process's other threads, reads its context, unwinds the
// host stack with the x64 unwind tables, and records the first three recompiled guest functions
// (sub_XXXXXXXX) on it, plus whether the thread was inside a wait (its innermost frame outside
// nhllegacy.exe). Every sample_seconds it logs the most frequent stacks per thread and starts
// again. Guest functions are host functions here, so a host unwind sees the guest call chain.
//
// Diagnostic only: suspending every thread 500 times a second slows the game a little.
//
// sample_threads limits it to threads by name (then 1000 a second); sample_host adds, per thread,
// the host functions in any module (SDK, driver, Windows) with the most samples on top of the
// stack (self) and anywhere on it (total).

#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <map>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <rex/logging/log_category.h>

#include "nhllegacy_settings.h"

#pragma comment(lib, "dbghelp.lib")

namespace nhllegacy {
namespace {

struct Module {
  uintptr_t start = 0, end = 0;
};

Module ExeModule() {
  HMODULE exe = GetModuleHandleW(nullptr);
  auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(exe);
  auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(exe) + dos->e_lfanew);
  Module m;
  m.start = reinterpret_cast<uintptr_t>(exe);
  m.end = m.start + nt->OptionalHeader.SizeOfImage;
  return m;
}

std::string SymbolName(uintptr_t address, std::unordered_map<uintptr_t, std::string>& cache) {
  auto it = cache.find(address);
  if (it != cache.end()) return it->second;
  alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256] = {};
  auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
  symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
  symbol->MaxNameLen = 255;
  DWORD64 displacement = 0;
  std::string name = SymFromAddr(GetCurrentProcess(), address, &displacement, symbol)
                         ? std::string(symbol->Name)
                         : std::format("{:X}", address);
  // __imp__sub_X is the body; sub_X is the thunk a hook may replace. Show both as sub_X.
  if (name.rfind("__imp__", 0) == 0) name = name.substr(7);
  cache.emplace(address, name);
  return name;
}

std::wstring ThreadName(HANDLE thread) {
  PWSTR name = nullptr;
  std::wstring out;
  if (SUCCEEDED(GetThreadDescription(thread, &name)) && name) {
    out = name;
    LocalFree(name);
  }
  return out;
}

std::string ModuleOf(uintptr_t address) {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(address), &module)) {
    return "?";
  }
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(module, path, MAX_PATH);
  std::wstring w = path;
  const size_t slash = w.find_last_of(L"\\/");
  if (slash != std::wstring::npos) w = w.substr(slash + 1);
  const size_t dot = w.find_last_of(L'.');
  if (dot != std::wstring::npos) w = w.substr(0, dot);
  return std::string(w.begin(), w.end());
}

std::vector<std::string> SplitFilter(const std::string& text) {
  std::vector<std::string> parts;
  size_t start = 0;
  while (start <= text.size()) {
    size_t comma = text.find(',', start);
    if (comma == std::string::npos) comma = text.size();
    if (comma > start) parts.push_back(text.substr(start, comma - start));
    start = comma + 1;
  }
  return parts;
}

void Run(int seconds) {
  SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(GetCurrentProcess(), nullptr, TRUE);
  const Module exe = ExeModule();
  const DWORD self = GetCurrentThreadId();
  std::unordered_map<uintptr_t, std::string> names;
  const std::vector<std::string> filter = SplitFilter(GetSettings().sample_threads.Get());
  const bool host = GetSettings().sample_host.Get();
  const auto interval = std::chrono::microseconds(filter.empty() ? 2000 : 1000);
  // Per thread: host function start -> samples with it on top (self) and anywhere (total).
  std::unordered_map<DWORD, std::unordered_map<uintptr_t, uint32_t>> host_self, host_total;
  std::unordered_map<uintptr_t, std::string> host_names;
  auto host_name = [&](uintptr_t start) -> const std::string& {
    auto it = host_names.find(start);
    if (it != host_names.end()) return it->second;
    return host_names.emplace(start, ModuleOf(start) + "!" + SymbolName(start, names))
        .first->second;
  };
  auto function_start = [](uintptr_t rip) {
    DWORD64 image_base = 0;
    PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(rip, &image_base, nullptr);
    return function ? static_cast<uintptr_t>(image_base + function->BeginAddress) : rip;
  };

  // (thread id, waiting, f0, f1, f2) -> samples, where f* are exe-relative return addresses
  // resolved to function starts.
  using Key = std::tuple<DWORD, bool, uintptr_t, uintptr_t, uintptr_t>;
  std::map<Key, uint32_t> counts;
  std::unordered_map<DWORD, std::string> thread_names;
  std::unordered_map<DWORD, uint32_t> thread_samples;
  auto window_start = std::chrono::steady_clock::now();

  // The threads to sample, with open handles: listed again once a second (a snapshot of every
  // thread on the system is too slow to take for each sample).
  std::vector<std::pair<DWORD, HANDLE>> sampled;
  auto listed = std::chrono::steady_clock::time_point{};
  for (;;) {
    if (std::chrono::steady_clock::now() - listed >= std::chrono::seconds(1)) {
      listed = std::chrono::steady_clock::now();
      for (auto& [id, handle] : sampled) CloseHandle(handle);
      sampled.clear();
      HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
      THREADENTRY32 entry{sizeof(entry)};
      std::vector<DWORD> ids;
      if (Thread32First(snapshot, &entry)) {
        do {
          if (entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID != self)
            ids.push_back(entry.th32ThreadID);
        } while (Thread32Next(snapshot, &entry));
      }
      CloseHandle(snapshot);
      for (DWORD id : ids) {
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                                       THREAD_QUERY_LIMITED_INFORMATION,
                                   FALSE, id);
        if (!thread) continue;
        const std::wstring w = ThreadName(thread);
        thread_names[id] = std::string(w.begin(), w.end());
        const std::string& name = thread_names[id];
        if (!filter.empty() &&
            std::none_of(filter.begin(), filter.end(), [&](const std::string& part) {
              return name.find(part) != std::string::npos;
            })) {
          CloseHandle(thread);
          continue;
        }
        sampled.push_back({id, thread});
      }
    }

    for (auto [id, thread] : sampled) {
      if (SuspendThread(thread) == static_cast<DWORD>(-1)) {
        continue;
      }
      CONTEXT context{};
      context.ContextFlags = CONTEXT_FULL;
      std::array<uintptr_t, 3> frames{};
      std::array<uintptr_t, 64> rips{};
      size_t found = 0, depth_found = 0;
      bool waiting = false;
      if (GetThreadContext(thread, &context)) {
        waiting = !(context.Rip >= exe.start && context.Rip < exe.end);
        for (int depth = 0; depth < 64 && context.Rip && (host || found < frames.size());
             ++depth) {
          const uintptr_t rip = context.Rip;
          rips[depth_found++] = rip;
          if (rip >= exe.start && rip < exe.end && found < frames.size()) {
            DWORD64 image_base = 0;
            PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(rip, &image_base, nullptr);
            const uintptr_t start = function ? image_base + function->BeginAddress : rip;
            frames[found++] = start;
          }
          DWORD64 image_base = 0;
          PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &image_base, nullptr);
          if (!function) {
            // A leaf function: its return address is at [rsp].
            context.Rip = *reinterpret_cast<DWORD64*>(context.Rsp);
            context.Rsp += 8;
          } else {
            PVOID handler_data = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, context.Rip, function, &context,
                             &handler_data, &establisher, nullptr);
          }
        }
      }
      ResumeThread(thread);
      if (found) {
        ++counts[{id, waiting, frames[0], frames[1], frames[2]}];
      }
      if (found || (host && depth_found)) ++thread_samples[id];
      if (host && depth_found) {
        // Return addresses point after the call: step back one byte to stay in the caller.
        std::array<uintptr_t, 64> starts{};
        for (size_t i = 0; i < depth_found; ++i) {
          starts[i] = function_start(i ? rips[i] - 1 : rips[i]);
        }
        ++host_self[id][starts[0]];
        std::sort(starts.begin(), starts.begin() + depth_found);
        auto& totals = host_total[id];
        for (size_t i = 0; i < depth_found; ++i) {
          if (!i || starts[i] != starts[i - 1]) ++totals[starts[i]];
        }
      }
    }

    if (std::chrono::steady_clock::now() - window_start >= std::chrono::seconds(seconds)) {
      // Per thread, its top stacks.
      std::map<DWORD, std::vector<std::pair<uint32_t, Key>>> by_thread;
      for (const auto& [key, count] : counts) by_thread[std::get<0>(key)].push_back({count, key});
      REXLOG_INFO("nhllegacy: sampler: {} s window", seconds);
      for (auto& [id, list] : by_thread) {
        std::sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.first > b.first; });
        const uint32_t total = thread_samples[id];
        // Threads that only ever wait in the same place say nothing new: one line for them.
        std::string line;
        for (size_t i = 0; i < std::min<size_t>(list.size(), 6); ++i) {
          const auto& [count, key] = list[i];
          line += std::format("\n      {:5.1f}% {}{} < {} < {}", 100.0 * count / total,
                              std::get<1>(key) ? "[wait] " : "",
                              SymbolName(std::get<2>(key), names),
                              std::get<3>(key) ? SymbolName(std::get<3>(key), names) : "-",
                              std::get<4>(key) ? SymbolName(std::get<4>(key), names) : "-");
        }
        REXLOG_INFO("nhllegacy: sampler: thread {:X} {} ({} samples){}", id, thread_names[id],
                    total, line);
      }
      if (host) {
        for (auto& [id, self_counts] : host_self) {
          const uint32_t total = thread_samples[id];
          if (total < 50) continue;
          auto top = [&](const std::unordered_map<uintptr_t, uint32_t>& map, size_t n) {
            // By name: functions without unwind data (leaves) come in as their addresses.
            std::unordered_map<std::string, uint32_t> by_name;
            for (const auto& [start, count] : map) by_name[host_name(start)] += count;
            std::vector<std::pair<uint32_t, std::string>> list;
            for (auto& [name, count] : by_name) list.push_back({count, name});
            std::sort(list.rbegin(), list.rend());
            std::string text;
            for (size_t i = 0; i < std::min(list.size(), n); ++i) {
              text += std::format("\n      {:5.1f}% {}", 100.0 * list[i].first / total,
                                  list[i].second);
            }
            return text;
          };
          REXLOG_INFO("nhllegacy: sampler: host self, thread {:X} {} ({} samples){}", id,
                      thread_names[id], total, top(self_counts, 30));
          REXLOG_INFO("nhllegacy: sampler: host total, thread {:X} {} ({} samples){}", id,
                      thread_names[id], total, top(host_total[id], 45));
        }
        host_self.clear();
        host_total.clear();
      }
      counts.clear();
      thread_samples.clear();
      window_start = std::chrono::steady_clock::now();
    }
    std::this_thread::sleep_for(interval);
  }
}

}  // namespace

void StartSampler() {
  const int seconds = static_cast<int>(GetSettings().sample_seconds.Get());
  if (seconds <= 0) return;
  std::thread([seconds] { Run(seconds); }).detach();
}

}  // namespace nhllegacy
