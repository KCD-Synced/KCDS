// Standalone Windows test. Build this translation unit with the browser dependencies
// so the test can drive creation and message dispatch separately on the UI thread.
#include "../web_host.cpp"

#include <cstdlib>
#include <filesystem>

#include "kcd2s/testkit.hpp"

namespace kcds::web {
namespace {

struct SuppressErrorDialogs {
  SuppressErrorDialogs() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    DWORD previous = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX,
                       &previous);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  }
};

const SuppressErrorDialogs suppress_error_dialogs;

struct TempCacheDir {
  std::wstring path;
  explicit TempCacheDir(std::wstring p) : path(std::move(p)) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
  }
  ~TempCacheDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

}  // namespace

KCD2S_TEST(view_lifetime, draw_keeps_handles_until_the_last_snapshot) {
  ViewFrame frame;
  frame.textures = std::make_shared<FrameTextures>();
  const HANDLE handle = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  KCD2S_CHECK(handle != nullptr);
  frame.textures->slots[0].handle = handle;
  {
    const ViewFrame drawing = frame;
    frame.textures = std::make_shared<FrameTextures>();
    frame.textures.reset();
    DWORD flags = 0;
    KCD2S_CHECK(GetHandleInformation(handle, &flags));
  }
  DWORD flags = 0;
  KCD2S_CHECK(!GetHandleInformation(handle, &flags));
}

KCD2S_TEST(view_lifetime, closing_during_creation_does_not_adopt_a_reused_number) {
  CefMainArgs args(GetModuleHandleW(nullptr));
  wchar_t executable[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, executable, MAX_PATH);
  const std::wstring path(executable);
  CefSettings config;
  CefString(&config.browser_subprocess_path) =
      path.substr(0, path.find_last_of(L'\\') + 1) + L"kcds-web-helper.exe";
  wchar_t library[MAX_PATH] = {};
  GetModuleFileNameW(GetModuleHandleW(L"libcef.dll"), library, MAX_PATH);
  const std::wstring runtime(library);
  const auto folder = runtime.substr(0, runtime.find_last_of(L'\\'));
  CefString(&config.resources_dir_path) = folder;
  CefString(&config.locales_dir_path) = folder + L"\\locales";
  CefString(&config.locale) = "en-US";
  config.no_sandbox = true;
  config.windowless_rendering_enabled = true;
  wchar_t temp[MAX_PATH] = {};
  GetTempPathW(MAX_PATH, temp);
  TempCacheDir cache_dir(std::wstring(temp) + L"kcds-web-test-" +
                         std::to_wstring(GetCurrentProcessId()));
  config.log_severity = LOGSEVERITY_WARNING;
  CefString(&config.root_cache_path) = cache_dir.path;
  CefString(&config.cache_path) = cache_dir.path + L"\\profile";
  CefString(&config.log_file) = cache_dir.path + L"\\cef.log";
  const bool initialized = CefInitialize(args, config, nullptr, nullptr);
  KCD2S_CHECK(initialized);
  if (!initialized) {
    return;
  }

  // Dispatch no messages between the create request, removal and replacement.
  auto old = std::make_shared<View>();
  old->id = 1;
  old->url = "about:blank";
  views[1] = old;
  create_browser_task(old);
  KCD2S_CHECK(destroy_view(1));
  auto removed = std::make_shared<View>();
  removed->id = 2;
  removed->url = "about:blank";
  views[2] = removed;
  create_browser_task(removed);
  KCD2S_CHECK(destroy_view(2));
  auto replacement = std::make_shared<View>();
  replacement->id = 1;
  views[1] = replacement;
  input_view = 1;
  KCD2S_CHECK(live_cef_objects.load() > 0);
  auto deadline = GetTickCount64() + 10000;
  while (live_cef_objects.load() && GetTickCount64() < deadline) {
    CefDoMessageLoopWork();
    Sleep(1);
  }
  KCD2S_CHECK_EQ(live_cef_objects.load(), 0);
  KCD2S_CHECK(!replacement->browser);
  KCD2S_CHECK_EQ(focused_view(), 1);
  KCD2S_CHECK(take_messages().empty());
  KCD2S_CHECK(destroy_view(1));
  // A browser can also close itself while it still owns the view.
  auto active = std::make_shared<View>();
  active->id = 3;
  active->url = "about:blank";
  active->origin = "null";
  active->options.visible = false;
  views[3] = active;
  input_view = 3;
  create_browser_task(active);
  deadline = GetTickCount64() + 10000;
  while (!active->browser && GetTickCount64() < deadline) {
    CefDoMessageLoopWork();
    Sleep(1);
  }
  KCD2S_CHECK(active->browser != nullptr);
  if (active->browser) {
    post_close(active->browser);
  }
  deadline = GetTickCount64() + 10000;
  while (live_cef_objects.load() && GetTickCount64() < deadline) {
    CefDoMessageLoopWork();
    Sleep(1);
  }
  KCD2S_CHECK(!active->browser);
  KCD2S_CHECK_EQ(focused_view(), 0);
  KCD2S_CHECK(!find_view(3));
  // Calling CefShutdown() with live CEF objects triggers a fatal CHECK breakpoint in libcef.
  KCD2S_CHECK_EQ(live_cef_objects.load(), 0);
  if (live_cef_objects.load() == 0 && !active->browser) {
    CefShutdown();
  }
}

KCD2S_TEST(view_lifetime, paint_owns_the_frame_before_returning_to_the_pool) {
  ComPtr<ID3D11Device> device;
  const auto result =
      D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &cef_context);
  KCD2S_CHECK(SUCCEEDED(result));
  if (!device) {
    return;
  }
  KCD2S_CHECK(protect_context(device.Get()));
  KCD2S_CHECK(SUCCEEDED(device.As(&cef_device)));
  FrameTextures pool;
  CefTexture& source = pool.slots[0];
  KCD2S_CHECK(make_texture(source, 2, 2));
  if (!source.handle) {
    return;
  }
  auto view = std::make_shared<View>();
  view->id = 4;
  views[4] = view;
  CefRefPtr<ViewClient> client = new ViewClient(view);
  CefAcceleratedPaintInfo info{};
  info.shared_texture_handle = source.handle;
  const unsigned pixels[] = {7, 7, 7, 7};
  const unsigned cleared[4] = {};
  cef_context->UpdateSubresource(source.texture.Get(), 0, nullptr, pixels, 8, 0);
  present_cannot_share.store(true);
  client->OnAcceleratedPaint(nullptr, PET_VIEW, {}, info);
  cef_context->UpdateSubresource(source.texture.Get(), 0, nullptr, cleared, 8, 0);
  cef_context->Flush();
  const auto deadline = GetTickCount64() + 3000;
  while (!any_visible() && GetTickCount64() < deadline) {
    Sleep(1);
  }
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    KCD2S_CHECK(view->frame.pixels && view->frame.pixels->at(0) == 7);
  }
  client = nullptr;
  KCD2S_CHECK(destroy_view(4));
  KCD2S_CHECK(prepare_unload());
}

}  // namespace kcds::web
