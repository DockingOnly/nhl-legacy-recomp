// nhllegacy - a small in-process sampling profiler (--nhllegacy.sample_seconds).
//
// Every 2 ms it suspends each of the process's other threads, reads its context, unwinds the
// host stack with the x64 unwind tables, and records the first three recompiled guest functions
// (sub_XXXXXXXX) on it, plus whether the thread was inside a wait (its innermost frame outside
// nhllegacy.exe). Every sample_seconds it logs the most frequent stacks per thread and starts
// again. Guest functions are host functions here, so a host unwind sees the guest call chain.
//
// Diagnostic only: suspending every thread 500 times a second slows the game a little.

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

void Run(int seconds) {
  SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(GetCurrentProcess(), nullptr, TRUE);
  const Module exe = ExeModule();
  const DWORD self = GetCurrentThreadId();
  std::unordered_map<uintptr_t, std::string> names;

  // (thread id, waiting, f0, f1, f2) -> samples, where f* are exe-relative return addresses
  // resolved to function starts.
  using Key = std::tuple<DWORD, bool, uintptr_t, uintptr_t, uintptr_t>;
  std::map<Key, uint32_t> counts;
  std::unordered_map<DWORD, std::string> thread_names;
  std::unordered_map<DWORD, uint32_t> thread_samples;
  auto window_start = std::chrono::steady_clock::now();

  for (;;) {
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
      if (!thread_names.contains(id)) {
        const std::wstring w = ThreadName(thread);
        thread_names[id] = std::string(w.begin(), w.end());
      }
      if (SuspendThread(thread) == static_cast<DWORD>(-1)) {
        CloseHandle(thread);
        continue;
      }
      CONTEXT context{};
      context.ContextFlags = CONTEXT_FULL;
      std::array<uintptr_t, 3> frames{};
      size_t found = 0;
      bool waiting = false;
      if (GetThreadContext(thread, &context)) {
        waiting = !(context.Rip >= exe.start && context.Rip < exe.end);
        for (int depth = 0; depth < 64 && context.Rip && found < frames.size(); ++depth) {
          const uintptr_t rip = context.Rip;
          if (rip >= exe.start && rip < exe.end) {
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
      CloseHandle(thread);
      if (found) {
        ++counts[{id, waiting, frames[0], frames[1], frames[2]}];
        ++thread_samples[id];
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
      counts.clear();
      thread_samples.clear();
      window_start = std::chrono::steady_clock::now();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

}  // namespace

void StartSampler() {
  const int seconds = static_cast<int>(GetSettings().sample_seconds.Get());
  if (seconds <= 0) return;
  std::thread([seconds] { Run(seconds); }).detach();
}

}  // namespace nhllegacy
