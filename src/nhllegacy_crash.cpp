// nhllegacy - crash dumps.
//
// On a crash that would end the game, this writes nhllegacy_crash_<yyyyMMdd-HHmmss>.dmp beside
// the log file in use (logs\ next to the exe, as the launcher lays a release out, or wherever
// app.log_root points), then shows a box that says where the log and the dump are and how to send
// them: the launcher's Report a problem packs the newest *.dmp in logs\ with the logs, and so does
// Share Logs in a test package. The SDK's report (the exception, registers and backtrace) still
// goes in the log first.
//
// How it chains onto the SDK's crash reporter (rexbase, crash_win.cpp), which rex::Init installs
// before OnInit installs this:
// - Unhandled exceptions. Windows calls the process's unhandled-exception filter only for an
//   exception nothing took: the SDK's vectored handler (guest MMIO and watched pages, which it
//   resumes) runs first, then every SEH scope and catch on the stack (the recompiled code's
//   REX_SEH_TRY scopes rethrow what they don't handle). So this filter, set over the SDK's with
//   SetUnhandledExceptionFilter, sees only crashes that end the process. A vectored handler would
//   see every exception first, handled or not. The filter calls the SDK's first (the log gets the
//   report even if the dump fails, and the SDK holds a second crashing thread there), then dumps,
//   shows the box and ends the process with the exception's code, so Windows Error Reporting adds
//   no window of its own. A stack overflow is dumped before the SDK's report, which needs stack.
// - C++ exceptions nothing caught pass through the SDK's filter to the CRT's, which calls
//   std::terminate; the SDK's terminate handler logs the exception and calls abort.
// - abort (std::terminate, failed checks, pure virtual calls): the SDK's SIGABRT handler logs it.
//   This one, set over it with std::signal, calls it first, then dumps. After an uncaught C++
//   exception the dump's exception record is the throw's.
// - A C runtime function given a bad argument: the CRT ends the process at once (__fastfail) with
//   no report, so its invalid-parameter handler dumps first.
// Not covered: __fastfail itself (stack buffer overruns, heap corruption) ends the process in
// the kernel without a handler; with a debugger attached the debugger gets the crash instead.
//
// A thread made at install writes the dump: the crashing thread may have no stack left, and
// dbghelp can't walk the thread that calls it. The same thread then logs where the dump went and
// shows the box. The dump holds every thread's stack and registers, the memory those stacks point
// to and the module list, not the guest's memory: about 1 MB, written in 70-190 ms (docs/LOG.md
// 2026-12-20).
// The box never shows in autoplay runs, without a window or with crash_box off; the dump is
// written in every case.

#include "nhllegacy_crash.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/logging/logger.h>
#include <rex/platform/file.h>
#include <rex/ui/ui_system.h>

#include "nhllegacy_autoplay.h"
#include "nhllegacy_settings.h"

#pragma comment(lib, "dbghelp.lib")

namespace fs = std::filesystem;

namespace nhllegacy {
namespace {

constexpr DWORD kCppException = 0xE06D7363;
// What abort reports to Windows, and the exit code it ends the process with.
constexpr DWORD kAbortCode = STATUS_FATAL_APP_EXIT;
constexpr UINT kAbortExitCode = 3;
// A dump that takes longer is given up on, and the process ends.
constexpr DWORD kDumpTimeoutMs = 120000;
// The writer's log line waits this long for the SDK's report; the crashing thread waits this long
// for the line, and shows no box if it doesn't come (the logger is stuck).
constexpr DWORD kLogTimeoutMs = 5000;
// Dumps kept in the folder, with the next crash's.
constexpr size_t kDumpsKept = 5;
constexpr std::wstring_view kDumpPrefix = L"nhllegacy_crash_";
// Every thread's stack, registers and times, the memory the stacks point to, the module list, and
// the list of memory regions (so !address can tell whether a faulting guest address was mapped):
// what a debugger needs to show each thread's calls and locals, about 1 MB. Not the guest's
// memory (gigabytes) nor the modules' globals (MiniDumpWithDataSegs, +40 MB).
constexpr MINIDUMP_TYPE kDumpType = static_cast<MINIDUMP_TYPE>(
    MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithUnloadedModules |
    MiniDumpWithFullMemoryInfo | MiniDumpIgnoreInaccessibleMemory);

// Set at install, read at the crash.
std::wstring g_folder;    // where the dump goes: the log's folder
std::wstring g_log_file;  // the log in use, or empty with no log file
std::string g_comment;    // the dump's comment: the build and the log
MINIDUMP_TYPE g_dump_type = kDumpType;
bool g_box = true;
LPTOP_LEVEL_EXCEPTION_FILTER g_previous_filter = nullptr;
_crt_signal_t g_previous_abort = SIG_DFL;
// Manual-reset events: the crashing thread sets start and reported, the writer the rest.
HANDLE g_start = nullptr;
HANDLE g_written = nullptr;
HANDLE g_reported = nullptr;
HANDLE g_logged = nullptr;
HANDLE g_done = nullptr;
DWORD g_writer_id = 0;

// The crash, from the thread that claimed it.
std::atomic<DWORD> g_owner{0};
EXCEPTION_POINTERS* g_pointers = nullptr;
DWORD g_thread = 0;
const char* g_what = nullptr;  // a line for the log when the SDK writes no report

// The result, from the writer.
wchar_t g_dump[MAX_PATH * 2] = {};
bool g_dump_ok = false;
DWORD g_dump_error = 0;
std::uint64_t g_dump_bytes = 0;
std::int64_t g_dump_ms = 0;

// An uncaught C++ exception on its way to std::terminate and abort.
thread_local EXCEPTION_POINTERS* t_cpp_exception = nullptr;

std::string Utf8(std::wstring_view text) {
  if (text.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                    nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(std::max(n, 0)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n,
                      nullptr, nullptr);
  return out;
}

std::string PathText(const fs::path& path) { return Utf8(std::wstring_view(path.native())); }

std::wstring_view FileName(std::wstring_view path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring_view::npos ? path : path.substr(slash + 1);
}

// The log file the SDK opened: log.file_name when that is a full path, else the highest-numbered
// <name>_<run>.log in the log folder (the SDK opens the run after the highest there).
fs::path LogFileInUse(const fs::path& log_root, std::string_view app_name) {
  rex::Logger& logger = rex::GetLogger();
  if (!logger.file.Get()) return {};
  const std::string file_name = logger.file_name.Get();
  if (const fs::path named(file_name); named.is_absolute()) return named;
  const std::string prefix = (file_name.empty() ? std::string(app_name) : file_name) + "_";
  fs::path found;
  int highest = 0;
  std::error_code ec;
  for (const fs::directory_entry& entry : fs::directory_iterator(log_root, ec)) {
    const fs::path& path = entry.path();
    if (path.extension() != ".log") continue;
    const std::string stem = PathText(path.stem());
    if (!stem.starts_with(prefix)) continue;
    std::string_view digits(stem);
    digits.remove_prefix(prefix.size());
    digits = digits.substr(0, digits.find('.'));
    int run = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), run);
    if (error != std::errc() || end != digits.data() + digits.size()) continue;
    if (run > highest) {
      highest = run;
      found = path;
    }
  }
  return found;
}

// Keeps the newest dumps: each is several MB, and a report takes only the newest.
void PruneDumps(const fs::path& folder) {
  std::vector<fs::path> dumps;
  std::error_code ec;
  for (const fs::directory_entry& entry : fs::directory_iterator(folder, ec)) {
    const std::wstring name = entry.path().filename().native();
    if (name.starts_with(kDumpPrefix) && entry.path().extension() == ".dmp") {
      dumps.push_back(entry.path());
    }
  }
  if (dumps.size() < kDumpsKept) return;
  std::sort(dumps.begin(), dumps.end());  // the names sort by time
  for (size_t i = 0; i + kDumpsKept - 1 < dumps.size(); ++i) {
    if (fs::remove(dumps[i], ec)) {
      REXLOG_INFO("nhllegacy: removed the old crash dump {} (the newest {} are kept)",
                  PathText(dumps[i].filename()), kDumpsKept);
    }
  }
}

std::string BuildName() {
  std::string build = "development build";
  if (std::ifstream file(rex::platform::GetExecutableFolder() / "build-id.txt"); file) {
    std::getline(file, build);
  }
  return build;
}

// ---- the writer thread ---------------------------------------------------------------------

// A fault inside dbghelp fails the dump instead of ending the writer. No C++ objects here: a
// function with __try can't unwind them.
BOOL WriteDumpGuarded(HANDLE file, MINIDUMP_EXCEPTION_INFORMATION* exception,
                      MINIDUMP_USER_STREAM_INFORMATION* streams) {
  __try {
    return MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, g_dump_type,
                             exception, streams, nullptr);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    SetLastError(GetExceptionCode());
    return FALSE;
  }
}

void WriteDump() {
  SYSTEMTIME now;
  GetLocalTime(&now);
  _snwprintf_s(g_dump, _TRUNCATE, L"%ls\\%ls%04u%02u%02u-%02u%02u%02u.dmp", g_folder.c_str(),
             kDumpPrefix.data(), now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
             now.wSecond);
  const auto start = std::chrono::steady_clock::now();
  const HANDLE file = CreateFileW(g_dump, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    g_dump_error = GetLastError();
    return;
  }
  MINIDUMP_EXCEPTION_INFORMATION exception{g_thread, g_pointers, FALSE};
  MINIDUMP_USER_STREAM comment{CommentStreamA, static_cast<ULONG>(g_comment.size() + 1),
                               g_comment.data()};
  MINIDUMP_USER_STREAM_INFORMATION streams{1, &comment};
  g_dump_ok = WriteDumpGuarded(file, g_pointers ? &exception : nullptr, &streams) != FALSE;
  if (!g_dump_ok) g_dump_error = GetLastError();
  LARGE_INTEGER size{};
  if (GetFileSizeEx(file, &size)) g_dump_bytes = static_cast<std::uint64_t>(size.QuadPart);
  CloseHandle(file);
  g_dump_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - start)
                  .count();
  // A dump cut short opens in no debugger.
  if (!g_dump_ok) DeleteFileW(g_dump);
}

void LogDump() {
  if (g_what) REXLOG_ERROR("nhllegacy: crash: {}", g_what);
  if (g_dump_ok) {
    REXLOG_ERROR("nhllegacy: crash dump {} ({:.1f} MB, written in {} ms){}", Utf8(g_dump),
                 g_dump_bytes / (1024.0 * 1024.0), g_dump_ms,
                 g_box ? "" : "; no crash box (autoplay, no window, or crash_box off)");
  } else {
    REXLOG_ERROR("nhllegacy: crash dump {} failed: error {:#x}", Utf8(g_dump), g_dump_error);
  }
  rex::GetLogger().Flush();
}

void ShowBox() {
  static wchar_t text[4096];
  const std::wstring_view log = FileName(g_log_file);
  const std::wstring_view dump = FileName(g_dump);
  if (g_dump_ok && !log.empty()) {
    _snwprintf_s(text, _TRUNCATE,
               L"NHL Legacy has crashed.\n\n"
               L"Its log and a crash dump are in\n%ls\n\n    %.*ls\n    %.*ls\n\n"
               L"To report the crash, send both files: in the launcher, Report a problem packs "
               L"them for you. In a test build, run Share Logs, next to the game.",
               g_folder.c_str(), static_cast<int>(log.size()), log.data(),
               static_cast<int>(dump.size()), dump.data());
  } else if (g_dump_ok) {
    _snwprintf_s(text, _TRUNCATE,
               L"NHL Legacy has crashed.\n\n"
               L"A crash dump is in\n%ls\n\n    %.*ls\n\n"
               L"To report the crash, send it: in the launcher, Report a problem packs it for "
               L"you. In a test build, run Share Logs, next to the game.",
               g_folder.c_str(), static_cast<int>(dump.size()), dump.data());
  } else {
    _snwprintf_s(text, _TRUNCATE,
               L"NHL Legacy has crashed.\n\n"
               L"Its log is in\n%ls\n\n    %.*ls\n\n"
               L"(The crash dump could not be written: error 0x%08lX.)\n\n"
               L"To report the crash, send the log: in the launcher, Report a problem packs it "
               L"for you. In a test build, run Share Logs, next to the game.",
               g_folder.c_str(), static_cast<int>(log.size()), log.data(), g_dump_error);
  }
  MessageBoxW(nullptr, text, L"NHL Legacy",
              MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

DWORD WINAPI Writer(void*) {
  WaitForSingleObject(g_start, INFINITE);
  WriteDump();
  SetEvent(g_written);
  // After the SDK's report, so the log reads in order.
  WaitForSingleObject(g_reported, kLogTimeoutMs);
  LogDump();
  SetEvent(g_logged);
  if (g_box) ShowBox();
  SetEvent(g_done);
  return 0;
}

// ---- the crashing thread -------------------------------------------------------------------

enum class Claim { kThis, kAgain, kOther };

// The first thread to get here owns the crash.
Claim ClaimCrash() {
  DWORD expected = 0;
  const DWORD self = GetCurrentThreadId();
  if (g_owner.compare_exchange_strong(expected, self)) return Claim::kThis;
  return expected == self ? Claim::kAgain : Claim::kOther;
}

// Another thread owns the crash and ends the process.
[[noreturn]] void Park() {
  for (;;) Sleep(INFINITE);
}

LONG CallPreviousFilter(EXCEPTION_POINTERS* pointers) {
  return g_previous_filter ? g_previous_filter(pointers) : EXCEPTION_CONTINUE_SEARCH;
}

// Hands the crash to the writer and waits for it.
void BeginDump(EXCEPTION_POINTERS* pointers) {
  g_pointers = pointers;
  g_thread = GetCurrentThreadId();
  SetEvent(g_start);
  WaitForSingleObject(g_written, kDumpTimeoutMs);
}

// Lets the writer log the dump and show the box, and waits until the box is closed.
void EndDump() {
  SetEvent(g_reported);
  if (WaitForSingleObject(g_logged, kLogTimeoutMs) != WAIT_OBJECT_0) return;
  WaitForSingleObject(g_done, INFINITE);
}

LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* pointers) {
  const DWORD code = pointers->ExceptionRecord->ExceptionCode;
  if (code == kCppException) {
    // On to std::terminate and abort, where OnAbort dumps it with this record.
    t_cpp_exception = pointers;
    const LONG next = CallPreviousFilter(pointers);
    t_cpp_exception = nullptr;
    return next;
  }
  if (code == EXCEPTION_STACK_OVERFLOW) {
    // The dump first: the SDK's report needs stack this thread may not have.
    switch (ClaimCrash()) {
      case Claim::kThis:
        break;
      case Claim::kAgain:
        return CallPreviousFilter(pointers);
      case Claim::kOther:
        Park();
    }
    BeginDump(pointers);
    CallPreviousFilter(pointers);
    EndDump();
    return EXCEPTION_EXECUTE_HANDLER;
  }
  // The SDK's report: it returns on the thread that reports, and holds any other there.
  const LONG next = CallPreviousFilter(pointers);
  switch (ClaimCrash()) {
    case Claim::kThis:
      break;
    case Claim::kAgain:
      return next;  // a crash in this handler: let the process end
    case Claim::kOther:
      Park();
  }
  BeginDump(pointers);
  EndDump();
  // Ends the process with the exception's code, without Windows Error Reporting's window.
  return EXCEPTION_EXECUTE_HANDLER;
}

// The registers of the frame that calls RtlCaptureContext, as an exception record for the dump.
// That frame must stay live while the dump is written: the handler captures into its own.
struct HereRecord {
  CONTEXT context;
  EXCEPTION_RECORD record;
  EXCEPTION_POINTERS pointers;
};

void FillRecord(HereRecord& here, DWORD code) {
  here.record = {};
  here.record.ExceptionCode = code;
  here.record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
  here.record.ExceptionAddress = reinterpret_cast<void*>(here.context.Rip);
  here.pointers = {&here.record, &here.context};
}

void __cdecl OnAbort(int signal) {
  // The SDK's report: it returns at once when its terminate handler already wrote one.
  if (g_previous_abort != SIG_DFL && g_previous_abort != SIG_IGN && g_previous_abort != SIG_ERR) {
    g_previous_abort(signal);
  }
  switch (ClaimCrash()) {
    case Claim::kThis:
      break;
    case Claim::kAgain:
      return;
    case Claim::kOther:
      Park();
  }
  HereRecord here{};
  RtlCaptureContext(&here.context);
  FillRecord(here, kAbortCode);
  BeginDump(t_cpp_exception ? t_cpp_exception : &here.pointers);
  EndDump();
  TerminateProcess(GetCurrentProcess(), kAbortExitCode);
}

void __cdecl OnInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int,
                                uintptr_t) {
  // The writer's own: the function returns its error, and the writer goes on.
  if (GetCurrentThreadId() == g_writer_id) return;
  switch (ClaimCrash()) {
    case Claim::kThis:
      break;
    case Claim::kAgain:
      TerminateProcess(GetCurrentProcess(), STATUS_INVALID_CRUNTIME_PARAMETER);
      return;
    case Claim::kOther:
      Park();
  }
  // The SDK writes no report for this one.
  g_what = "a C runtime function was given an invalid argument (the dump's stack shows which)";
  SetEvent(g_reported);
  HereRecord here{};
  RtlCaptureContext(&here.context);
  FillRecord(here, STATUS_INVALID_CRUNTIME_PARAMETER);
  BeginDump(&here.pointers);
  EndDump();
  TerminateProcess(GetCurrentProcess(), STATUS_INVALID_CRUNTIME_PARAMETER);
}

// ---- the test crash ------------------------------------------------------------------------

// Read when the test crash is due, so the compiler can't tell it's null.
volatile std::uintptr_t g_test_crash_address = 0;
std::atomic<bool> g_guest_crash_due{false};
std::string g_test_crash;
unsigned g_test_crash_seconds = 10;
rex::ui::IUISystem* g_test_crash_ui = nullptr;

__declspec(noinline) void TestCrashMain() {
  *reinterpret_cast<volatile std::uint32_t*>(g_test_crash_address) = 0x0BADC0DE;
}

__declspec(noinline) void TestCrashWorker() {
  *reinterpret_cast<volatile std::uint32_t*>(g_test_crash_address) = 0x0BADC0DE;
}

__declspec(noinline) void TestCrashGuest() {
  *reinterpret_cast<volatile std::uint32_t*>(g_test_crash_address) = 0x0BADC0DE;
}

// Recurses until the stack runs out: a page a call, and the add after the call keeps it a call.
__declspec(noinline) int TestCrashStack(int depth) {
  volatile char page[4096];
  page[0] = static_cast<char>(depth);
  return TestCrashStack(depth + 1) + page[0];
}

// A thread of its own (not std::thread, whose wrapper calls std::terminate itself), so a C++
// exception thrown here goes the way an uncaught one does in the game: to the filter.
DWORD WINAPI TestCrashThread(void*) {
  SetThreadDescription(GetCurrentThread(), L"nhllegacy test crash");
  while (!GuestHasSwapped()) Sleep(100);
  Sleep(g_test_crash_seconds * 1000);
  const std::string& kind = g_test_crash;
  REXLOG_WARN("nhllegacy: test crash: {} (--nhllegacy.test_crash)", kind);
  rex::GetLogger().Flush();
  if (kind == "main") {
    g_test_crash_ui->PostTask([] { TestCrashMain(); });
  } else if (kind == "guest") {
    g_guest_crash_due.store(true, std::memory_order_relaxed);
  } else if (kind == "worker") {
    TestCrashWorker();
  } else if (kind == "stack") {
    TestCrashStack(0);
  } else if (kind == "abort") {
    std::abort();
  } else if (kind == "throw") {
    throw std::runtime_error("test crash (--nhllegacy.test_crash=throw)");
  }
  return 0;
}

}  // namespace

bool InstallCrashHandler(const fs::path& log_root, std::string_view app_name, bool box) {
  static bool installed = false;
  if (installed) return true;
  std::error_code ec;
  const fs::path log_file = LogFileInUse(log_root, app_name);
  fs::path folder = log_file.empty() ? log_root : log_file.parent_path();
  fs::create_directories(folder, ec);
  if (fs::path full = fs::absolute(folder, ec); !ec) folder = full.lexically_normal();
  folder.make_preferred();
  g_folder = folder.native();
  while (g_folder.size() > 3 && (g_folder.back() == L'\\' || g_folder.back() == L'/')) {
    g_folder.pop_back();
  }
  g_log_file = log_file.empty() ? std::wstring() : (folder / log_file.filename()).native();
  g_box = box;
  if (const std::uint32_t flags = GetSettings().crash_dump_flags.Get(); flags != 0) {
    g_dump_type = static_cast<MINIDUMP_TYPE>(flags);
  }
  g_comment = std::format("NHL Legacy ({}), log {}", BuildName(),
                          log_file.empty() ? std::string("off") : PathText(log_file.filename()));
  PruneDumps(folder);

  for (HANDLE* event : {&g_start, &g_written, &g_reported, &g_logged, &g_done}) {
    *event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!*event) {
      REXLOG_ERROR("nhllegacy: no crash dumps: CreateEvent failed ({:#x})", GetLastError());
      return false;
    }
  }
  const HANDLE writer = CreateThread(nullptr, 0, Writer, nullptr, 0, &g_writer_id);
  if (!writer) {
    REXLOG_ERROR("nhllegacy: no crash dumps: the writer thread didn't start ({:#x})",
                 GetLastError());
    return false;
  }
  SetThreadDescription(writer, L"nhllegacy crash dump writer");
  CloseHandle(writer);

  // Over the SDK's, which this calls: it is installed by now (rex::Init).
  g_previous_filter = SetUnhandledExceptionFilter(OnUnhandledException);
  if (const _crt_signal_t previous = std::signal(SIGABRT, OnAbort); previous != SIG_ERR) {
    g_previous_abort = previous;
  }
  // Unless one is set already (nothing in the SDK sets one).
  if (!_get_invalid_parameter_handler()) _set_invalid_parameter_handler(OnInvalidParameter);
  installed = true;
  REXLOG_INFO("nhllegacy: crash dumps go in {} with the log ({}); crash box {}", Utf8(g_folder),
              log_file.empty() ? std::string("no log file") : PathText(log_file.filename()),
              box ? "on" : "off");
  return true;
}

void StartTestCrash(rex::ui::IUISystem* ui) {
  static bool started = false;  // a title restart launches again
  std::string kind = GetSettings().test_crash.Get();
  if (kind.empty() || started) return;
  started = true;
  if (const size_t colon = kind.find(':'); colon != std::string::npos) {
    const std::string_view seconds = std::string_view(kind).substr(colon + 1);
    std::from_chars(seconds.data(), seconds.data() + seconds.size(), g_test_crash_seconds);
    kind.resize(colon);
  }
  if (kind != "main" && kind != "worker" && kind != "guest" && kind != "stack" && kind != "abort" &&
      kind != "throw") {
    REXLOG_ERROR("nhllegacy: test_crash={} isn't main, worker, guest, stack, abort or throw", kind);
    return;
  }
  if (kind == "main" && !ui) {
    REXLOG_ERROR("nhllegacy: test_crash=main needs the UI, which runs the main thread");
    return;
  }
  g_test_crash = kind;
  g_test_crash_ui = ui;
  REXLOG_WARN("nhllegacy: test crash ({}) due {} s after the game's first frame", kind,
              g_test_crash_seconds);
  if (const HANDLE thread = CreateThread(nullptr, 0, TestCrashThread, nullptr, 0, nullptr)) {
    CloseHandle(thread);
  }
}

void TestCrashOnGuestSwap() {
  if (g_guest_crash_due.load(std::memory_order_relaxed)) [[unlikely]] {
    TestCrashGuest();
  }
}

}  // namespace nhllegacy
