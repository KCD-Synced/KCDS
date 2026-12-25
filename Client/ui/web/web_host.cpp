// Resource web views on CEF; see include/kcds/web/web.hpp.
#include "include/kcds/web/web.hpp"
#include "kcds/loader/kcds_abi.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d2d1_1.h>
#include <d3d11_4.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_2.h>
#include <windowsx.h>
// windowsx.h macros that collide with CEF's DOM API.
#undef GetFirstChild
#undef GetNextSibling
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "include/cef_scheme.h"
#include "include/wrapper/cef_stream_resource_handler.h"
#include "include/wrapper/cef_helpers.h"
#include "above_game.hpp"
#include "frame_slots.hpp"
#include "key_text.hpp"
#include "page_keyboard.hpp"
#include "web_protocol.hpp"
#include "world_screen.hpp"

namespace kcds::web {
namespace {

using Microsoft::WRL::ComPtr;
namespace protocol = kcds::web::protocol;

// ---- shared state ---------------------------------------------------------------------------

struct FrameTextures;
std::uint64_t next_generation = 0;  // under state_mutex, unique across reused view numbers

// The latest frame of a view, written by the CEF frame thread and read by the present thread:
// textures the game's device opens (frame_slots.hpp: the newest of three), or, when Chromium and
// the game draw on different adapters (laptops with two GPUs), the pixels themselves.
struct ViewFrame {
  // A draw snapshot keeps the handles open across resizes and view destruction.
  std::shared_ptr<FrameTextures> textures;
  frame_slots::Slots slots;
  // BGRA, premultiplied, width * 4 bytes a row; only when the frame cannot be shared on the GPU.
  std::shared_ptr<const std::vector<std::uint8_t>> pixels;
  int width = 0;
  int height = 0;
  std::uint64_t generation = 0;  // changes whenever the textures are replaced or new pixels arrive

  // Whether there is a frame to draw: a whole frame in a texture, or pixels.
  bool ready() const {
    return (textures && slots.newest >= 0) || pixels;
  }
};

// A view anchored to a world point (anchor_view).
struct Anchor {
  bool active = false;
  float x = 0;
  float y = 0;
  float z = 0;
  int offset_x = 0;
  int offset_y = 0;
};

// A view drawn on a screen in the world (screen_view, world_screen.hpp).
struct Screen {
  bool active = false;
  world_screen::Corners corners;
  // Drawn into the game's texture of the page's size (a model in the world) instead of over the
  // frame; the corners then only take the mouse.
  bool texture = false;
  // A view of the same owner shown above the page on the same screen (an address bar), its
  // page as wide as this one: the screen's texture is as high as both.
  int bar = 0;
  // The game texture's size, 0 for the page's (with the bar's): the page goes in its top-left.
  int texture_width = 0;
  int texture_height = 0;
  // The transform it was last drawn with, for the mouse on a focused screen; drawn false while it
  // was not drawn (behind the camera, a game menu open).
  bool drawn = false;
  float transform[16] = {};
};

struct View {
  int id = 0;
  Anchor anchor;
  Screen screen;
  std::string owner;
  std::string url;
  std::string origin;  // the locked origin, "null" if the URL lacks one
  ViewOptions options;
  bool offscreen = false;
  ViewFrame frame;
  CefRefPtr<CefBrowser> browser;  // CEF UI thread
  HCURSOR cursor = nullptr;       // the shape the page asked for
  // Whether the page's document finished loading, and since when it has been loading.
  bool document_ready = false;
  std::chrono::steady_clock::time_point load_started = std::chrono::steady_clock::now();
  bool load_overdue = false;  // told so once per load
};

Options settings;
std::mutex state_mutex;
std::map<int, std::shared_ptr<View>> views;
std::vector<std::string> messages;
std::map<std::string, std::vector<InternalMessage>> internal_messages;

bool internal_owner(const std::string& owner) {
  return !owner.empty() && owner[0] == '@';
}
int screen_width = 0;
int screen_height = 0;
// The view camera for anchored views (set_view_camera), under state_mutex.
bool camera_valid = false;
float camera_matrix[12] = {};
float camera_fov = 0;
// Points nearer the camera than this, or behind it, have no place on screen.
constexpr float kNearPlane = 0.01f;
int input_view = 0;
// How long a focused page may take to load before the player gets the mouse and keyboard back
// (a page that never loaded held them, and the player had to quit the game).
constexpr std::chrono::seconds kFocusedLoadGrace{6};
std::atomic<bool> is_ready{false};
std::atomic<bool> has_failed{false};
// The client is about to be unloaded (prepare_unload): no new work starts.
std::atomic<bool> stopping{false};
// Every CEF object of this client: CEF keeps them, and calls into them, until it lets them go, so
// the client is unloaded only once none is left (prepare_unload).
std::atomic<int> live_cef_objects{0};
struct CefLife {
  CefLife() {
    live_cef_objects.fetch_add(1);
  }
  CefLife(const CefLife&) {
    live_cef_objects.fetch_add(1);
  }
  ~CefLife() {
    live_cef_objects.fetch_sub(1);
  }
};
std::atomic<bool> started{false};
std::atomic<LUID> game_adapter{};
std::atomic<bool> game_adapter_known{false};
// The game's device could not open a view's texture (another adapter): frames go through memory.
std::atomic<bool> present_cannot_share{false};

template <typename... Args>
void note(const char* format, Args... args) {
  if (settings.log) {
    settings.log(format, args...);
  }
}

std::shared_ptr<View> find_view(int id) {
  auto found = views.find(id);
  return found == views.end() ? nullptr : found->second;
}

// ---- JSON -----------------------------------------------------------------------------------

std::string json_string(const std::string& text) {
  static constexpr char kPlain[] = "\"\\\n\r\t";
  static constexpr char kLetter[] = "\"\\nrt";
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "\"";
  for (const char character : text) {
    const auto byte = static_cast<unsigned char>(character);
    int named = -1;
    for (int index = 0; index < 5 && named < 0; ++index) {
      if (kPlain[index] == character) {
        named = index;
      }
    }
    if (named >= 0) {
      out.push_back('\\');
      out.push_back(kLetter[named]);
    } else if (byte < 0x20) {
      out += "\\u00";
      out.push_back(kHex[byte >> 4]);
      out.push_back(kHex[byte & 15]);
    } else {
      out.push_back(character);
    }
  }
  return out + "\"";
}

// A JSON object from already encoded "name":value fields.
class JsonObject {
 public:
  JsonObject& field(const char* name, const std::string& text) {
    return raw(name, json_string(text));
  }
  JsonObject& field(const char* name, int number) {
    return raw(name, std::to_string(number));
  }
  JsonObject& flag(const char* name, bool value) {
    return raw(name, value ? "true" : "false");
  }
  JsonObject& raw(const char* name, const std::string& encoded) {
    text_ += text_.empty() ? "{" : ",";
    text_ += json_string(name) + ":" + encoded;
    return *this;
  }
  std::string str() const {
    return text_.empty() ? "{}" : text_ + "}";
  }

 private:
  std::string text_;
};

// Queues a browser* event for the view's owner (state_mutex held).
void queue_event(const View& view, const char* event, JsonObject payload) {
  if (internal_owner(view.owner)) {
    internal_messages[view.owner].push_back({event, std::string(), std::string()});
    return;
  }
  JsonObject message;
  message.field("type", "web-event").field("owner", view.owner).field("event", event);
  message.raw("args", "[" + payload.field("viewId", view.id).str() + "]");
  messages.push_back(message.str());
}

void queue_event(int id, const char* event, JsonObject payload) {
  std::lock_guard<std::mutex> lock(state_mutex);
  auto view = find_view(id);
  if (view) {
    queue_event(*view, event, std::move(payload));
  }
}

// The view that holds the player's input now (state_mutex held): the focused one, unless its page
// has been loading for too long. It gets the input again if its page still finishes.
int view_holding_input() {
  auto view = input_view ? find_view(input_view) : nullptr;
  if (!view || view->document_ready ||
      std::chrono::steady_clock::now() - view->load_started < kFocusedLoadGrace) {
    return input_view;
  }
  if (!view->load_overdue) {
    view->load_overdue = true;
    note("WEB view %d: the focused page has not loaded; the player gets the input back", view->id);
    queue_event(*view, "webViewFailed",
                JsonObject()
                    .field("url", view->url)
                    .field("description", "ERR_TIMED_OUT")
                    .field("errorCode", -7)
                    .flag("isMainFrame", true));
  }
  return 0;
}

// ---- URLs -----------------------------------------------------------------------------------

// scheme://host[:port], or "null" for a URL without an origin.
std::string origin_of(const std::string& url) {
  std::string origin = "null";
  CefURLParts parts;
  if (CefParseURL(url, parts)) {
    const std::string scheme = CefString(&parts.scheme).ToString();
    const std::string host = CefString(&parts.host).ToString();
    if (!scheme.empty() && !host.empty()) {
      const std::string port = CefString(&parts.port).ToString();
      origin = scheme + "://" + host;
      if (!port.empty()) {
        origin.push_back(':');
        origin += port;
      }
    }
  }
  return origin;
}

std::string host_of(const std::string& url) {
  CefURLParts parts;
  if (!CefParseURL(url, parts)) {
    return std::string();
  }
  return CefString(&parts.host).ToString();
}

bool allowed_url(const std::string& url) {
  std::string origin = origin_of(url);
  return origin.rfind("kcds://", 0) == 0 || origin.rfind("https://", 0) == 0 ||
         origin.rfind("http://", 0) == 0;
}

// ---- kcds://resources/<resource>/<path> ---------------------------------------------------------

class FileHandler;

std::mutex file_mutex;
int next_file_request = 1;
std::vector<FileRequest> file_requests;
std::map<int, CefRefPtr<FileHandler>> waiting_files;
// A file the resource runtime has not answered in this time fails its load, so the page reports
// webViewFailed instead of waiting without any event: a runtime that restarts
// or stops drops the requests it was sent.
constexpr int kFileAnswerMs = 30000;
void time_out_file_later(int request_id);

// One kcds:// load: asks the resource runtime for the file and answers once it replied.
class FileHandler : public CefResourceHandler, private CefLife {
 public:
  FileHandler(std::string resource, std::string path)
      : resource_(std::move(resource)), path_(std::move(path)) {
  }

  bool Open(CefRefPtr<CefRequest> request, bool& handle_request,
            CefRefPtr<CefCallback> callback) override {
    (void)request;
    handle_request = false;
    if (resource_.empty() || path_.empty() || path_.find("..") != std::string::npos) {
      handle_request = true;  // malformed: answered at once as a 404
      return true;
    }
    int request_id = 0;
    {
      std::lock_guard<std::mutex> lock(file_mutex);
      callback_ = callback;
      request_id_ = next_file_request++;
      request_id = request_id_;
      waiting_files[request_id_] = this;
      file_requests.push_back({request_id_, resource_, path_});
    }
    // After the lock: the time-out takes file_mutex itself (a second lock on this thread threw and
    // ended the game on CEF's thread).
    time_out_file_later(request_id);
    return true;
  }

  // The runtime's answer (any thread).
  void complete(bool found, std::string bytes) {
    CefRefPtr<CefCallback> callback;
    {
      std::lock_guard<std::mutex> lock(file_mutex);
      found_ = found;
      bytes_ = std::move(bytes);
      callback = callback_;
      callback_ = nullptr;
    }
    if (callback) {
      callback->Continue();
    }
  }

  // No answer in time: the load ends as a 504.
  void time_out() {
    {
      std::lock_guard<std::mutex> lock(file_mutex);
      timed_out_ = true;
    }
    complete(false, std::string());
  }

  const std::string& resource() const {
    return resource_;
  }
  const std::string& path() const {
    return path_;
  }

  void GetResponseHeaders(CefRefPtr<CefResponse> response, int64_t& response_length,
                          CefString& redirect_url) override {
    (void)redirect_url;
    std::lock_guard<std::mutex> lock(file_mutex);
    if (timed_out_) {
      response->SetStatus(504);
      response->SetStatusText("Gateway Timeout");
      response->SetMimeType("text/plain");
      response_length = 0;
      return;
    }
    if (!found_) {
      response->SetStatus(404);
      response->SetStatusText("Not Found");
      response->SetMimeType("text/plain");
      response_length = 0;
      return;
    }
    std::string extension;
    std::size_t dot = path_.rfind('.');
    if (dot != std::string::npos) {
      extension = path_.substr(dot + 1);
    }
    std::string mime = CefGetMimeType(extension).ToString();
    response->SetStatus(200);
    response->SetStatusText("OK");
    response->SetMimeType(mime.empty() ? "application/octet-stream" : mime);
    // An icon is the game's, not a resource's: every page may read it (fetch, a canvas).
    if (resource_ == kIconRequests) {
      response->SetHeaderByName("Access-Control-Allow-Origin", "*", true);
    }
    response_length = static_cast<int64_t>(bytes_.size());
  }

  bool Read(void* data_out, int bytes_to_read, int& bytes_read,
            CefRefPtr<CefResourceReadCallback> callback) override {
    (void)callback;
    std::lock_guard<std::mutex> lock(file_mutex);
    std::size_t left = bytes_.size() - offset_;
    if (!found_ || left == 0) {
      bytes_read = 0;
      return false;
    }
    std::size_t count = std::min(left, static_cast<std::size_t>(bytes_to_read));
    std::memcpy(data_out, bytes_.data() + offset_, count);
    offset_ += count;
    bytes_read = static_cast<int>(count);
    return true;
  }

  void Cancel() override {
    std::lock_guard<std::mutex> lock(file_mutex);
    waiting_files.erase(request_id_);
    callback_ = nullptr;
  }

 private:
  std::string resource_;
  std::string path_;
  int request_id_ = 0;
  CefRefPtr<CefCallback> callback_;
  bool found_ = false;
  bool timed_out_ = false;
  std::string bytes_;
  std::size_t offset_ = 0;

  IMPLEMENT_REFCOUNTING(FileHandler);
};

// kcds://kcds/<path>: the game client's own pages from the ui folder next to the DLL.
class InternalSchemeFactory : public CefSchemeHandlerFactory, private CefLife {
 public:
  CefRefPtr<CefResourceHandler> Create(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                       const CefString& scheme_name,
                                       CefRefPtr<CefRequest> request) override {
    (void)browser;
    (void)frame;
    (void)scheme_name;
    CefURLParts parts;
    std::string path;
    if (CefParseURL(request->GetURL(), parts)) {
      path = CefURIDecode(CefString(&parts.path), true, UU_SPACES).ToString();
    }
    if (path.size() < 2 || path.find("..") != std::string::npos) {
      return not_found();
    }
    std::wstring file = settings.runtime_folder + L"ui";
    for (char character : path) {
      file +=
          character == '/' ? L'\\' : static_cast<wchar_t>(static_cast<unsigned char>(character));
    }
    CefRefPtr<CefStreamReader> stream = CefStreamReader::CreateForFile(file);
    if (!stream) {
      return not_found();
    }
    std::string extension;
    std::size_t dot = path.rfind('.');
    if (dot != std::string::npos) {
      extension = path.substr(dot + 1);
    }
    std::string mime = CefGetMimeType(extension).ToString();
    return new CefStreamResourceHandler(mime.empty() ? "application/octet-stream" : mime, stream);
  }

 private:
  static CefRefPtr<CefResourceHandler> not_found() {
    CefRefPtr<CefStreamReader> empty = CefStreamReader::CreateForData(nullptr, 0);
    return new CefStreamResourceHandler(404, "Not Found", "text/plain", CefResponse::HeaderMap(),
                                        empty);
  }

  IMPLEMENT_REFCOUNTING(InternalSchemeFactory);
};

class ResourceSchemeFactory : public CefSchemeHandlerFactory, private CefLife {
 public:
  CefRefPtr<CefResourceHandler> Create(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                       const CefString& scheme_name,
                                       CefRefPtr<CefRequest> request) override {
    (void)browser;
    (void)frame;
    (void)scheme_name;
    std::string resource;
    std::string file;
    CefURLParts parts;
    if (CefParseURL(request->GetURL(), parts)) {
      // path is "/<resource>/<file path>"
      std::string path = CefURIDecode(CefString(&parts.path), true, UU_SPACES).ToString();
      std::size_t slash = path.size() > 1 && path[0] == '/' ? path.find('/', 1) : std::string::npos;
      if (slash != std::string::npos && slash + 1 < path.size()) {
        resource = path.substr(1, slash - 1);
        file = path.substr(slash + 1);
      }
    }
    return new FileHandler(resource, file);
  }

  IMPLEMENT_REFCOUNTING(ResourceSchemeFactory);
};

// kcds://icons/<kind>/<name>: a picture the game client itself answers (an item's icon), asked
// for as the file "<kind>/<name>.png" of the icons request kind.
class IconSchemeFactory : public CefSchemeHandlerFactory, private CefLife {
 public:
  CefRefPtr<CefResourceHandler> Create(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                       const CefString& scheme_name,
                                       CefRefPtr<CefRequest> request) override {
    (void)browser;
    (void)frame;
    (void)scheme_name;
    std::string path;
    CefURLParts parts;
    if (CefParseURL(request->GetURL(), parts)) {
      path = CefURIDecode(CefString(&parts.path), true, UU_SPACES).ToString();
    }
    if (path.size() > 1 && path[0] == '/') {
      path = path.substr(1);
    }
    const std::string png = ".png";
    if (!path.empty() &&
        (path.size() < png.size() || path.compare(path.size() - png.size(), png.size(), png))) {
      path += png;
    }
    return new FileHandler(kIconRequests, path);
  }

  IMPLEMENT_REFCOUNTING(IconSchemeFactory);
};

// ---- GPU frames (CEF UI thread and the CEF frame thread)
// -----------------------------------------

// The UI thread submits the copy from the borrowed frame. The worker uses the same
// immediate context to publish it or read it back, so serialize context calls on both adapters.
bool protect_context(ID3D11Device* device) {
  ComPtr<ID3D11DeviceContext> context;
  device->GetImmediateContext(&context);
  ComPtr<ID3D11Multithread> protection;
  if (FAILED(context.As(&protection))) {
    return false;
  }
  protection->SetMultithreadProtected(TRUE);
  return true;
}

ComPtr<ID3D11Device1> cef_device;
ComPtr<ID3D11DeviceContext> cef_context;

// A view's frame texture on the CEF side, one of its three (frame_slots.hpp).
struct CefTexture {
  ComPtr<ID3D11Texture2D> texture;
  HANDLE handle = nullptr;
};

struct FrameTextures {
  FrameTextures() = default;
  FrameTextures(const FrameTextures&) = delete;
  FrameTextures& operator=(const FrameTextures&) = delete;

  CefTexture slots[frame_slots::kSlots];

  ~FrameTextures() {
    for (auto& slot : slots) {
      if (slot.handle) {
        CloseHandle(slot.handle);
      }
    }
  }
};

bool ensure_cef_device() {
  if (cef_device) {
    return true;
  }
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIAdapter1> chosen;
  if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && game_adapter_known.load()) {
    const LUID game = game_adapter.load();
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT index = 0; SUCCEEDED(factory->EnumAdapters1(index, &adapter)); ++index) {
      DXGI_ADAPTER_DESC1 description;
      if (SUCCEEDED(adapter->GetDesc1(&description)) &&
          description.AdapterLuid.LowPart == game.LowPart &&
          description.AdapterLuid.HighPart == game.HighPart) {
        chosen = adapter;
        break;
      }
    }
  }
  ComPtr<ID3D11Device> device;
  D3D_FEATURE_LEVEL level;
  HRESULT result =
      D3D11CreateDevice(chosen.Get(), chosen ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                        nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                        &device, &level, &cef_context);
  if (FAILED(result) || !protect_context(device.Get()) || FAILED(device.As(&cef_device))) {
    note("WEB no D3D11 device for view frames (0x%08lx)", static_cast<unsigned long>(result));
    return false;
  }
  note("WEB view frames on %s adapter", chosen ? "the game's" : "the default");
  return true;
}

// A frame texture the game's device opens through its NT handle. No keyed mutex: the frame
// thread and the present thread keep out of each other's textures (frame_slots.hpp).
bool make_texture(CefTexture& target, int width, int height) {
  D3D11_TEXTURE2D_DESC description{};
  description.Width = static_cast<UINT>(width);
  description.Height = static_cast<UINT>(height);
  description.MipLevels = 1;
  description.ArraySize = 1;
  description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  description.SampleDesc.Count = 1;
  description.Usage = D3D11_USAGE_DEFAULT;
  description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
  description.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;
  if (FAILED(cef_device->CreateTexture2D(&description, nullptr, &target.texture))) {
    return false;
  }
  ComPtr<IDXGIResource1> resource;
  target.texture.As(&resource);
  if (!resource || FAILED(resource->CreateSharedHandle(
                       nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr,
                       &target.handle))) {
    return false;
  }
  return true;
}

// A device on the adapter whose texture a shared handle is, with the texture opened; nullptr when
// no adapter opens it.
ComPtr<ID3D11Device1> device_opening(HANDLE handle, ComPtr<ID3D11Texture2D>& opened) {
  ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
    return nullptr;
  }
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT index = 0; SUCCEEDED(factory->EnumAdapters1(index, &adapter)); ++index) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11Device1> device1;
    HRESULT result = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                       D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                       D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (FAILED(result) || !protect_context(device.Get()) || FAILED(device.As(&device1))) {
      continue;
    }
    if (SUCCEEDED(device1->OpenSharedResource1(handle, IID_PPV_ARGS(&opened)))) {
      return device1;
    }
  }
  return nullptr;
}

// ---- one view ---------------------------------------------------------------------------------

const char* cursor_name(cef_cursor_type_t type) {
  struct CssCursor {
    cef_cursor_type_t type;
    const char* name;
  };
  // Grouped by what the cursor means; a shape CSS has no name for reports as "custom".
  static constexpr CssCursor kCursors[] = {
      {CT_POINTER, "default"},
      {CT_HAND, "pointer"},
      {CT_IBEAM, "text"},
      {CT_VERTICALTEXT, "vertical-text"},
      {CT_CROSS, "crosshair"},
      {CT_CELL, "cell"},
      {CT_MOVE, "move"},
      {CT_GRAB, "grab"},
      {CT_GRABBING, "grabbing"},
      {CT_WAIT, "wait"},
      {CT_PROGRESS, "progress"},
      {CT_HELP, "help"},
      {CT_CONTEXTMENU, "context-menu"},
      {CT_ALIAS, "alias"},
      {CT_COPY, "copy"},
      {CT_NODROP, "no-drop"},
      {CT_NOTALLOWED, "not-allowed"},
      {CT_NONE, "none"},
      {CT_ZOOMIN, "zoom-in"},
      {CT_ZOOMOUT, "zoom-out"},
      {CT_NORTHRESIZE, "n-resize"},
      {CT_EASTRESIZE, "e-resize"},
      {CT_SOUTHRESIZE, "s-resize"},
      {CT_WESTRESIZE, "w-resize"},
      {CT_NORTHEASTRESIZE, "ne-resize"},
      {CT_NORTHWESTRESIZE, "nw-resize"},
      {CT_SOUTHEASTRESIZE, "se-resize"},
      {CT_SOUTHWESTRESIZE, "sw-resize"},
      {CT_NORTHSOUTHRESIZE, "ns-resize"},
      {CT_EASTWESTRESIZE, "ew-resize"},
      {CT_COLUMNRESIZE, "col-resize"},
      {CT_ROWRESIZE, "row-resize"},
  };
  for (const CssCursor& cursor : kCursors) {
    if (cursor.type == type) {
      return cursor.name;
    }
  }
  return "custom";
}

const char* severity_name(cef_log_severity_t level) {
  switch (level) {
    case LOGSEVERITY_VERBOSE:
      return "debug";
    case LOGSEVERITY_WARNING:
      return "warning";
    case LOGSEVERITY_ERROR:
      return "error";
    case LOGSEVERITY_FATAL:
      return "fatal";
    default:
      return "info";
  }
}

// The frame thread publishes the owned copies and handles GPU completion and readback.
class ViewClient;
void frame_work(CefRefPtr<ViewClient> client);

// How often the frame thread looks again while a write is on the GPU or a frame waits for a free
// texture.
constexpr auto kFramePoll = std::chrono::milliseconds(1);

// How long a click or key took to show in a view's frame (the view's next paint after it): the
// player's log hears the average and the longest every kInputReportMs while pages are used.
constexpr ULONGLONG kInputReportMs = 60000;
std::atomic<ULONGLONG> input_waiting_since{0};
std::mutex input_stats_mutex;
struct InputStats {
  ULONGLONG since = 0;
  int count = 0;
  ULONGLONG total = 0;
  ULONGLONG most = 0;
} input_stats;

// A click or key went to a view (the window's thread): the next paint shows it.
void input_sent() {
  ULONGLONG none = 0;
  input_waiting_since.compare_exchange_strong(none, GetTickCount64());
}

// A view painted (CEF UI thread): the input waiting since then is shown.
void input_painted(int id) {
  const ULONGLONG since = input_waiting_since.exchange(0);
  if (since == 0) {
    return;
  }
  const ULONGLONG now = GetTickCount64();
  std::lock_guard<std::mutex> lock(input_stats_mutex);
  InputStats& stats = input_stats;
  if (stats.since == 0) {
    stats.since = now;
  }
  stats.count += 1;
  stats.total += now - since;
  stats.most = std::max(stats.most, now - since);
  if (now - stats.since < kInputReportMs) {
    return;
  }
  const ULONGLONG average = stats.total / static_cast<ULONGLONG>(stats.count);
  note("WEB view %d: %d click(s) and key(s) in the page's frame after %llu ms, %llu ms at most", id,
       stats.count, average, stats.most);
  stats = InputStats{};
}

// The rate a view paints at: the main display's refresh rate (a 144 Hz display shows a key typed
// into a page up to a frame sooner than at 60), from 60 to 240 frames a second.
int view_frame_rate() {
  DEVMODEW mode{};
  mode.dmSize = sizeof(mode);
  int rate = 60;
  if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1) {
    rate = static_cast<int>(mode.dmDisplayFrequency);
  }
  return std::clamp(rate, 60, 240);
}

bool post_to_cef(std::function<void()> work);

// Always leave the creation callback before closing. A windowless close can destroy
// the platform delegate that the caller of OnAfterCreated still needs.
void post_close(CefRefPtr<CefBrowser> browser) {
  if (!post_to_cef([browser]() {
        if (browser->IsValid()) {
          if (auto host = browser->GetHost()) {
            host->CloseBrowser(true);
          }
        }
      })) {
    note("WEB could not post browser close");
  }
}

// Called with state_mutex held, only for the current view.
void erase_view(int id) {
  views.erase(id);
  if (input_view == id) {
    input_view = 0;
  }
}

class ViewClient : public CefClient,
                   public CefRenderHandler,
                   public CefLifeSpanHandler,
                   public CefLoadHandler,
                   public CefDisplayHandler,
                   public CefRequestHandler,
                   private CefLife {
 public:
  explicit ViewClient(const std::shared_ptr<View>& view) : id_(view->id), view_(view) {
  }

  CefRefPtr<CefRenderHandler> GetRenderHandler() override {
    return this;
  }
  CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override {
    return this;
  }
  CefRefPtr<CefLoadHandler> GetLoadHandler() override {
    return this;
  }
  CefRefPtr<CefDisplayHandler> GetDisplayHandler() override {
    return this;
  }
  CefRefPtr<CefRequestHandler> GetRequestHandler() override {
    return this;
  }

  // -- life span
  void OnAfterCreated(CefRefPtr<CefBrowser> browser) override {
    bool attached = false;
    bool painting = false;
    bool focus = false;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      if (auto view = current_view()) {
        view->browser = browser;
        attached = true;
        painting = view->options.visible || view->offscreen;
        focus = view->options.focus;
        queue_event(*view, "webViewOpened", JsonObject().field("url", view->url));
        queue_event(*view, "webViewOrigin",
                    JsonObject().field("origin", view->origin).field("url", view->url));
      }
    }
    if (!attached) {
      post_close(browser);
      return;
    }
    if (auto host = browser->GetHost()) {
      host->WasHidden(!painting);
      if (focus && browser->IsValid()) {
        host->SetFocus(true);
      }
    }
  }

  void OnBeforeClose(CefRefPtr<CefBrowser> browser) override {
    (void)browser;
    std::shared_ptr<View> view;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      view = current_view();
      if (view) {
        erase_view(id_);
      }
    }
    if (view) {
      view->browser = nullptr;
    }
  }

  bool OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int popup_id,
                     const CefString& target_url, const CefString& target_frame_name,
                     CefLifeSpanHandler::WindowOpenDisposition target_disposition,
                     bool user_gesture, const CefPopupFeatures& features,
                     CefWindowInfo& window_info, CefRefPtr<CefClient>& client,
                     CefBrowserSettings& browser_settings,
                     CefRefPtr<CefDictionaryValue>& extra_info,
                     bool* no_javascript_access) override {
    (void)browser;
    (void)popup_id;
    (void)target_frame_name;
    (void)target_disposition;
    (void)user_gesture;
    (void)features;
    (void)window_info;
    (void)client;
    (void)browser_settings;
    (void)extra_info;
    (void)no_javascript_access;
    view_event("webViewPopup",
               JsonObject()
                   .field("url", target_url.ToString())
                   .field("openerUrl", frame ? frame->GetURL().ToString() : std::string()));
    return true;  // windowless views host no popups
  }

  // -- navigation lock
  bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                      CefRefPtr<CefRequest> request, bool user_gesture, bool is_redirect) override {
    (void)browser;
    (void)user_gesture;
    (void)is_redirect;
    std::string url = request->GetURL().ToString();
    std::string origin = origin_of(url);
    bool main = frame->IsMain();
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = current_view();
    if (!view) {
      return true;
    }
    bool blocked = main && origin != view->origin;
    queue_event(*view, "webViewNavigated",
                JsonObject().field("url", url).flag("isMainFrame", main).flag("blocked", blocked));
    if (blocked) {
      queue_event(*view, "webViewBlocked",
                  JsonObject()
                      .field("url", url)
                      .field("domain", host_of(url))
                      .field("reason", origin == "null" ? "invalid-url" : "cross-origin"));
    }
    return blocked;
  }

  // -- loading
  void OnLoadStart(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                   TransitionType transition_type) override {
    (void)browser;
    (void)transition_type;
    if (frame->IsMain()) {
      std::lock_guard<std::mutex> lock(state_mutex);
      if (auto view = current_view()) {
        view->document_ready = false;
        view->load_started = std::chrono::steady_clock::now();
        view->load_overdue = false;
      }
    }
    view_event(
        "webViewLoading",
        JsonObject().field("url", frame->GetURL().ToString()).flag("isMainFrame", frame->IsMain()));
  }

  void OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                 int http_status_code) override {
    (void)browser;
    std::string url = frame->GetURL().ToString();
    if (http_status_code >= 400) {
      // A file the resource does not ship is a real 404: report it like a failed load.
      view_event("webViewFailed", JsonObject()
                                      .field("url", url)
                                      .field("description", "ERR_HTTP_RESPONSE_CODE_FAILURE")
                                      .field("errorCode", -379)
                                      .flag("isMainFrame", frame->IsMain()));
      return;
    }
    if (frame->IsMain()) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        if (auto view = current_view()) {
          view->document_ready = true;
        }
      }
      view_event("webViewReady", JsonObject().field("url", url));
    }
  }

  void OnLoadError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode error_code,
                   const CefString& error_text, const CefString& failed_url) override {
    (void)browser;
    if (error_code == ERR_ABORTED) {
      return;  // a refused or replaced navigation, already reported by webViewNavigated
    }
    view_event("webViewFailed", JsonObject()
                                    .field("url", failed_url.ToString())
                                    .field("description", error_text.ToString())
                                    .field("errorCode", static_cast<int>(error_code))
                                    .flag("isMainFrame", frame->IsMain()));
  }

  // -- display
  bool OnConsoleMessage(CefRefPtr<CefBrowser> browser, cef_log_severity_t level,
                        const CefString& message, const CefString& source, int line) override {
    (void)browser;
    std::string text = message.ToString();
    note("WEB view %d console: %s (%s:%d)", id_, text.c_str(), source.ToString().c_str(), line);
    view_event("webViewConsole", JsonObject()
                                     .field("message", text)
                                     .field("source", source.ToString())
                                     .field("line", line)
                                     .field("severity", severity_name(level)));
    return true;
  }

  bool OnCursorChange(CefRefPtr<CefBrowser> browser, CefCursorHandle cursor, cef_cursor_type_t type,
                      const CefCursorInfo& custom_cursor_info) override {
    (void)browser;
    (void)custom_cursor_info;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      auto view = current_view();
      if (view) {
        view->cursor = cursor;
      }
    }
    view_event("webViewCursor",
               JsonObject().field("cursor", cursor_name(type)).field("cursorType", type));
    return true;
  }

  bool OnTooltip(CefRefPtr<CefBrowser> browser, CefString& text) override {
    (void)browser;
    view_event("webViewTooltip", JsonObject().field("text", text.ToString()));
    return true;
  }

  // -- page bridge
  bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                CefProcessId source,
                                CefRefPtr<CefProcessMessage> message) override {
    (void)browser;
    (void)source;
    std::string name = message->GetName().ToString();
    CefRefPtr<CefListValue> values = message->GetArgumentList();
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = current_view();
    if (!view) {
      return true;
    }
    if (name == protocol::kInputFocus) {
      queue_event(*view, "webViewFocus", JsonObject().flag("focused", values->GetBool(0)));
      return true;
    }
    if (name != protocol::kCallEvent) {
      return false;
    }
    std::string frame_url = values->GetString(2).ToString();
    if (origin_of(frame_url) != view->origin) {
      queue_event(*view, "webViewBlocked",
                  JsonObject()
                      .field("url", frame_url)
                      .field("domain", host_of(frame_url))
                      .field("reason", "foreign-event"));
      return true;
    }
    (void)frame;
    if (internal_owner(view->owner)) {
      std::string payload;
      if (values->GetType(1) == VTYPE_STRING) {
        payload = values->GetString(1).ToString();
      }
      internal_messages[view->owner].push_back(
          {std::string(), values->GetString(0).ToString(), payload});
      return true;
    }
    JsonObject call;
    call.field("type", "web-call").field("owner", view->owner).field("viewId", view->id);
    call.field("name", values->GetString(0).ToString());
    if (values->GetType(1) == VTYPE_STRING) {
      call.field("payload", values->GetString(1).ToString());
    } else {
      call.raw("payload", "null");
    }
    messages.push_back(call.str());
    return true;
  }

  // -- rendering
  void GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect) override {
    (void)browser;
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = current_view();
    int width = 0;
    int height = 0;
    if (view) {
      width = view->options.width;
      height = view->options.height;
      if (width <= 0 || height <= 0) {
        width = screen_width;
        height = screen_height;
      }
    }
    rect.Set(0, 0, std::max(width, 1), std::max(height, 1));
  }

  void OnPaint(CefRefPtr<CefBrowser> browser, PaintElementType type, const RectList& dirty_rects,
               const void* buffer, int width, int height) override {
    (void)browser;
    (void)type;
    (void)dirty_rects;
    (void)buffer;
    (void)width;
    (void)height;
  }

  void OnAcceleratedPaint(CefRefPtr<CefBrowser> browser, PaintElementType type,
                          const RectList& dirty_rects,
                          const CefAcceleratedPaintInfo& info) override {
    (void)browser;
    (void)dirty_rects;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      if (stopping.load() || !current_view()) {
        return;
      }
    }
    if (!info.shared_texture_handle || !ensure_cef_device()) {
      return;
    }
    ComPtr<ID3D11Texture2D> source;
    if (type == PET_POPUP) {
      if (popup_shown() && SUCCEEDED(cef_device->OpenSharedResource1(info.shared_texture_handle,
                                                                     IID_PPV_ARGS(&source)))) {
        hand_over(source, Handed::popup);
      }
      return;
    }
    if (type != PET_VIEW) {
      return;
    }
    input_painted(id_);
    const bool opened = SUCCEEDED(
        cef_device->OpenSharedResource1(info.shared_texture_handle, IID_PPV_ARGS(&source)));
    if (opened && !memory_frames_ && !present_cannot_share.load()) {
      hand_over(source, Handed::view);
      return;
    }
    if (!memory_frames_) {
      memory_frames_ = true;
      note(opened ? "WEB view %d: the game's device cannot open the frames; they go through memory"
                  : "WEB view %d: the frames are on another adapter; they go through memory",
           id_);
    }
    // On another adapter the frame opens on a device of that adapter (made once, here, since it
    // needs the handle).
    if (!source && (!readback_device_ || FAILED(readback_device_->OpenSharedResource1(
                                             info.shared_texture_handle, IID_PPV_ARGS(&source))))) {
      readback_device_ = device_opening(info.shared_texture_handle, source);
      if (!readback_device_) {
        if (!reported_open_failure_) {
          reported_open_failure_ = true;
          note("WEB view %d: no adapter opens the frames", id_);
        }
        return;
      }
    }
    hand_over(source, Handed::memory);
  }

  // -- popups: a <select>'s dropdown and other widgets Chromium paints apart from the view
  // Their frame is kept and copied into the view's frame at their rectangle.
  void OnPopupShow(CefRefPtr<CefBrowser> browser, bool show) override {
    {
      std::lock_guard<std::mutex> lock(handed_mutex_);
      popup_visible_ = show;
      if (!show) {
        popup_pending_ = false;
        handed_popup_.Reset();
      }
    }
    if (!show) {
      frame_work(this);
      // The next view frame no longer carries the popup.
      if (auto host = browser->GetHost()) {
        host->Invalidate(PET_VIEW);
      }
    }
  }

  void OnPopupSize(CefRefPtr<CefBrowser> browser, const CefRect& rect) override {
    (void)browser;
    std::lock_guard<std::mutex> lock(handed_mutex_);
    popup_rect_ = rect;
  }

  // The frame thread takes the latest copy from the UI thread and publishes the
  // newest frame. True while it has more to do (a write still on the GPU, a frame waiting for a
  // free texture), so the thread looks again shortly.
  bool frame_turn() {
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      if (!current_view()) {
        return false;
      }
    }
    bool read_back = false;
    {
      std::lock_guard<std::mutex> lock(handed_mutex_);
      if (view_pending_) {
        latest_.Swap(handed_view_);
        view_pending_ = false;
        read_back = handed_as_memory_;
        latest_waiting_ = !read_back;
      }
      if (!popup_visible_) {
        popup_.Reset();
      } else if (popup_pending_) {
        popup_.Swap(handed_popup_);
        popup_pending_ = false;
        latest_waiting_ = latest_ && !handed_as_memory_;
      }
      popup_rect_now_ = popup_rect_;
    }
    if (read_back) {
      read_back_frame(latest_);
      return false;
    }
    finish_writes();
    if (latest_waiting_) {
      publish_latest();
    }
    bool writing = false;
    for (bool slot : writing_) {
      writing = writing || slot;
    }
    return latest_waiting_ || writing;
  }

  // Take a visibility snapshot before calling the host on the UI thread.
  static void apply_visibility(const View& view) {
    bool painting;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      painting = view.options.visible || view.offscreen;
    }
    view.browser->GetHost()->WasHidden(!painting);
  }

 private:
  // A new view can take the same number before the old browser closes (state_mutex held).
  std::shared_ptr<View> current_view() const {
    auto view = view_.lock();
    return view && find_view(id_) == view ? view : nullptr;
  }

  void view_event(const char* event, JsonObject payload) {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (auto view = current_view()) {
      queue_event(*view, event, std::move(payload));
    }
  }

  enum class Handed { view, popup, memory };

  // The pool can reuse the source as soon as the paint callback returns. Submit the
  // copy here. Swap our own two buffers with the worker, reusing an untaken one.
  void hand_over(const ComPtr<ID3D11Texture2D>& source, Handed kind) {
    ComPtr<ID3D11Device> device;
    source->GetDevice(&device);
    D3D11_TEXTURE2D_DESC description;
    source->GetDesc(&description);
    {
      std::lock_guard<std::mutex> lock(handed_mutex_);
      auto& copy = kind == Handed::popup ? handed_popup_ : handed_view_;
      D3D11_TEXTURE2D_DESC kept{};
      ComPtr<ID3D11Device> previous;
      if (copy) {
        copy->GetDesc(&kept);
        copy->GetDevice(&previous);
      }
      if (device != previous || kept.Width != description.Width ||
          kept.Height != description.Height || kept.Format != description.Format) {
        description.MiscFlags = 0;
        description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        description.CPUAccessFlags = 0;
        description.Usage = D3D11_USAGE_DEFAULT;
        ComPtr<ID3D11Texture2D> replacement;
        if (FAILED(device->CreateTexture2D(&description, nullptr, &replacement))) {
          return;
        }
        copy.Swap(replacement);
      }
      ComPtr<ID3D11DeviceContext> context;
      device->GetImmediateContext(&context);
      context->CopyResource(copy.Get(), source.Get());
      context->Flush();
      if (kind == Handed::popup) {
        popup_pending_ = true;
      } else {
        handed_as_memory_ = kind == Handed::memory;
        view_pending_ = true;
      }
    }
    frame_work(this);
  }

  bool popup_shown() {
    std::lock_guard<std::mutex> lock(handed_mutex_);
    return popup_visible_;
  }

  // Publish a complete set or keep the last working set. A draw can outlive any
  // number of resizes, including failed allocations.
  bool fit_textures(int width, int height) {
    if (textures_ && width == textures_width_ && height == textures_height_) {
      return true;
    }
    auto replacement = std::make_shared<FrameTextures>();
    D3D11_QUERY_DESC query{D3D11_QUERY_EVENT, 0};
    for (int slot = 0; slot < frame_slots::kSlots; ++slot) {
      if (!make_texture(replacement->slots[slot], width, height) ||
          (!queries_[slot] && FAILED(cef_device->CreateQuery(&query, &queries_[slot])))) {
        note("WEB view %d: no %dx%d frame textures", id_, width, height);
        return false;
      }
    }
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = current_view();
    if (!view) {
      return false;
    }
    textures_.swap(replacement);
    textures_width_ = width;
    textures_height_ = height;
    for (bool& writing : writing_) {
      writing = false;
    }
    view->frame.textures = textures_;
    view->frame.slots = frame_slots::Slots{};
    view->frame.pixels.reset();
    view->frame.width = width;
    view->frame.height = height;
    view->frame.generation = ++next_generation;
    generation_ = view->frame.generation;
    return true;
  }

  // The writes whose copy finished on the GPU: the latest of them becomes the view's newest frame
  // (frame thread; asks the GPU without waiting).
  void finish_writes() {
    int finished = -1;
    std::uint64_t finished_order = 0;
    for (int slot = 0; slot < frame_slots::kSlots; ++slot) {
      if (!writing_[slot]) {
        continue;
      }
      const HRESULT result =
          cef_context->GetData(queries_[slot].Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
      if (result == S_FALSE) {
        continue;
      }
      writing_[slot] = false;
      if (FAILED(result)) {
        continue;
      }
      if (finished < 0 || write_order_[slot] > finished_order) {
        finished = slot;
        finished_order = write_order_[slot];
      }
    }
    if (finished < 0) {
      return;
    }
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = current_view();
    if (view && view->frame.generation == generation_) {
      frame_slots::written(view->frame.slots, finished);
    }
  }

  // Copies the kept frame (with the popup) into a free frame texture (frame thread): one that is
  // not the newest, not one the game copies from and not one still being written. Without one the
  // frame waits for the next turn, so the last frame always arrives. The copy is submitted and
  // marked with a query; it becomes the newest frame once the GPU finished it (finish_writes).
  void publish_latest() {
    if (!latest_waiting_ || !latest_) {
      return;
    }
    D3D11_TEXTURE2D_DESC description;
    latest_->GetDesc(&description);
    if (!fit_textures(static_cast<int>(description.Width), static_cast<int>(description.Height))) {
      latest_waiting_ = false;
      return;
    }
    int slot = -1;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      auto view = current_view();
      if (!view) {
        latest_waiting_ = false;
        return;
      }
      slot = frame_slots::writable(view->frame.slots, writing_);
    }
    if (slot < 0) {
      return;
    }
    cef_context->CopyResource(textures_->slots[slot].texture.Get(), latest_.Get());
    paste_popup(slot);
    cef_context->End(queries_[slot].Get());
    cef_context->Flush();
    writing_[slot] = true;
    write_order_[slot] = ++writes_;
    latest_waiting_ = false;
  }

  // Copies the kept popup into frame texture `slot`, clipped to it (frame thread).
  void paste_popup(int slot) {
    if (!popup_) {
      return;
    }
    const CefRect& rect = popup_rect_now_;
    D3D11_TEXTURE2D_DESC popup;
    popup_->GetDesc(&popup);
    const int left = std::max(rect.x, 0);
    const int top = std::max(rect.y, 0);
    const int right = std::min(rect.x + static_cast<int>(popup.Width), textures_width_);
    const int bottom = std::min(rect.y + static_cast<int>(popup.Height), textures_height_);
    if (right <= left || bottom <= top) {
      return;
    }
    D3D11_BOX box{};
    box.left = static_cast<UINT>(left - rect.x);
    box.top = static_cast<UINT>(top - rect.y);
    box.right = static_cast<UINT>(right - rect.x);
    box.bottom = static_cast<UINT>(bottom - rect.y);
    box.front = 0;
    box.back = 1;
    cef_context->CopySubresourceRegion(textures_->slots[slot].texture.Get(), 0,
                                       static_cast<UINT>(left), static_cast<UINT>(top), 0,
                                       popup_.Get(), 0, &box);
  }

  // The frame through memory (frame thread): read back on the device that opened it (the CEF
  // device, or one on the adapter Chromium drew it on) and published as pixels the game's device
  // uploads.
  void read_back_frame(const ComPtr<ID3D11Texture2D>& source) {
    ComPtr<ID3D11Device> device;
    source->GetDevice(&device);
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    D3D11_TEXTURE2D_DESC description;
    source->GetDesc(&description);
    if (!make_staging(device, description)) {
      return;
    }
    context->CopyResource(staging_.Get(), source.Get());
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      return;
    }
    const int width = static_cast<int>(description.Width);
    const int height = static_cast<int>(description.Height);
    const std::size_t row_bytes = static_cast<std::size_t>(width) * 4;
    auto pixels = std::make_shared<std::vector<std::uint8_t>>(row_bytes * height);
    for (int row = 0; row < height; ++row) {
      std::memcpy(pixels->data() + row_bytes * row,
                  static_cast<const std::uint8_t*>(mapped.pData) + mapped.RowPitch * row,
                  row_bytes);
    }
    context->Unmap(staging_.Get(), 0);
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = current_view();
    if (view) {
      view->frame.textures.reset();
      textures_.reset();
      view->frame.slots = frame_slots::Slots{};
      view->frame.pixels = std::move(pixels);
      view->frame.width = width;
      view->frame.height = height;
      view->frame.generation = ++next_generation;
    }
  }

  // The CPU-readable copy of the frame on the frame's device.
  bool make_staging(const ComPtr<ID3D11Device>& device, const D3D11_TEXTURE2D_DESC& frame) {
    if (staging_ && staging_device_ == device && staging_width_ == frame.Width &&
        staging_height_ == frame.Height) {
      return true;
    }
    staging_.Reset();
    D3D11_TEXTURE2D_DESC description{};
    description.Width = frame.Width;
    description.Height = frame.Height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = frame.Format;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_STAGING;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &staging_))) {
      note("WEB view %d: no %ux%u readback texture", id_, frame.Width, frame.Height);
      return false;
    }
    staging_device_ = device;
    staging_width_ = frame.Width;
    staging_height_ = frame.Height;
    return true;
  }

  int id_;
  std::weak_ptr<View> view_;
  // What the UI thread hands the frame thread, and the popup's state the UI thread sets.
  std::mutex handed_mutex_;
  ComPtr<ID3D11Texture2D> handed_view_;
  ComPtr<ID3D11Texture2D> handed_popup_;
  bool view_pending_ = false;
  bool popup_pending_ = false;
  bool handed_as_memory_ = false;
  bool popup_visible_ = false;
  CefRect popup_rect_;
  // Frame thread only from here on: the frame textures and their size, the generation they were
  // announced with, the writes still on the GPU (their queries, and in which order they went).
  std::shared_ptr<FrameTextures> textures_;
  int textures_width_ = 0;
  int textures_height_ = 0;
  std::uint64_t generation_ = 0;
  ComPtr<ID3D11Query> queries_[frame_slots::kSlots];
  bool writing_[frame_slots::kSlots] = {};
  std::uint64_t write_order_[frame_slots::kSlots] = {};
  std::uint64_t writes_ = 0;
  // The view's last frame and whether the game's textures still lack it; the popup's last frame
  // and where it was shown at this turn.
  ComPtr<ID3D11Texture2D> latest_;
  bool latest_waiting_ = false;
  ComPtr<ID3D11Texture2D> popup_;
  CefRect popup_rect_now_;
  // UI thread: whether opening on any adapter failed (told once).
  bool reported_open_failure_ = false;
  // Frames through memory (see ViewFrame): the device on Chromium's adapter, when it is not the
  // CEF device, and the readback texture.
  bool memory_frames_ = false;
  ComPtr<ID3D11Device1> readback_device_;
  ComPtr<ID3D11Device> staging_device_;
  ComPtr<ID3D11Texture2D> staging_;
  UINT staging_width_ = 0;
  UINT staging_height_ = 0;

  IMPLEMENT_REFCOUNTING(ViewClient);
};

// ---- the CEF frame thread ---------------------------------------------------------------------

// The views that handed over work, and the thread's wake-up. Made once and never freed: the thread
// runs until the process ends (the web host has no shutdown of CEF), so nothing of it may be
// destroyed under it at exit.
struct FrameThread {
  std::mutex mutex;
  std::condition_variable wake;
  std::vector<CefRefPtr<ViewClient>> handed;
  std::thread worker;
};

FrameThread& frame_thread() {
  static FrameThread* thread = new FrameThread;
  return *thread;
}

// The thread: each view with work gets its turn; a view that still has work (a write on the GPU, a
// frame waiting for a free texture) is looked at again after kFramePoll, the others only when they
// hand over something new. It holds a view only while it has work for it.
void frame_loop() {
  run_above_game();
  FrameThread& shared = frame_thread();
  std::vector<CefRefPtr<ViewClient>> busy;
  while (!stopping.load()) {
    {
      std::unique_lock<std::mutex> lock(shared.mutex);
      const auto woken = [&shared]() { return !shared.handed.empty() || stopping.load(); };
      if (busy.empty()) {
        shared.wake.wait(lock, woken);
      } else {
        shared.wake.wait_for(lock, kFramePoll, woken);
      }
      if (stopping.load()) {
        break;
      }
      for (CefRefPtr<ViewClient>& client : shared.handed) {
        const bool known = std::any_of(busy.begin(), busy.end(), [&client](const auto& held) {
          return held.get() == client.get();
        });
        if (!known) {
          busy.push_back(client);
        }
      }
      shared.handed.clear();
    }
    std::vector<CefRefPtr<ViewClient>> still;
    for (CefRefPtr<ViewClient>& client : busy) {
      if (client->frame_turn()) {
        still.push_back(client);
      }
    }
    busy.swap(still);
  }
}

void frame_work(CefRefPtr<ViewClient> client) {
  FrameThread& shared = frame_thread();
  {
    std::lock_guard<std::mutex> lock(shared.mutex);
    if (stopping.load()) {
      return;
    }
    if (!shared.worker.joinable()) {
      shared.worker = std::thread(frame_loop);
    }
    for (const auto& queued : shared.handed) {
      if (queued.get() == client.get()) {
        return;
      }
    }
    shared.handed.push_back(std::move(client));
  }
  shared.wake.notify_one();
}

// ---- application ------------------------------------------------------------------------------

// The Chromium switches of the browser process. The views of one site share a renderer process:
// every resource page is on kcds://resources/, and Chromium otherwise starts a renderer for each
// view, so a server that keeps many pages open ran dozens of them and slowed the game's input.
// A page in the game seldom gets a click or a key of its own (the input is the game's), so
// Chromium's default kept every sound a page started itself muted, a video's too.
//
// Test hook (KCDS_TEST_HOOKS only): Chromium switches from KCDS_TEST_WEB_SWITCHES, "name" or
// "name=value" separated by spaces, such as use-angle=d3d11-warp to draw the views on another
// adapter than the game's.
std::vector<std::string> chromium_switches() {
  std::vector<std::string> out = {"process-per-site", "autoplay-policy=no-user-gesture-required"};
  if (GetEnvironmentVariableW(L"KCDS_TEST_HOOKS", nullptr, 0) == 0) {
    return out;
  }
  char value[512] = {};
  DWORD length = GetEnvironmentVariableA("KCDS_TEST_WEB_SWITCHES", value, sizeof(value));
  if (length == 0 || length >= sizeof(value)) {
    return out;
  }
  std::string switches(value, length);
  std::size_t start = 0;
  while (start < switches.size()) {
    std::size_t end = switches.find(' ', start);
    if (end == std::string::npos) {
      end = switches.size();
    }
    if (end > start) {
      out.push_back(switches.substr(start, end - start));
    }
    start = end + 1;
  }
  note("WEB test switches %s", switches.c_str());
  return out;
}

void register_scheme_handlers() {
  CefRegisterSchemeHandlerFactory(protocol::kScheme, protocol::kResourcesHost,
                                  new ResourceSchemeFactory());
  CefRegisterSchemeHandlerFactory(protocol::kScheme, protocol::kInternalHost,
                                  new InternalSchemeFactory());
  CefRegisterSchemeHandlerFactory(protocol::kScheme, protocol::kIconsHost, new IconSchemeFactory());
}

class WebApp : public CefApp, public CefBrowserProcessHandler {
 public:
  void OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar) override {
    protocol::register_schemes(registrar);
  }

  void OnBeforeCommandLineProcessing(const CefString& process_type,
                                     CefRefPtr<CefCommandLine> command_line) override {
    if (!process_type.empty()) {
      return;
    }
    for (const std::string& entry : chromium_switches()) {
      const std::size_t equals = entry.find('=');
      if (equals == std::string::npos) {
        command_line->AppendSwitch(entry);
      } else {
        command_line->AppendSwitchWithValue(entry.substr(0, equals), entry.substr(equals + 1));
      }
    }
  }

  CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override {
    return this;
  }

  void OnContextInitialized() override {
    register_scheme_handlers();
    is_ready.store(true);
    note("WEB CEF ready");
  }

  IMPLEMENT_REFCOUNTING(WebApp);
};

// The KCDS loader of version 4 owns the process's CEF (Client/loader): Chromium starts once per
// process, and a client of another KCDS release loaded later keeps using it. This client then only
// asks the loader to start it and registers its own scheme handlers once it is ready.
const KcdsLoaderApi* cef_loader() {
  HMODULE module = GetModuleHandleW(KCDS_LOADER_MODULE);
  auto get = module ? reinterpret_cast<KcdsGetLoaderApi>(
                          reinterpret_cast<void*>(GetProcAddress(module, KCDS_LOADER_EXPORT)))
                    : nullptr;
  const KcdsLoaderApi* api = get ? get(4) : nullptr;
  return api && api->version >= 4 ? api : nullptr;
}

// CEF's UI and IO threads (they carry the pages' input and frames) above the game's (defined after
// FunctionTask).
void raise_cef_threads();

// How long the loader's CEF may take to be ready.
constexpr ULONGLONG kLoaderCefWaitMs = 60000;

DWORD WINAPI loader_cef_thread(void*) {
  const KcdsLoaderApi* loader = cef_loader();
  const std::vector<std::string> switches = chromium_switches();
  std::vector<const char*> names;
  for (const std::string& entry : switches) {
    names.push_back(entry.c_str());
  }
  KcdsCefSettings cef_settings{settings.runtime_folder.c_str(), settings.cache_folder.c_str(),
                               names.data(), static_cast<uint32_t>(names.size())};
  if (!loader || loader->cef_start(&cef_settings) != 0) {
    note("WEB the loader did not start CEF; no web views");
    has_failed.store(true);
    return 1;
  }
  const ULONGLONG until = GetTickCount64() + kLoaderCefWaitMs;
  int state = 0;
  while ((state = loader->cef_ready()) == 0 && GetTickCount64() < until && !stopping.load()) {
    Sleep(50);
  }
  if (state != 1) {
    note("WEB the loader's CEF is not ready; no web views");
    has_failed.store(true);
    return 1;
  }
  register_scheme_handlers();
  raise_cef_threads();
  is_ready.store(true);
  note("WEB CEF ready (the loader's)");
  return 0;
}

DWORD WINAPI cef_thread(void*) {
  SetDllDirectoryW(settings.runtime_folder.c_str());
  std::wstring library = settings.runtime_folder + L"libcef.dll";
  if (!LoadLibraryW(library.c_str())) {
    note("WEB libcef.dll not loaded (error %lu); no web views", GetLastError());
    has_failed.store(true);
    return 1;
  }
  CefMainArgs arguments(GetModuleHandleW(nullptr));
  CefSettings cef_settings;
  cef_settings.no_sandbox = true;
  cef_settings.windowless_rendering_enabled = true;
  cef_settings.multi_threaded_message_loop = true;
  cef_settings.background_color = CefColorSetARGB(0, 0, 0, 0);
  cef_settings.log_severity = LOGSEVERITY_WARNING;
  CefString(&cef_settings.browser_subprocess_path) =
      settings.runtime_folder + L"kcds-web-helper.exe";
  CefString(&cef_settings.resources_dir_path) = settings.runtime_folder;
  CefString(&cef_settings.locales_dir_path) = settings.runtime_folder + L"locales";
  CefString(&cef_settings.locale) = "en-US";  // the only locale the client ships
  CefString(&cef_settings.root_cache_path) = settings.cache_folder;
  CefString(&cef_settings.cache_path) = settings.cache_folder + L"\\profile";
  CefString(&cef_settings.log_file) = settings.cache_folder + L"\\cef.log";
  if (!CefInitialize(arguments, cef_settings, new WebApp(), nullptr)) {
    note("WEB CefInitialize failed; no web views");
    has_failed.store(true);
    return 1;
  }
  raise_cef_threads();
  note("WEB CEF initialized");
  return 0;  // the multi-threaded message loop keeps CEF running on its own UI thread
}

// ---- CEF UI thread tasks ----------------------------------------------------------------------

class FunctionTask : public CefTask, private CefLife {
 public:
  explicit FunctionTask(std::function<void()> work) : work_(std::move(work)) {
  }
  void Execute() override {
    work_();
  }

 private:
  std::function<void()> work_;

  IMPLEMENT_REFCOUNTING(FunctionTask);
};

bool post_to_cef(std::function<void()> work) {
  return CefPostTask(TID_UI, new FunctionTask(std::move(work)));
}

void raise_cef_threads() {
  CefPostTask(TID_UI, new FunctionTask(run_above_game));
  CefPostTask(TID_IO, new FunctionTask(run_above_game));
}

// A file's answer is awaited until its deadline; a check runs every kTimeOutCheckMs while files
// wait (no CEF task of this client waits long, so it can be unloaded soon: prepare_unload).
constexpr int kTimeOutCheckMs = 1000;
std::map<int, ULONGLONG> file_deadlines;  // file_mutex
std::atomic<bool> time_out_check_posted{false};
void check_file_time_outs();

void schedule_time_out_check() {
  if (stopping.load() || time_out_check_posted.exchange(true)) {
    return;
  }
  CefPostDelayedTask(TID_UI, new FunctionTask([]() {
                       time_out_check_posted.store(false);
                       check_file_time_outs();
                     }),
                     kTimeOutCheckMs);
}

void check_file_time_outs() {
  std::vector<CefRefPtr<FileHandler>> late;
  bool waiting_more = false;
  {
    std::lock_guard<std::mutex> lock(file_mutex);
    const ULONGLONG now = GetTickCount64();
    for (auto it = file_deadlines.begin(); it != file_deadlines.end();) {
      auto waiting = waiting_files.find(it->first);
      if (waiting == waiting_files.end()) {
        it = file_deadlines.erase(it);  // answered or cancelled
        continue;
      }
      if (now < it->second) {
        waiting_more = true;
        ++it;
        continue;
      }
      late.push_back(waiting->second);
      waiting_files.erase(waiting);
      it = file_deadlines.erase(it);
    }
  }
  for (const CefRefPtr<FileHandler>& handler : late) {
    note("WEB kcds://resources/%s/%s: no answer from the resource runtime in %d ms",
         handler->resource().c_str(), handler->path().c_str(), kFileAnswerMs);
    handler->time_out();
  }
  if (waiting_more) {
    schedule_time_out_check();
  }
}

void time_out_file_later(int request_id) {
  {
    std::lock_guard<std::mutex> lock(file_mutex);
    file_deadlines[request_id] = GetTickCount64() + kFileAnswerMs;
  }
  schedule_time_out_check();
}

void creation_failed(const std::shared_ptr<View>& view) {
  std::lock_guard<std::mutex> lock(state_mutex);
  if (find_view(view->id) == view) {
    queue_event(*view, "webViewFailed",
                JsonObject()
                    .field("url", view->url)
                    .field("description", "ERR_FAILED")
                    .field("errorCode", -2)
                    .flag("isMainFrame", true));
    erase_view(view->id);
  }
}

void create_browser_task(const std::shared_ptr<View>& view) {
  const int id = view->id;
  std::string url;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (stopping.load() || find_view(id) != view) {
      return;
    }
    url = view->url;
  }
  CefWindowInfo window_info;
  window_info.SetAsWindowless(nullptr);
  window_info.shared_texture_enabled = true;
  CefBrowserSettings browser_settings;
  browser_settings.windowless_frame_rate = view_frame_rate();
  note("WEB view %d paints up to %d frames a second", id, browser_settings.windowless_frame_rate);
  browser_settings.background_color = CefColorSetARGB(0, 0, 0, 0);
  if (!CefBrowserHost::CreateBrowser(window_info, new ViewClient(view), url, browser_settings,
                                     nullptr, nullptr)) {
    creation_failed(view);
  }
}

// Bind queued work to this instance. Calls into the browser may reenter the handlers.
void with_browser(int id, std::function<void(View&)> action) {
  std::weak_ptr<View> weak;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    weak = find_view(id);
  }
  if (!weak.expired()) {
    post_to_cef([weak, action = std::move(action)]() {
      auto view = weak.lock();
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        if (!view || find_view(view->id) != view || !view->browser) {
          return;
        }
      }
      if (view->browser->IsValid() && view->browser->GetHost()) {
        action(*view);
      }
    });
  }
}

// ---- present thread ---------------------------------------------------------------------------

// A view on the game's device: its three frame textures opened, the copy it draws from, and the
// copy from a frame texture still on the GPU (at most one a view: the frame thread then always
// has a free texture), checked without waiting.
struct PresentView {
  std::uint64_t generation = 0;
  ComPtr<ID3D11Texture2D> shared[frame_slots::kSlots];
  ComPtr<ID3D11Texture2D> copy;
  ComPtr<ID2D1Bitmap1> bitmap;
  unsigned copied = 0;                  // the serial of the frame last copied
  std::uint64_t copied_generation = 0;  // the generation that serial belongs to
  int reading = -1;                     // the frame texture a copy still reads, -1 for none
  ComPtr<ID3D11Query> read_query;
  std::chrono::steady_clock::time_point read_since;
};

// Ask for submission again if the game's queue has not progressed. Only the
// query can tell us when the frame thread may overwrite a slot.
constexpr auto kReadFlushDelay = std::chrono::milliseconds(100);

// Copies from frame textures that ended, given back to the
// frame thread at the next paint, under the state lock: the view, the texture, its generation.
struct ReadDone {
  int id = 0;
  int slot = -1;
  std::uint64_t generation = 0;
};
std::vector<ReadDone> reads_done;

ID3D11Device* present_device_key = nullptr;
ComPtr<ID3D11Device1> present_device;
ComPtr<ID3D11DeviceContext> present_context;
// The game's D3D11On12 device behind the canvas: it lends the game's textures to D3D11.
ComPtr<ID3D11On12Device> present_on12;
std::map<int, PresentView> present_views;

// A view drawn into the world: the game's texture it copies its frames into, lent to D3D11.
struct WorldTexture {
  ComPtr<ID3D12Resource> resource;
  ComPtr<ID3D11Resource> lent;
  std::uint64_t generation = 0;
  // The page with its pointer drawn over it (compose_pointer), and whether the last copy had it.
  ComPtr<ID3D11Texture2D> composed;
  ComPtr<ID2D1Bitmap1> composed_target;
  bool pointer_drawn = false;
  // The texture size last waited for (width * 65536 + height), told once.
  int waiting_for = 0;
};
std::map<int, WorldTexture> world_textures;
std::atomic<WorldTextureSource> world_texture_source{nullptr};
// What draws a page pointer over a page (compose_pointer).
ComPtr<ID2D1DeviceContext> pointer_canvas;
ComPtr<ID2D1PathGeometry> pointer_arrow;
ComPtr<ID2D1SolidColorBrush> pointer_fill;
ComPtr<ID2D1SolidColorBrush> pointer_edge;

bool ensure_present_device(ID2D1DeviceContext* canvas) {
  ComPtr<ID2D1Image> target;
  canvas->GetTarget(&target);
  ComPtr<ID2D1Bitmap1> bitmap;
  if (!target || FAILED(target.As(&bitmap))) {
    return false;
  }
  ComPtr<IDXGISurface> surface;
  if (FAILED(bitmap->GetSurface(&surface)) || !surface) {
    return false;
  }
  ComPtr<ID3D11Device> device;
  if (FAILED(surface->GetDevice(IID_PPV_ARGS(&device)))) {
    return false;
  }
  if (device.Get() == present_device_key) {
    return present_device != nullptr;
  }
  present_views.clear();
  world_textures.clear();
  pointer_canvas.Reset();
  pointer_arrow.Reset();
  pointer_fill.Reset();
  pointer_edge.Reset();
  present_device_key = device.Get();
  device.As(&present_device);
  present_on12.Reset();
  device.As(&present_on12);
  device->GetImmediateContext(&present_context);
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(&adapter))) {
    DXGI_ADAPTER_DESC description;
    if (SUCCEEDED(adapter->GetDesc(&description))) {
      game_adapter.store(description.AdapterLuid);
      game_adapter_known.store(true);
    }
  }
  return present_device != nullptr;
}

// A view frame that came through memory, on a bitmap of the game's canvas.
bool show_memory_frame(ID2D1DeviceContext* canvas, PresentView& target, const ViewFrame& frame) {
  if (target.bitmap && !target.shared[0] && target.generation == frame.generation) {
    return true;
  }
  const D2D1_SIZE_U size =
      D2D1::SizeU(static_cast<UINT32>(frame.width), static_cast<UINT32>(frame.height));
  const UINT32 pitch = static_cast<UINT32>(frame.width) * 4;
  const bool same_bitmap = target.bitmap && !target.shared[0] &&
                           target.bitmap->GetPixelSize().width == size.width &&
                           target.bitmap->GetPixelSize().height == size.height;
  if (same_bitmap) {
    if (FAILED(target.bitmap->CopyFromMemory(nullptr, frame.pixels->data(), pitch))) {
      return false;
    }
  } else {
    target = PresentView{};
    D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_NONE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(
            canvas->CreateBitmap(size, frame.pixels->data(), pitch, &properties, &target.bitmap))) {
      return false;
    }
  }
  target.generation = frame.generation;
  return true;
}

// The views asked to paint again after frames went to memory (present thread).
std::set<int> repaint_asked;

// The game's device cannot open a view's texture: from now on every view sends its frames
// through memory, and this one paints again, so a page that does not change still arrives.
void stop_sharing(int view_id) {
  if (!present_cannot_share.exchange(true)) {
    note(
        "WEB the game's device cannot open view frames (another adapter?); they go through "
        "memory");
  }
  if (repaint_asked.insert(view_id).second) {
    with_browser(view_id, [](View& view) { view.browser->GetHost()->Invalidate(PET_VIEW); });
  }
}

bool open_present_view(ID2D1DeviceContext* canvas, PresentView& target, const ViewFrame& frame) {
  // The frame last copied stays known (start_read already took this generation's newest); a copy
  // still on the GPU belonged to the textures being replaced, which the frame thread no longer
  // writes.
  const unsigned copied = target.copied;
  const std::uint64_t copied_generation = target.copied_generation;
  target = PresentView{};
  target.copied = copied;
  target.copied_generation = copied_generation;
  for (int slot = 0; slot < frame_slots::kSlots; ++slot) {
    if (FAILED(present_device->OpenSharedResource1(frame.textures->slots[slot].handle,
                                                   IID_PPV_ARGS(&target.shared[slot])))) {
      return false;
    }
  }
  D3D11_TEXTURE2D_DESC description;
  target.shared[0]->GetDesc(&description);
  description.MiscFlags = 0;
  description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  if (FAILED(present_device->CreateTexture2D(&description, nullptr, &target.copy))) {
    return false;
  }
  ComPtr<IDXGISurface> surface;
  target.copy.As(&surface);
  D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(
      D2D1_BITMAP_OPTIONS_NONE,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
  if (!surface ||
      FAILED(canvas->CreateBitmapFromDxgiSurface(surface.Get(), &properties, &target.bitmap))) {
    return false;
  }
  target.generation = frame.generation;
  return true;
}

// A view drawn into the world: its latest frame copied into the game's texture of its size. The
// texture is open to every queue at once (render/world_textures.hpp), so it is lent to D3D11 and
// handed back in the common state; the copy goes on the game's queue with the overlays.
// The page pointer drawn over the page (an arrow, white with a dark edge, its tip at the point):
// the page's frame and the arrow on a texture of the view's own, which is then copied into the
// world's texture. Null when it cannot be drawn.
bool prepare_pointer(ID2D1DeviceContext* canvas) {
  if (pointer_canvas) {
    return true;
  }
  ComPtr<ID2D1Device> device;
  canvas->GetDevice(&device);
  ComPtr<ID2D1Factory> factory;
  canvas->GetFactory(&factory);
  if (!device || !factory ||
      FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &pointer_canvas))) {
    pointer_canvas.Reset();
    return false;
  }
  // A classic arrow, 18 by 27 page pixels.
  const D2D1_POINT_2F outline[] = {{0, 0},      {0, 24},  {6, 18}, {10.5f, 27},
                                   {14, 25.5f}, {10, 17}, {18, 17}};
  ComPtr<ID2D1GeometrySink> sink;
  if (FAILED(factory->CreatePathGeometry(&pointer_arrow)) || FAILED(pointer_arrow->Open(&sink))) {
    pointer_canvas.Reset();
    return false;
  }
  sink->BeginFigure(outline[0], D2D1_FIGURE_BEGIN_FILLED);
  sink->AddLines(outline + 1, static_cast<UINT32>(std::size(outline) - 1));
  sink->EndFigure(D2D1_FIGURE_END_CLOSED);
  sink->Close();
  pointer_canvas->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &pointer_fill);
  pointer_canvas->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.05f, 0.05f, 1), &pointer_edge);
  return pointer_fill && pointer_edge;
}

// A view shown above a screen's page, on the same screen (screen_view bar): its frame and height.
struct ScreenBar {
  ID2D1Bitmap* bitmap = nullptr;
  int height = 0;
};

// A screen's page pointer: shown, and where on the whole screen.
struct ScreenPointer {
  bool shown = false;
  float x = 0;
  float y = 0;
};

// The screen's picture on a texture of its own: the bar on top, the page under it, the page
// pointer (at x, y of the whole screen) over both when `pointer`. Null when it cannot be drawn.
ID3D11Texture2D* compose_screen(ID2D1DeviceContext* canvas, WorldTexture& world, int width,
                                int height, const PresentView& target, const ScreenBar& bar,
                                bool pointer, float x, float y) {
  if (!prepare_pointer(canvas)) {
    return nullptr;
  }
  if (!world.composed) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = static_cast<UINT>(width);
    description.Height = static_cast<UINT>(height);
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<IDXGISurface> surface;
    const D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(present_device->CreateTexture2D(&description, nullptr, &world.composed)) ||
        FAILED(world.composed.As(&surface)) ||
        FAILED(pointer_canvas->CreateBitmapFromDxgiSurface(surface.Get(), &properties,
                                                           &world.composed_target))) {
      world.composed.Reset();
      world.composed_target.Reset();
      return nullptr;
    }
  }
  pointer_canvas->SetTarget(world.composed_target.Get());
  pointer_canvas->BeginDraw();
  pointer_canvas->SetTransform(D2D1::Matrix3x2F::Identity());
  pointer_canvas->Clear(D2D1::ColorF(0, 0, 0, 1));
  if (bar.bitmap) {
    pointer_canvas->DrawBitmap(bar.bitmap);
  }
  if (target.bitmap) {
    pointer_canvas->SetTransform(D2D1::Matrix3x2F::Translation(0, static_cast<float>(bar.height)));
    pointer_canvas->DrawBitmap(target.bitmap.Get());
  }
  if (pointer) {
    pointer_canvas->SetTransform(D2D1::Matrix3x2F::Translation(x, y));
    pointer_canvas->FillGeometry(pointer_arrow.Get(), pointer_fill.Get());
    pointer_canvas->DrawGeometry(pointer_arrow.Get(), pointer_edge.Get(), 1.5f);
  }
  pointer_canvas->SetTransform(D2D1::Matrix3x2F::Identity());
  const HRESULT drawn = pointer_canvas->EndDraw();
  pointer_canvas->SetTarget(nullptr);
  return SUCCEEDED(drawn) ? world.composed.Get() : nullptr;
}

void copy_to_world(ID2D1DeviceContext* canvas, int view_id, const ViewFrame& frame,
                   const PresentView& target, const ScreenBar& bar, const ScreenPointer& pointer,
                   int texture_width, int texture_height) {
  const WorldTextureSource source = world_texture_source.load();
  if (!source || !present_on12) {
    return;
  }
  // The screen is the bar and the page under it, in the texture's top-left corner.
  const int width = frame.width;
  const int height = frame.height + bar.height;
  const int found_width = std::max(texture_width, width);
  const int found_height = std::max(texture_height, height);
  ComPtr<ID3D12Resource> resource;
  WorldTexture& world = world_textures[view_id];
  if (!source(found_width, found_height, &resource)) {
    // Told once a size: the game has made no screen texture of it (yet).
    const int waiting = found_width * 65536 + found_height;
    if (world.waiting_for != waiting) {
      world.waiting_for = waiting;
      note("WEB view %d waits for the world's texture %dx%d (page %dx%d, bar %d)", view_id,
           found_width, found_height, frame.width, frame.height, bar.height);
    }
    return;
  }
  if (world.resource.Get() != resource.Get()) {
    const int waited_for = world.waiting_for;
    world = WorldTexture{};
    world.waiting_for = waited_for;
    world.resource = resource;
    D3D11_RESOURCE_FLAGS flags{};
    flags.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const HRESULT lent =
        present_on12->CreateWrappedResource(resource.Get(), &flags, D3D12_RESOURCE_STATE_COMMON,
                                            D3D12_RESOURCE_STATE_COMMON, IID_PPV_ARGS(&world.lent));
    if (FAILED(lent)) {
      note("WEB view %d cannot draw into the world's texture: 0x%lx", view_id, lent);
      return;
    }
    note("WEB view %d draws into the world's texture %dx%d", view_id, found_width, found_height);
  }
  if (!world.lent) {
    return;
  }
  const bool memory = frame.pixels != nullptr;
  // With a bar or a page pointer the screen's parts are drawn together first (compose_screen).
  ID3D11Texture2D* composed = nullptr;
  if (pointer.shown || bar.height > 0) {
    composed = compose_screen(canvas, world, width, height, target, bar, pointer.shown, pointer.x,
                              pointer.y);
    if (!composed) {
      return;
    }
  }
  const bool unchanged = world.generation == frame.generation && !world.pointer_drawn;
  if (!composed && memory && unchanged) {
    return;
  }
  world.pointer_drawn = composed != nullptr;
  ID3D11Resource* lent[] = {world.lent.Get()};
  present_on12->AcquireWrappedResources(lent, 1);
  if (composed) {
    D3D11_BOX page{};
    page.right = static_cast<UINT>(width);
    page.bottom = static_cast<UINT>(height);
    page.back = 1;
    present_context->CopySubresourceRegion(world.lent.Get(), 0, 0, 0, 0, composed, 0, &page);
  } else if (memory) {
    D3D11_BOX page{};
    page.right = static_cast<UINT>(frame.width);
    page.bottom = static_cast<UINT>(frame.height);
    page.back = 1;
    present_context->UpdateSubresource(world.lent.Get(), 0, &page, frame.pixels->data(),
                                       static_cast<UINT>(frame.width) * 4, 0);
  } else if (target.copy) {
    D3D11_BOX page{};
    page.right = static_cast<UINT>(frame.width);
    page.bottom = static_cast<UINT>(frame.height);
    page.back = 1;
    present_context->CopySubresourceRegion(world.lent.Get(), 0, 0, 0, 0, target.copy.Get(), 0,
                                           &page);
  }
  present_on12->ReleaseWrappedResources(lent, 1);
  world.generation = frame.generation;
}

}  // namespace

// ---- public API -----------------------------------------------------------------------------

namespace {
void page_key(const page_keyboard::Key& key);
void page_mouse(const page_keyboard::Mouse& mouse);
bool page_wants_keys();
}  // namespace

bool start(const Options& options) {
  if (started.exchange(true)) {
    return true;
  }
  page_keyboard::start(page_key, page_mouse, page_wants_keys);
  settings = options;
  if (!settings.runtime_folder.empty() && settings.runtime_folder.back() != L'\\') {
    settings.runtime_folder += L'\\';
  }
  CreateDirectoryW(settings.cache_folder.c_str(), nullptr);
  HANDLE thread =
      CreateThread(nullptr, 0, cef_loader() ? loader_cef_thread : cef_thread, nullptr, 0, nullptr);
  if (!thread) {
    has_failed.store(true);
    return false;
  }
  CloseHandle(thread);
  return true;
}

bool ready() {
  return is_ready.load() && !has_failed.load();
}

bool failed() {
  return has_failed.load();
}

void shutdown() {
  std::vector<int> ids;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    for (const auto& entry : views) {
      ids.push_back(entry.first);
    }
  }
  for (int id : ids) {
    destroy_view(id);
  }
}

void release_graphics() {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    present_views.clear();
    world_textures.clear();
    reads_done.clear();
  }
  pointer_fill.Reset();
  pointer_edge.Reset();
  pointer_arrow.Reset();
  pointer_canvas.Reset();
  if (present_context) {
    present_context->ClearState();
    present_context->Flush();
  }
  present_context.Reset();
  present_on12.Reset();
  present_device.Reset();
  present_device_key = nullptr;
  if (cef_context) {
    cef_context->ClearState();
    cef_context->Flush();
  }
  cef_context.Reset();
  cef_device.Reset();
}

// How long CEF may take to let this client's objects go before an unload gives up.
constexpr ULONGLONG kUnloadWaitMs = 10000;

bool prepare_unload() {
  stopping.store(true);
  shutdown();
  if (is_ready.load()) {
    CefClearSchemeHandlerFactories();
  }
  page_keyboard::stop();
  FrameThread& shared = frame_thread();
  {
    std::lock_guard<std::mutex> lock(shared.mutex);
    shared.handed.clear();
  }
  shared.wake.notify_all();
  if (shared.worker.joinable()) {
    shared.worker.join();
  }
  const ULONGLONG until = GetTickCount64() + kUnloadWaitMs;
  while (live_cef_objects.load() > 0 && GetTickCount64() < until) {
    Sleep(50);
  }
  // Every graphics object of the client goes now: one let go while the DLL itself is unloaded
  // (a static's destructor) waits for the driver's threads under the loader lock, and the game
  // hung there. The game's frames do not reach the client's code while it is being unloaded.
  const int left = live_cef_objects.load();
  if (left == 0) {
    release_graphics();
  }
  note("WEB ready to be unloaded: %d CEF objects of this client left", left);
  return left == 0;
}

bool create_view(int id, const std::string& owner, const std::string& url,
                 const ViewOptions& options) {
  if (stopping.load()) {
    return false;
  }
  if (!ready() || id <= 0 || !allowed_url(url)) {
    return false;
  }
  auto view = std::make_shared<View>();
  view->id = id;
  view->owner = owner;
  view->url = url;
  view->origin = origin_of(url);
  view->options = options;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (stopping.load() || views.count(id) != 0) {
      return false;
    }
    views[id] = view;
    if (options.focus && options.visible) {
      input_view = id;
    }
  }
  if (!post_to_cef([view]() { create_browser_task(view); })) {
    creation_failed(view);
    return false;
  }
  return true;
}

bool destroy_view(int id) {
  CefRefPtr<CefBrowser> browser;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    browser = view->browser;
    erase_view(id);
  }
  if (browser) {
    post_close(browser);
  }
  return true;
}

bool set_visible(int id, bool visible) {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    view->options.visible = visible;
  }
  with_browser(id, [](View& view) { ViewClient::apply_visibility(view); });
  return true;
}

namespace {
void clear_dead_key();
}  // namespace

bool set_focus(int id, bool focused) {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    view->options.focus = focused;
    if (focused) {
      input_view = id;
    } else if (input_view == id) {
      input_view = 0;
    }
  }
  clear_dead_key();
  with_browser(id, [focused](View& view) { view.browser->GetHost()->SetFocus(focused); });
  return true;
}

bool set_offscreen(int id, bool offscreen) {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    view->offscreen = offscreen;
  }
  with_browser(id, [](View& view) { ViewClient::apply_visibility(view); });
  return true;
}

bool load_url(int id, const std::string& url) {
  if (!allowed_url(url)) {
    queue_event(id, "webViewBlocked",
                JsonObject()
                    .field("url", url)
                    .field("domain", host_of(url))
                    .field("reason", "invalid-url"));
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    std::string origin = origin_of(url);
    view->url = url;
    if (origin != view->origin) {
      view->origin = origin;
      queue_event(*view, "webViewOrigin", JsonObject().field("origin", origin).field("url", url));
    }
  }
  with_browser(id, [url](View& view) {
    if (auto frame = view.browser->GetMainFrame()) {
      frame->LoadURL(url);
    }
  });
  return true;
}

bool resize_view(int id, int width, int height) {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    view->options.width = width;
    view->options.height = height;
  }
  with_browser(id, [](View& view) { view.browser->GetHost()->WasResized(); });
  return true;
}

bool move_view(int id, int x, int y) {
  std::lock_guard<std::mutex> lock(state_mutex);
  auto view = find_view(id);
  if (!view) {
    return false;
  }
  view->options.x = x;
  view->options.y = y;
  return true;
}

bool anchor_view(int id, bool anchored, float x, float y, float z, int offset_x, int offset_y) {
  std::lock_guard<std::mutex> lock(state_mutex);
  auto view = find_view(id);
  if (!view) {
    return false;
  }
  view->anchor.active = anchored;
  view->anchor.x = x;
  view->anchor.y = y;
  view->anchor.z = z;
  view->anchor.offset_x = offset_x;
  view->anchor.offset_y = offset_y;
  return true;
}

bool screen_view(int id, bool on, const float* corners, bool texture, int bar, int texture_width,
                 int texture_height) {
  std::lock_guard<std::mutex> lock(state_mutex);
  auto view = find_view(id);
  if (!view) {
    return false;
  }
  view->screen.active = on && corners;
  view->screen.texture = view->screen.active && texture;
  // A bar is another view of the same owner.
  auto bar_view = bar && bar != id ? find_view(bar) : nullptr;
  const bool own_bar = bar_view && bar_view->owner == view->owner;
  view->screen.bar = view->screen.texture && own_bar ? bar : 0;
  view->screen.texture_width = std::max(0, texture_width);
  view->screen.texture_height = std::max(0, texture_height);
  if (view->screen.active) {
    std::copy(corners, corners + 12, view->screen.corners.points.begin());
  }
  return true;
}

void set_view_camera(bool valid, const float* matrix, float fov) {
  std::lock_guard<std::mutex> lock(state_mutex);
  camera_valid = valid && matrix && fov > 0;
  if (camera_valid) {
    std::copy(matrix, matrix + 12, camera_matrix);
    camera_fov = fov;
  }
}

bool emit(int id, const std::string& event_name, const std::string& payload_json) {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (!find_view(id)) {
      return false;
    }
  }
  std::string script = "window.dispatchEvent(new CustomEvent(" + json_string(event_name) +
                       ",{detail:" + (payload_json.empty() ? std::string("null") : payload_json) +
                       "}));";
  with_browser(id, [script](View& view) {
    if (auto frame = view.browser->GetMainFrame()) {
      frame->ExecuteJavaScript(script, frame->GetURL(), 0);
    }
  });
  return true;
}

void destroy_owned(const std::string& owner) {
  std::vector<int> ids;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    for (const auto& entry : views) {
      if (entry.second->owner == owner) {
        ids.push_back(entry.first);
      }
    }
  }
  for (int id : ids) {
    destroy_view(id);
  }
}

void destroy_resource_views() {
  std::vector<int> ids;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    for (const auto& entry : views) {
      if (entry.second->owner.rfind('@', 0) != 0) {
        ids.push_back(entry.first);
      }
    }
  }
  for (int id : ids) {
    destroy_view(id);
  }
}

std::vector<std::string> take_messages() {
  std::lock_guard<std::mutex> lock(state_mutex);
  std::vector<std::string> taken;
  taken.swap(messages);
  return taken;
}

std::vector<InternalMessage> take_internal_messages(const std::string& owner) {
  std::lock_guard<std::mutex> lock(state_mutex);
  std::vector<InternalMessage> taken;
  auto found = internal_messages.find(owner);
  if (found != internal_messages.end()) {
    taken.swap(found->second);
  }
  return taken;
}

std::vector<FileRequest> take_file_requests() {
  std::lock_guard<std::mutex> lock(file_mutex);
  std::vector<FileRequest> taken;
  taken.swap(file_requests);
  return taken;
}

void complete_file(int id, bool found, std::string bytes) {
  CefRefPtr<FileHandler> handler;
  {
    std::lock_guard<std::mutex> lock(file_mutex);
    auto waiting = waiting_files.find(id);
    if (waiting == waiting_files.end()) {
      return;
    }
    handler = waiting->second;
    waiting_files.erase(waiting);
  }
  handler->complete(found, std::move(bytes));
}

int focused_view() {
  std::lock_guard<std::mutex> lock(state_mutex);
  return view_holding_input();
}

namespace {

// The keys a player types into a page with: watched for presses that bring no key message.
constexpr int kWatchedKeys[] = {VK_ESCAPE, VK_RETURN, VK_SPACE, VK_BACK, VK_TAB};
// A press is lost when no key message came this long after it (ms).
constexpr ULONGLONG kKeyMessageWait = 400;
// Asks the window's own thread to take the keyboard focus back (keep_keys).
const UINT kRetakeKeys = RegisterWindowMessageW(L"KCDS.RetakeKeys");
// The last key message the window got, a press seen on the keyboard since and whether it was
// already answered (present thread and UI thread).
std::atomic<ULONGLONG> last_key_message{0};
// The game window the views are drawn in (set every frame by keep_keys).
std::atomic<HWND> game_window{nullptr};
// When the page keyboard's thread let a world screen go on Escape: the window's own messages of
// that Escape, which may come after, are not the game's.
std::atomic<ULONGLONG> escape_taken{0};
constexpr ULONGLONG kEscapeTakenMs = 2000;
ULONGLONG unanswered_press = 0;
bool keys_down[256] = {};

bool physical_press() {
  bool pressed = false;
  auto watch = [&pressed](int key) {
    const bool down = (GetAsyncKeyState(key) & 0x8000) != 0;
    if (down && !keys_down[key]) {
      pressed = true;
    }
    keys_down[key] = down;
  };
  for (int key : kWatchedKeys) {
    watch(key);
  }
  for (int key = 'A'; key <= 'Z'; ++key) {
    watch(key);
  }
  for (int key = '0'; key <= '9'; ++key) {
    watch(key);
  }
  return pressed;
}

// Gives the focused view its browser focus again (CEF's own client does so on WM_SETFOCUS).
void refocus(int id) {
  with_browser(id, [](View& view) { view.browser->GetHost()->SetFocus(true); });
}

// Every frame: the pointer of a focused screen in the world's texture (below).
void steer_page_pointer(HWND window);

}  // namespace

void keep_keys(void* window_handle) {
  HWND window = static_cast<HWND>(window_handle);
  game_window.store(window);
  steer_page_pointer(window);
  const bool watching =
      focused_view() != 0 && window && GetForegroundWindow() == window && !IsIconic(window);
  // While a page has the keyboard its keys come from the page keyboard's own thread: the game's
  // main thread no longer delays them, and no key message needs to arrive.
  const bool pressed = physical_press();
  if (!watching || page_keyboard::active()) {
    unanswered_press = 0;
    return;
  }
  const ULONGLONG now = GetTickCount64();
  if (pressed && unanswered_press == 0) {
    unanswered_press = now;
  }
  if (unanswered_press == 0) {
    return;
  }
  if (last_key_message.load() >= unanswered_press) {
    unanswered_press = 0;
    return;
  }
  if (now - unanswered_press >= kKeyMessageWait) {
    unanswered_press = 0;
    PostMessageW(window, kRetakeKeys, 0, 0);
  }
}

namespace {

int key_modifiers() {
  int modifiers = 0;
  if (GetKeyState(VK_SHIFT) & 0x8000) {
    modifiers |= EVENTFLAG_SHIFT_DOWN;
  }
  if (GetKeyState(VK_CONTROL) & 0x8000) {
    modifiers |= EVENTFLAG_CONTROL_DOWN;
  }
  if (GetKeyState(VK_MENU) & 0x8000) {
    modifiers |= EVENTFLAG_ALT_DOWN;
  }
  if (GetKeyState(VK_LBUTTON) & 0x8000) {
    modifiers |= EVENTFLAG_LEFT_MOUSE_BUTTON;
  }
  if (GetKeyState(VK_RBUTTON) & 0x8000) {
    modifiers |= EVENTFLAG_RIGHT_MOUSE_BUTTON;
  }
  if (GetKeyState(VK_MBUTTON) & 0x8000) {
    modifiers |= EVENTFLAG_MIDDLE_MOUSE_BUTTON;
  }
  return modifiers;
}

// A point in the game window's client area, in the frame's pixels and relative to the view; on a
// view drawn on a screen in the world, the page point it shows there (off the page where the
// point misses it).
CefMouseEvent view_point(HWND window, POINT client, int view_x, int view_y, const Screen& screen) {
  RECT area{};
  GetClientRect(window, &area);
  int client_width = std::max(1, static_cast<int>(area.right - area.left));
  int client_height = std::max(1, static_cast<int>(area.bottom - area.top));
  int frame_width = 0;
  int frame_height = 0;
  screen_size(frame_width, frame_height);
  if (frame_width <= 0 || frame_height <= 0) {
    frame_width = client_width;
    frame_height = client_height;
  }
  CefMouseEvent event;
  event.x = client.x * frame_width / client_width - view_x;
  event.y = client.y * frame_height / client_height - view_y;
  event.modifiers = static_cast<uint32_t>(key_modifiers());
  if (screen.active) {
    const float frame_x = static_cast<float>(client.x) * frame_width / client_width;
    const float frame_y = static_cast<float>(client.y) * frame_height / client_height;
    float page_x = -1;
    float page_y = -1;
    if (!screen.drawn ||
        !world_screen::screen_to_page(screen.transform, frame_x, frame_y, page_x, page_y)) {
      page_x = -1;
      page_y = -1;
    }
    event.x = static_cast<int>(std::lround(page_x));
    event.y = static_cast<int>(std::lround(page_y));
  }
  return event;
}

// Text typed into a focused view. KingdomCome.exe's window is an ANSI window, so its WM_CHAR
// carries the system code page and loses every character outside it; the text is taken from the
// key press instead, in the player's keyboard layout, with dead keys composed independently of
// Windows' shared kernel dead-key buffer.
std::mutex key_text_mutex;
wchar_t dead_key = 0;

void clear_dead_key() {
  std::lock_guard<std::mutex> lock(key_text_mutex);
  dead_key = 0;
}

// The key's scan code as Chromium's key converter reads a Windows native key code:
// the scan code (lParam bits 16-23), with 0xE000 for an extended key (bit 24: right Ctrl and Alt,
// the arrows, Insert, Delete, Home, End, Page Up and Down, the keypad's Enter and slash). The page
// gets KeyboardEvent.code from it ('KeyA', 'ArrowLeft', ...); with the whole lParam it was empty.
int scan_code_of(LPARAM key_data) {
  int scan_code = static_cast<int>((key_data >> 16) & 0xFF);
  if ((key_data & (LPARAM(1) << 24)) != 0) {
    scan_code |= 0xE000;
  }
  return scan_code;
}

// The text a key press types with the keyboard `state` in the game window's layout.
std::wstring typed_with(const BYTE* state, HWND window, UINT key, UINT scan) {
  const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(window, nullptr));
  std::lock_guard<std::mutex> lock(key_text_mutex);
  return key_text::translate(state, layout, key, scan, dead_key);
}

// The text of a key message, with the window thread's own keyboard state.
std::wstring typed_text(HWND window, WPARAM key, LPARAM key_data) {
  BYTE state[256]{};
  if (!GetKeyboardState(state)) {
    return std::wstring();
  }
  return typed_with(state, window, static_cast<UINT>(key),
                    static_cast<UINT>((key_data >> 16) & 0xFF));
}

void send_mouse(int id, std::function<void(CefRefPtr<CefBrowserHost>)> action) {
  with_browser(id, [action](View& view) { action(view.browser->GetHost()); });
}

// A focused screen in the world's texture has a pointer of its own on its page, drawn into the
// texture (copy_to_world): the window's pointer is hidden and held in the window's middle, and
// each frame its movement moves the page pointer, kept on the page. Clicks and the wheel go to
// the page where the page pointer is.
struct PagePointer {
  int view = 0;
  // On the whole screen: its bar on top, then its page.
  float x = 0;
  float y = 0;
  // The part the keys go to: the view, or its bar after a click on the bar.
  int keys = 0;
};
PagePointer page_pointer;  // state_mutex
bool pointer_clipped = false;

// Whether `view` is steered by a page pointer (state_mutex held).
bool steered(const View& view) {
  return view.screen.active && view.screen.texture && view.frame.width > 0 && view.frame.height > 0;
}

// The bar shown above a steered screen's page and its height (state_mutex held); 0 for none.
int bar_of(const View& view, int& height) {
  height = 0;
  auto bar = view.screen.bar ? find_view(view.screen.bar) : nullptr;
  if (!bar || bar->frame.width != view.frame.width || bar->frame.height <= 0) {
    return 0;
  }
  height = bar->frame.height;
  return bar->id;
}

// The page pointer of the screen `id` as a mouse event on the part it is over (the bar or the
// page), whose id goes to `part`; false when it has none.
bool page_pointer_event(int id, CefMouseEvent& event, int& part) {
  std::lock_guard<std::mutex> lock(state_mutex);
  auto view = find_view(id);
  if (!view || page_pointer.view != id || id == 0) {
    return false;
  }
  int bar_height = 0;
  const int bar = bar_of(*view, bar_height);
  const bool on_bar = bar && page_pointer.y < static_cast<float>(bar_height);
  part = on_bar ? bar : id;
  const float y = on_bar ? page_pointer.y : page_pointer.y - static_cast<float>(bar_height);
  event.x = static_cast<int>(std::lround(page_pointer.x));
  event.y = static_cast<int>(std::lround(y));
  event.modifiers = static_cast<uint32_t>(key_modifiers());
  return true;
}

// The part of the screen `id` its keys go to (the screen or its bar).
int keys_part(int id) {
  std::lock_guard<std::mutex> lock(state_mutex);
  return page_pointer.view == id && page_pointer.keys ? page_pointer.keys : id;
}

// A click on a part of the screen `id`: its keys go there from now on.
void give_keys(int id, int part) {
  int before = 0;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (page_pointer.view != id) {
      return;
    }
    before = page_pointer.keys ? page_pointer.keys : id;
    page_pointer.keys = part;
  }
  if (before != part) {
    with_browser(before, [](View& view) { view.browser->GetHost()->SetFocus(false); });
    with_browser(part, [](View& view) { view.browser->GetHost()->SetFocus(true); });
  }
}

void steer_page_pointer(HWND window) {
  const int id = focused_view();
  int page_width = 0;
  int page_height = 0;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (view && steered(*view)) {
      int bar_height = 0;
      bar_of(*view, bar_height);
      page_width = view->frame.width;
      page_height = view->frame.height + bar_height;
    } else {
      page_pointer.view = 0;
    }
  }
  RECT area{};
  const bool in_front = window && GetForegroundWindow() == window && !IsIconic(window);
  const bool steering = page_width > 0 && in_front && GetClientRect(window, &area) &&
                        area.right > 0 && area.bottom > 0;
  if (!steering) {
    if (pointer_clipped) {
      ClipCursor(nullptr);
      pointer_clipped = false;
    }
    return;
  }
  // The hidden window pointer stays in the window, put back in its middle every frame.
  RECT clip = area;
  MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&clip), 2);
  ClipCursor(&clip);
  pointer_clipped = true;
  POINT middle{area.right / 2, area.bottom / 2};
  ClientToScreen(window, &middle);
  POINT now{};
  GetCursorPos(&now);
  const bool moved_away = now.x != middle.x || now.y != middle.y;
  bool moved = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (page_pointer.view != id) {
      // A newly focused screen: the page pointer starts in the page's middle.
      page_pointer.view = id;
      page_pointer.x = static_cast<float>(page_width) / 2;
      page_pointer.y = static_cast<float>(page_height) / 2;
      page_pointer.keys = 0;
      moved = true;
    } else if (moved_away) {
      const float right = static_cast<float>(page_width - 1);
      const float bottom = static_cast<float>(page_height - 1);
      page_pointer.x =
          std::clamp(page_pointer.x + static_cast<float>(now.x - middle.x), 0.f, right);
      page_pointer.y =
          std::clamp(page_pointer.y + static_cast<float>(now.y - middle.y), 0.f, bottom);
      moved = true;
    }
  }
  if (moved_away) {
    SetCursorPos(middle.x, middle.y);
  }
  CefMouseEvent event;
  int part = 0;
  if (moved && page_pointer_event(id, event, part)) {
    send_mouse(part,
               [event](CefRefPtr<CefBrowserHost> host) { host->SendMouseMoveEvent(event, false); });
  }
}

// A key press or release and the text it types, to the focused page.
void send_key(int id, CefKeyEvent event, std::wstring typed) {
  send_mouse(id, [event, typed](CefRefPtr<CefBrowserHost> host) {
    host->SendKeyEvent(event);
    for (wchar_t unit : typed) {
      if (key_text::needs_ime_commit_in_cef_osr(unit)) {
        host->ImeCommitText(CefString(&unit, 1), CefRange::InvalidRange(), 0);
        continue;
      }
      CefKeyEvent character = event;
      character.type = KEYEVENT_CHAR;
      character.is_system_key = false;
      if ((character.modifiers & (EVENTFLAG_CONTROL_DOWN | EVENTFLAG_ALT_DOWN)) ==
          (EVENTFLAG_CONTROL_DOWN | EVENTFLAG_ALT_DOWN)) {
        character.modifiers &= ~(EVENTFLAG_CONTROL_DOWN | EVENTFLAG_ALT_DOWN);
      }
      character.windows_key_code = unit;
      character.character = static_cast<char16_t>(unit);
      character.unmodified_character = static_cast<char16_t>(unit);
      host->SendKeyEvent(character);
    }
  });
}

// The modifier keys as the keyboard has them now (the hook's thread has no window state).
int async_modifiers() {
  int modifiers = 0;
  if (GetAsyncKeyState(VK_SHIFT) & 0x8000) {
    modifiers |= EVENTFLAG_SHIFT_DOWN;
  }
  if (GetAsyncKeyState(VK_CONTROL) & 0x8000) {
    modifiers |= EVENTFLAG_CONTROL_DOWN;
  }
  if (GetAsyncKeyState(VK_MENU) & 0x8000) {
    modifiers |= EVENTFLAG_ALT_DOWN;
  }
  return modifiers;
}

// The mouse from the page keyboard's thread: to the page that holds the input, as the window's
// mouse messages would have brought it.
void page_mouse(const page_keyboard::Mouse& mouse) {
  HWND window = game_window.load();
  int id = 0;
  int view_x = 0;
  int view_y = 0;
  Screen screen;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    id = view_holding_input();
    auto view = find_view(id);
    if (!view || !window) {
      return;
    }
    if (steered(*view)) {
      return;  // a screen with its own page pointer takes the mouse in handle_window_message
    }
    view_x = view->options.x;
    view_y = view->options.y;
    screen = view->screen;
  }
  POINT client = mouse.at;
  ScreenToClient(window, &client);
  RECT area{};
  GetClientRect(window, &area);
  const bool inside = client.x >= area.left && client.x < area.right && client.y >= area.top &&
                      client.y < area.bottom;
  if (!inside && mouse.button != 0 && !mouse.released) {
    return;  // a click outside the game's window is not the page's
  }
  CefMouseEvent event = view_point(window, client, view_x, view_y, screen);
  // The buttons held go with every move too: a move with the left button held selects text and
  // drags, one without it only hovers.
  const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
  int modifiers = async_modifiers();
  if (GetAsyncKeyState(swapped ? VK_RBUTTON : VK_LBUTTON) & 0x8000) {
    modifiers |= EVENTFLAG_LEFT_MOUSE_BUTTON;
  }
  if (GetAsyncKeyState(swapped ? VK_LBUTTON : VK_RBUTTON) & 0x8000) {
    modifiers |= EVENTFLAG_RIGHT_MOUSE_BUTTON;
  }
  if (GetAsyncKeyState(VK_MBUTTON) & 0x8000) {
    modifiers |= EVENTFLAG_MIDDLE_MOUSE_BUTTON;
  }
  event.modifiers = static_cast<uint32_t>(modifiers);
  if (mouse.button == 0) {
    send_mouse(id,
               [event](CefRefPtr<CefBrowserHost> host) { host->SendMouseMoveEvent(event, false); });
    return;
  }
  // Windows reads the buttons as they are on the mouse; a left-handed player swapped them.
  cef_mouse_button_type_t button = MBT_MIDDLE;
  if (mouse.button == VK_LBUTTON) {
    button = swapped ? MBT_RIGHT : MBT_LEFT;
  } else if (mouse.button == VK_RBUTTON) {
    button = swapped ? MBT_LEFT : MBT_RIGHT;
  }
  if (!mouse.released) {
    input_sent();
  }
  const bool released = mouse.released;
  const int clicks = mouse.clicks;
  send_mouse(id, [event, button, released, clicks](CefRefPtr<CefBrowserHost> host) {
    host->SendMouseClickEvent(event, button, released, clicks);
  });
}

// Whether a page has the keyboard and the game's window is in front (the page keyboard's thread).
bool page_wants_keys() {
  HWND window = game_window.load();
  return window && GetForegroundWindow() == window && !IsIconic(window) && focused_view() != 0;
}

// A key from the page keyboard's thread: to the focused page, as the window's key messages would
// have brought it.
void page_key(const page_keyboard::Key& key) {
  HWND window = game_window.load();
  const int id = focused_view();
  if (id == 0 || !window) {
    return;
  }
  const bool control = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool system = key.alt && !control;
  if (system && (key.virtual_key == VK_F4 || key.virtual_key == VK_TAB)) {
    return;  // Alt+F4 and Alt+Tab belong to Windows
  }
  if (key.virtual_key == VK_LWIN || key.virtual_key == VK_RWIN) {
    return;
  }
  bool on_screen = false;
  bool page_steered = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    auto view = find_view(id);
    if (!view) {
      return;
    }
    on_screen = view->screen.active;
    page_steered = steered(*view);
  }
  // A screen in the world with the focus: Escape gives the mouse and keyboard back to the game
  // whatever page it shows, and the owner hears webViewUnfocused.
  if (!key.released && !key.alt && key.virtual_key == VK_ESCAPE && on_screen) {
    escape_taken.store(GetTickCount64());
    set_focus(id, false);
    queue_event(id, "webViewUnfocused", JsonObject().field("reason", "escape"));
    note("WEB view %d: Escape gave the input back to the game", id);
    return;
  }
  if (!key.released) {
    last_key_message.store(GetTickCount64());
    input_sent();
  }
  const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(window, nullptr));
  const UINT scan = key_text::scan_code_in(layout, key.virtual_key, key.scan_code);
  CefKeyEvent event;
  event.windows_key_code = static_cast<int>(key.virtual_key);
  event.native_key_code = static_cast<int>(scan | (key.extended ? 0xE000u : 0u));
  event.is_system_key = system;
  event.modifiers = static_cast<uint32_t>(async_modifiers());
  if (!key.released && key.repeat) {
    event.modifiers |= EVENTFLAG_IS_REPEAT;
  }
  event.type = key.released ? KEYEVENT_KEYUP : KEYEVENT_RAWKEYDOWN;
  std::wstring typed;
  if (!key.released) {
    // The keyboard as Windows has it now, toggles (Caps Lock) included: GetKeyState(0) brings this
    // thread's copy up to date first.
    BYTE state[256]{};
    GetKeyState(0);
    if (GetKeyboardState(state)) {
      for (int modifier : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LSHIFT, VK_RSHIFT, VK_LCONTROL,
                           VK_RCONTROL, VK_LMENU, VK_RMENU}) {
        state[modifier] = (GetAsyncKeyState(modifier) & 0x8000) ? 0x80 : 0;
      }
      state[VK_CAPITAL] = static_cast<BYTE>(GetKeyState(VK_CAPITAL) & 0x01);
      state[VK_NUMLOCK] = static_cast<BYTE>(GetKeyState(VK_NUMLOCK) & 0x01);
      typed = typed_with(state, window, key.virtual_key, scan);
    }
  }
  // On a screen with a bar, the keys go to the part clicked last.
  send_key(page_steered ? keys_part(id) : id, event, std::move(typed));
}

}  // namespace

bool handle_window_message(void* window_handle, unsigned message, std::uintptr_t wparam,
                           std::intptr_t lparam, std::intptr_t& result) {
  HWND window = static_cast<HWND>(window_handle);
  if ((message == WM_KEYDOWN || message == WM_KEYUP) && wparam == VK_ESCAPE) {
    const ULONGLONG taken = escape_taken.load();
    if (taken != 0 && GetTickCount64() - taken < kEscapeTakenMs) {
      if (message == WM_KEYUP) {
        escape_taken.store(0);
      }
      result = 0;
      return true;  // the Escape that let a world screen go
    }
  }
  int id = 0;
  int view_x = 0;
  int view_y = 0;
  HCURSOR cursor = nullptr;
  Screen screen;
  bool page_steered = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    id = view_holding_input();
    auto view = find_view(id);
    if (!view) {
      return false;
    }
    view_x = view->options.x;
    view_y = view->options.y;
    cursor = view->cursor;
    screen = view->screen;
    page_steered = steered(*view);
  }
  // A screen in the world's texture with its own page pointer (steer_page_pointer): the window's
  // pointer is hidden, its moves are the page pointer's, and clicks land where the page pointer is.
  if (page_steered) {
    result = 0;
    CefMouseEvent at;
    int part = id;
    const bool pointer = page_pointer_event(id, at, part);
    switch (message) {
      case WM_SETCURSOR:
        SetCursor(nullptr);
        result = TRUE;
        return true;
      case WM_MOUSEMOVE:
        return true;
      case WM_LBUTTONDOWN:
      case WM_LBUTTONUP:
      case WM_LBUTTONDBLCLK:
      case WM_RBUTTONDOWN:
      case WM_RBUTTONUP:
      case WM_MBUTTONDOWN:
      case WM_MBUTTONUP: {
        if (!pointer) {
          return true;
        }
        cef_mouse_button_type_t button = MBT_LEFT;
        if (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) {
          button = MBT_RIGHT;
        } else if (message == WM_MBUTTONDOWN || message == WM_MBUTTONUP) {
          button = MBT_MIDDLE;
        }
        const bool released =
            message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP;
        const int clicks = message == WM_LBUTTONDBLCLK ? 2 : 1;
        if (!released) {
          input_sent();
          give_keys(id, part);
        }
        send_mouse(part, [at, button, released, clicks](CefRefPtr<CefBrowserHost> host) {
          host->SendMouseClickEvent(at, button, released, clicks);
        });
        return true;
      }
      case WM_MOUSEWHEEL:
      case WM_MOUSEHWHEEL: {
        if (!pointer) {
          return true;
        }
        const int delta = GET_WHEEL_DELTA_WPARAM(static_cast<WPARAM>(wparam));
        const bool horizontal = message == WM_MOUSEHWHEEL;
        send_mouse(part, [at, delta, horizontal](CefRefPtr<CefBrowserHost> host) {
          host->SendMouseWheelEvent(at, horizontal ? delta : 0, horizontal ? 0 : delta);
        });
        return true;
      }
      default:
        break;
    }
  }
  WPARAM w = static_cast<WPARAM>(wparam);
  LPARAM l = static_cast<LPARAM>(lparam);
  result = 0;
  if (message == kRetakeKeys) {
    // keep_keys saw keys typed that no key message brought: the window takes the
    // keyboard focus on its own thread and the view its browser focus.
    HWND before = GetFocus();
    SetFocus(window);
    refocus(id);
    note("WEB view %d: keys typed but none reached the window (focus %p); keyboard taken back", id,
         static_cast<void*>(before));
    return true;
  }
  switch (message) {
    case WM_SETFOCUS:
      // The window has the keyboard again (back from an Alt+Tab): so has the focused view.
      refocus(id);
      return false;
    case WM_KILLFOCUS:
      clear_dead_key();
      return false;
    case WM_ACTIVATE:
      if (LOWORD(w) != WA_INACTIVE) {
        refocus(id);
      } else {
        clear_dead_key();
      }
      return false;
    case WM_SETCURSOR:
      if (LOWORD(l) != HTCLIENT || !cursor) {
        return false;
      }
      SetCursor(cursor);
      result = TRUE;
      return true;
    case WM_MOUSEMOVE: {
      if (page_keyboard::active()) {
        return true;  // the page keyboard's thread moves the page's pointer
      }
      CefMouseEvent event =
          view_point(window, {GET_X_LPARAM(l), GET_Y_LPARAM(l)}, view_x, view_y, screen);
      send_mouse(
          id, [event](CefRefPtr<CefBrowserHost> host) { host->SendMouseMoveEvent(event, false); });
      return true;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK: {
      if (page_keyboard::active()) {
        return true;  // the page keyboard's thread already gave the page this click
      }
      CefMouseEvent event =
          view_point(window, {GET_X_LPARAM(l), GET_Y_LPARAM(l)}, view_x, view_y, screen);
      cef_mouse_button_type_t button = MBT_LEFT;
      if (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP || message == WM_RBUTTONDBLCLK) {
        button = MBT_RIGHT;
      } else if (message == WM_MBUTTONDOWN || message == WM_MBUTTONUP ||
                 message == WM_MBUTTONDBLCLK) {
        button = MBT_MIDDLE;
      }
      bool released = message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP;
      bool twice =
          message == WM_LBUTTONDBLCLK || message == WM_RBUTTONDBLCLK || message == WM_MBUTTONDBLCLK;
      if (released) {
        ReleaseCapture();
      } else {
        SetCapture(window);
        input_sent();
      }
      send_mouse(id, [event, button, released, twice](CefRefPtr<CefBrowserHost> host) {
        host->SendMouseClickEvent(event, button, released, twice ? 2 : 1);
      });
      return true;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
      POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};  // screen coordinates
      ScreenToClient(window, &point);
      CefMouseEvent event = view_point(window, point, view_x, view_y, screen);
      int delta = GET_WHEEL_DELTA_WPARAM(w);
      bool horizontal = message == WM_MOUSEHWHEEL;
      send_mouse(id, [event, delta, horizontal](CefRefPtr<CefBrowserHost> host) {
        host->SendMouseWheelEvent(event, horizontal ? delta : 0, horizontal ? 0 : delta);
      });
      return true;
    }
    case WM_SYSKEYDOWN:
      if (w == VK_F4 || w == VK_TAB) {
        return false;  // Alt+F4 and Alt+Tab belong to Windows
      }
      [[fallthrough]];
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: {
      if (page_keyboard::active()) {
        return true;  // the page keyboard's thread already gave the page this key
      }
      // A screen in the world with the focus: Escape gives the mouse and keyboard back to the game
      // whatever page it shows (one of another site never hands them back by itself), and the
      // owner hears webViewUnfocused.
      if (message == WM_KEYDOWN && w == VK_ESCAPE && screen.active) {
        set_focus(id, false);
        queue_event(id, "webViewUnfocused", JsonObject().field("reason", "escape"));
        note("WEB view %d: Escape gave the input back to the game", id);
        return true;
      }
      if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) {
        last_key_message.store(GetTickCount64());
        input_sent();
      }
      CefKeyEvent event;
      event.windows_key_code = static_cast<int>(w);
      event.native_key_code = scan_code_of(l);
      event.is_system_key = message == WM_SYSKEYDOWN || message == WM_SYSKEYUP;
      event.modifiers = static_cast<uint32_t>(key_modifiers());
      bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
      if (down && (l & (1LL << 30)) != 0) {
        event.modifiers |= EVENTFLAG_IS_REPEAT;
      }
      event.type = down ? KEYEVENT_RAWKEYDOWN : KEYEVENT_KEYUP;
      std::wstring typed = down ? typed_text(window, w, l) : std::wstring();
      // On a screen with a bar, the keys go to the part clicked last.
      send_key(page_steered ? keys_part(id) : id, event, std::move(typed));
      return true;
    }
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_DEADCHAR:
    case WM_SYSDEADCHAR:
      return true;  // the text was taken from the key press
    default:
      return false;
  }
}

void set_screen_size(int width, int height) {
  std::vector<int> filling;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (width == screen_width && height == screen_height) {
      return;
    }
    int old_width = screen_width;
    int old_height = screen_height;
    screen_width = width;
    screen_height = height;
    for (const auto& entry : views) {
      ViewOptions& options = entry.second->options;
      if (options.width <= 0 || options.height <= 0) {
        filling.push_back(entry.first);
        continue;
      }
      // A view made as large as the screen (open with Web.screenSize()) covers the
      // whole screen: it keeps covering it when the resolution changes, so its page lays out
      // for the new size instead of staying cut off or small.
      bool covers_screen = options.x == 0 && options.y == 0 && old_width > 0 && old_height > 0 &&
                           options.width == old_width && options.height == old_height;
      if (covers_screen && width > 0 && height > 0) {
        options.width = width;
        options.height = height;
        filling.push_back(entry.first);
      }
    }
  }
  for (int id : filling) {
    with_browser(id, [](View& view) { view.browser->GetHost()->WasResized(); });
  }
}

void set_world_texture_source(WorldTextureSource source) {
  world_texture_source.store(source);
}

void screen_size(int& width, int& height) {
  std::lock_guard<std::mutex> lock(state_mutex);
  width = screen_width;
  height = screen_height;
}

bool any_visible() {
  std::lock_guard<std::mutex> lock(state_mutex);
  for (const auto& entry : views) {
    const ViewFrame& frame = entry.second->frame;
    if (entry.second->options.visible && frame.ready()) {
      return true;
    }
  }
  return false;
}

namespace {

// The anchor's place on screen with the current camera (state_mutex held); false when it has none.
bool anchor_position(const Anchor& anchor, float width, float height, int& x, int& y) {
  if (!camera_valid || width <= 0 || height <= 0) {
    return false;
  }
  const float* m = camera_matrix;
  const float dx = anchor.x - m[3];
  const float dy = anchor.y - m[7];
  const float dz = anchor.z - m[11];
  const float right = dx * m[0] + dy * m[4] + dz * m[8];
  const float forward = dx * m[1] + dy * m[5] + dz * m[9];
  const float up = dx * m[2] + dy * m[6] + dz * m[10];
  if (forward <= kNearPlane) {
    return false;
  }
  const float tan_half = std::tan(camera_fov / 2);
  const float aspect = width / height;
  const float screen_x = (1 + right / (forward * tan_half * aspect)) * 0.5f * width;
  const float screen_y = (1 - up / (forward * tan_half)) * 0.5f * height;
  if (screen_x < 0 || screen_x > width || screen_y < 0 || screen_y > height) {
    return false;
  }
  x = static_cast<int>(std::lround(screen_x)) + anchor.offset_x;
  y = static_cast<int>(std::lround(screen_y)) + anchor.offset_y;
  return true;
}

}  // namespace

void paint(ID2D1DeviceContext* canvas, float width, float height) {
  if (!canvas || !ensure_present_device(canvas)) {
    return;
  }
  // The copies from frame textures that finished on the GPU, asked without waiting (the present
  // must not wait on D3D11On12): their textures go back to the frame thread below.
  const auto now = std::chrono::steady_clock::now();
  for (auto& entry : present_views) {
    PresentView& target = entry.second;
    if (target.reading < 0) {
      continue;
    }
    const UINT flags =
        now - target.read_since > kReadFlushDelay ? 0 : D3D11_ASYNC_GETDATA_DONOTFLUSH;
    const HRESULT result = present_context->GetData(target.read_query.Get(), nullptr, 0, flags);
    if (FAILED(result)) {
      // The slot cannot be returned safely. Retire this generation through readback.
      stop_sharing(entry.first);
      target.reading = -1;
    } else if (result == S_OK) {
      reads_done.push_back({entry.first, target.reading, target.copied_generation});
      target.reading = -1;
    }
  }
  struct Drawn {
    int id;
    int z;
    int x;
    int y;
    ViewFrame frame;
    // A view on a screen in the world: drawn through this perspective transform.
    bool on_screen = false;
    float transform[16] = {};
    // A view drawn into the game's texture of a model in the world, and its page pointer.
    bool in_world = false;
    bool pointer = false;
    float pointer_x = 0;
    float pointer_y = 0;
    // Its bar (screen_view bar) and the bar's height; or, for the bar itself, only its frame is
    // kept fresh here, drawn with its screen.
    int bar = 0;
    int bar_height = 0;
    bool bar_part = false;
    int texture_width = 0;
    int texture_height = 0;
    // The frame texture to copy a new frame from, -1 when the copy already holds the newest.
    int read = -1;
  };
  std::vector<Drawn> drawn;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    for (const ReadDone& done : reads_done) {
      auto view = find_view(done.id);
      if (view && view->frame.generation == done.generation) {
        frame_slots::end_read(view->frame.slots, done.slot);
      }
    }
    reads_done.clear();
    // A drawn view's new frame, if it has one: its texture is marked read until the copy ends.
    // One copy a view at a time.
    auto start_copy = [](View& view, Drawn& item) {
      if (view.frame.pixels || !view.frame.ready()) {
        return;
      }
      PresentView& target = present_views[view.id];
      if (target.reading >= 0 && target.copied_generation == view.frame.generation) {
        return;
      }
      if (target.copied_generation != view.frame.generation) {
        target.copied = 0;
        target.copied_generation = view.frame.generation;
      }
      item.read = frame_slots::start_read(view.frame.slots, target.copied);
    };
    std::set<int> bars;
    for (const auto& entry : views) {
      const Screen& screen = entry.second->screen;
      if (screen.active && screen.texture && screen.bar) {
        bars.insert(screen.bar);
      }
    }
    for (const auto& entry : views) {
      View& view = *entry.second;
      view.screen.drawn = false;
      if (!view.options.visible || !view.frame.ready()) {
        continue;
      }
      if (bars.count(view.id)) {
        Drawn part{view.id, view.options.z_index, 0, 0, view.frame};
        part.bar_part = true;
        start_copy(view, part);
        drawn.push_back(part);
        continue;
      }
      int x = view.options.x;
      int y = view.options.y;
      // An anchored view is placed with this frame's camera, so it stays on its point while the
      // camera turns (placed by a script it trailed the camera, live).
      if (view.anchor.active && !anchor_position(view.anchor, width, height, x, y)) {
        continue;
      }
      Drawn item{view.id, view.options.z_index, x, y, view.frame};
      // A view on a screen in the world: its corners projected with this frame's camera, not
      // drawn while a corner is behind the camera or the camera is behind the screen. With a bar
      // the screen is the bar and the page under it.
      if (view.screen.active && view.screen.texture && view.screen.bar) {
        auto bar = find_view(view.screen.bar);
        if (bar && bar->frame.width == view.frame.width) {
          item.bar = bar->id;
          item.bar_height = bar->frame.height;
        }
      }
      if (view.screen.active) {
        bool placed = camera_valid && width > 0 && height > 0;
        const world_screen::Camera camera{camera_matrix, camera_fov};
        placed = placed && world_screen::facing_camera(camera, view.screen.corners);
        float quad[8] = {};
        for (int corner = 0; corner < 4 && placed; ++corner) {
          placed = world_screen::project(camera, view.screen.corners.points.data() + corner * 3,
                                         width, height, quad[corner * 2], quad[corner * 2 + 1]);
        }
        placed = placed &&
                 world_screen::page_to_quad(quad, static_cast<float>(view.frame.width),
                                            static_cast<float>(view.frame.height + item.bar_height),
                                            item.transform);
        if (placed) {
          view.screen.drawn = true;
          std::copy(item.transform, item.transform + 16, view.screen.transform);
        }
        // A view in the world's texture goes on whether the camera sees it or not (the transform
        // only takes the mouse); one drawn over the frame only while it is placed.
        if (view.screen.texture) {
          item.in_world = true;
          item.texture_width = view.screen.texture_width;
          item.texture_height = view.screen.texture_height;
          item.pointer = page_pointer.view == view.id;
          item.pointer_x = page_pointer.x;
          item.pointer_y = page_pointer.y;
        } else if (placed) {
          item.on_screen = true;
        } else {
          continue;
        }
      }
      start_copy(view, item);
      drawn.push_back(item);
    }
  }
  // A hidden view can still have a copy in flight. Keep polling until it finishes.
  for (auto it = present_views.begin(); it != present_views.end();) {
    bool alive = std::any_of(drawn.begin(), drawn.end(),
                             [&](const Drawn& item) { return item.id == it->first; });
    if (alive || it->second.reading >= 0) {
      ++it;
      continue;
    }
    repaint_asked.erase(it->first);
    it = present_views.erase(it);
  }
  for (auto it = world_textures.begin(); it != world_textures.end();) {
    bool in_world = std::any_of(drawn.begin(), drawn.end(), [&](const Drawn& item) {
      return item.id == it->first && item.in_world;
    });
    it = in_world ? std::next(it) : world_textures.erase(it);
  }
  // Bars first, so their screens draw them with this frame.
  std::sort(drawn.begin(), drawn.end(), [](const Drawn& left, const Drawn& right) {
    if (left.bar_part != right.bar_part) {
      return left.bar_part;
    }
    return left.z != right.z ? left.z < right.z : left.id < right.id;
  });
  for (const Drawn& item : drawn) {
    PresentView& target = present_views[item.id];
    if (item.frame.pixels) {
      if (!show_memory_frame(canvas, target, item.frame)) {
        continue;
      }
    } else {
      if (target.generation != item.frame.generation) {
        if (!open_present_view(canvas, target, item.frame)) {
          if (item.read >= 0) {
            reads_done.push_back({item.id, item.read, item.frame.generation});
          }
          stop_sharing(item.id);
          continue;
        }
      }
      // Only a new frame is copied, from the texture start_read marked; the frame thread keeps
      // out of it until the copy ends on the GPU.
      if (item.read >= 0) {
        if (!target.read_query) {
          D3D11_QUERY_DESC query{D3D11_QUERY_EVENT, 0};
          if (FAILED(present_device->CreateQuery(&query, &target.read_query))) {
            reads_done.push_back({item.id, item.read, item.frame.generation});
            target.copied = 0;
            stop_sharing(item.id);
            continue;
          }
        }
        present_context->CopyResource(target.copy.Get(), target.shared[item.read].Get());
        present_context->End(target.read_query.Get());
        target.reading = item.read;
        target.read_since = now;
      }
    }
    if (item.bar_part) {
      continue;
    }
    if (item.in_world) {
      ScreenBar bar;
      if (item.bar) {
        auto part = present_views.find(item.bar);
        bar.height = item.bar_height;
        bar.bitmap = part != present_views.end() ? part->second.bitmap.Get() : nullptr;
      }
      const ScreenPointer pointer{item.pointer, item.pointer_x, item.pointer_y};
      copy_to_world(canvas, item.id, item.frame, target, bar, pointer, item.texture_width,
                    item.texture_height);
      continue;
    }
    if (item.on_screen) {
      D2D1_MATRIX_4X4_F perspective = {};
      for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
          perspective.m[row][column] = item.transform[row * 4 + column];
        }
      }
      const D2D1_RECT_F page = D2D1::RectF(0, 0, static_cast<float>(item.frame.width),
                                           static_cast<float>(item.frame.height));
      canvas->DrawBitmap(target.bitmap.Get(), &page, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr,
                         &perspective);
      continue;
    }
    float left = static_cast<float>(item.x);
    float top = static_cast<float>(item.y);
    canvas->DrawBitmap(target.bitmap.Get(),
                       D2D1::RectF(left, top, left + static_cast<float>(item.frame.width),
                                   top + static_cast<float>(item.frame.height)));
  }
}

}  // namespace kcds::web
