// nhllegacy - screenshots of the window as the player sees it, the PC overlays included.
//
// F12 (ui.bind.screenshot) saves one to Pictures\NHL Legacy and says where in a toast. The
// autoplay route's `winshot <name>` step takes the same picture into the run's folder, so a test
// can show the toasts and panels a frontbuffer shot (`shot`) can't: those read the game's own
// frame from guest memory, before the overlays are drawn.
//
// The picture comes from PrintWindow with PW_RENDERFULLCONTENT, which asks the compositor for the
// window's content (it works with the window behind others; LOG 2026-12-12), and is written as
// PNG through WIC. Exclusive fullscreen may give a black picture.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <wincodec.h>

#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/ui/ui_system.h>

#include <dock/rex13/dock_toasts.h>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace fs = std::filesystem;

namespace nhllegacy {
namespace {

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

struct WindowSearch {
  DWORD pid;
  HWND best = nullptr;
  LONG area = 0;
};

BOOL CALLBACK OnWindow(HWND hwnd, LPARAM param) {
  auto* find = reinterpret_cast<WindowSearch*>(param);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != find->pid || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
  RECT r{};
  GetClientRect(hwnd, &r);
  const LONG area = (r.right - r.left) * (r.bottom - r.top);
  if (area > find->area) {
    find->area = area;
    find->best = hwnd;
  }
  return TRUE;
}

template <typename T>
struct Com {
  T* p = nullptr;
  ~Com() {
    if (p) p->Release();
  }
  T** operator&() { return &p; }
  T* operator->() const { return p; }
};

bool WritePng(const fs::path& path, const std::vector<uint8_t>& bgra, UINT w, UINT h,
              std::string* error) {
  const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  struct Uninit {
    bool on;
    ~Uninit() {
      if (on) CoUninitialize();
    }
  } uninit{SUCCEEDED(init)};
  Com<IWICImagingFactory> factory;
  Com<IWICStream> stream;
  Com<IWICBitmapEncoder> encoder;
  Com<IWICBitmapFrameEncode> frame;
  // BGRA is one of PNG's own formats; asked for another, the encoder picks the nearest (24-bit
  // BGR for BGR) and WritePixels then reads the buffer as that.
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory));
  if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
  if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
  if (SUCCEEDED(hr)) hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
  if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.p, WICBitmapEncoderNoCache);
  if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
  if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
  if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
  if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
  if (SUCCEEDED(hr) && !IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) hr = E_UNEXPECTED;
  if (SUCCEEDED(hr)) {
    hr = frame->WritePixels(h, w * 4, UINT(bgra.size()), const_cast<BYTE*>(bgra.data()));
  }
  if (SUCCEEDED(hr)) hr = frame->Commit();
  if (SUCCEEDED(hr)) hr = encoder->Commit();
  if (FAILED(hr)) {
    if (error) *error = std::format("PNG writing failed (0x{:08X})", unsigned(hr));
    return false;
  }
  return true;
}

}  // namespace

HWND GameWindow() {
  WindowSearch find{GetCurrentProcessId()};
  EnumWindows(OnWindow, reinterpret_cast<LPARAM>(&find));
  return find.best;
}

// The window's client area as the player sees it, into a PNG. Any thread but the window's (it
// sends the window a message and waits).
bool CaptureWindowPng(const fs::path& path, std::string* error) {
  // The window's real pixels: a thread that isn't DPI aware gets a scaled-down client size and
  // captures only its top-left part.
  const DPI_AWARENESS_CONTEXT old_dpi =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  struct RestoreDpi {
    DPI_AWARENESS_CONTEXT old;
    ~RestoreDpi() {
      if (old) SetThreadDpiAwarenessContext(old);
    }
  } restore_dpi{old_dpi};
  HWND hwnd = GameWindow();
  if (!hwnd) {
    if (error) *error = "no game window";
    return false;
  }
  RECT r{};
  GetClientRect(hwnd, &r);
  const int w = r.right - r.left, h = r.bottom - r.top;
  if (w <= 0 || h <= 0) {
    if (error) *error = "the window has no size (minimized?)";
    return false;
  }
  HDC screen = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(screen);
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;  // top down
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  bool ok = false;
  std::vector<uint8_t> pixels;
  if (bmp && bits) {
    HGDIOBJ old = SelectObject(mem, bmp);
    ok = PrintWindow(hwnd, mem, PW_CLIENTONLY | PW_RENDERFULLCONTENT) != FALSE;
    GdiFlush();
    if (ok) {
      const auto* src = static_cast<const uint8_t*>(bits);
      pixels.assign(src, src + size_t(w) * size_t(h) * 4);
      for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 0xFF;  // GDI leaves alpha 0
    }
    SelectObject(mem, old);
  }
  if (bmp) DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  if (!ok) {
    if (error) *error = "PrintWindow failed";
    return false;
  }
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  return WritePng(path, pixels, UINT(w), UINT(h), error);
}

namespace {

constexpr std::string_view kOverlayName = "screenshot";
rex::ui::IUISystem* g_ui = nullptr;
std::atomic<bool> g_busy{false};
std::jthread g_worker;

fs::path PicturesFolder() {
  PWSTR raw = nullptr;
  fs::path out;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &raw))) out = raw;
  CoTaskMemFree(raw);
  return out.empty() ? fs::path() : out / "NHL Legacy";
}

void TakeScreenshot() {
  if (g_busy.exchange(true)) return;
  if (g_worker.joinable()) g_worker.join();
  g_worker = std::jthread([] {
    const fs::path folder = PicturesFolder();
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H-%M-%S", &local);
    fs::path path = folder / std::format("NHL Legacy {}.png", stamp);
    for (int i = 2; fs::exists(path) && i < 100; ++i) {
      path = folder / std::format("NHL Legacy {} ({}).png", stamp, i);
    }
    std::string error;
    if (!folder.empty() && CaptureWindowPng(path, &error)) {
      REXLOG_INFO("nhllegacy: screenshot saved: {}", path.string());
      dock::rex13::ShowNotice({.caption = "Screenshot saved",
                               .text = "Pictures\\NHL Legacy\\" + path.filename().string()});
    } else {
      if (folder.empty()) error = "no Pictures folder";
      REXLOG_WARN("nhllegacy: screenshot not saved: {}", error);
      dock::rex13::ShowNotice({.caption = "Screenshot not saved", .text = error});
    }
    g_busy = false;
  });
}

// Owns the key and is never shown: each press takes a screenshot.
class ScreenshotKey final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO&) override { return true; }
  bool OnToggle() override {
    TakeScreenshot();
    return true;
  }
};

std::unique_ptr<rex::ui::IDialog> CreateKey(rex::ui::IUISystem&) {
  return std::make_unique<ScreenshotKey>();
}

}  // namespace

void InstallScreenshotKey(rex::ui::IUISystem& ui) {
  const rex::ui::OverlayConfig config[] = {
      {kOverlayName, rex::KeyChord{rex::VirtualKey::kF12, rex::KeyModifiers::kNone}, &CreateKey}};
  if (auto result = ui.AddOverlays(config); !result) {
    REXLOG_WARN("nhllegacy: screenshot key not added: {}", result.error().message);
    return;
  }
  g_ui = &ui;
}

void UninstallScreenshotKey() {
  if (g_worker.joinable()) g_worker.join();
  g_ui = nullptr;
}

}  // namespace nhllegacy
