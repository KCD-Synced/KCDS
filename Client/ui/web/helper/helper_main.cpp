// kcds-web-helper.exe: CEF's renderer, GPU and utility processes for resource web views.
//
// In the renderer it gives every page the bridge function sendToGame(name, json): the name must be
// a string and the payload a string or null, as the page bridge contract says. The call goes to
// the browser process (the game client DLL), which checks the frame's origin against the view's
// lock and hands it to the owning resource. It also reports when an editable element gains or
// loses the focus, so the game can stop routing keys while the player types.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <cwchar>
#include <map>

#include "include/cef_app.h"
#include "include/cef_render_process_handler.h"
#include "include/cef_v8.h"
#include "web_protocol.hpp"

namespace {

namespace protocol = kcds::web::protocol;

// A page's threads in its renderer run above the game's busy threads
// (Client/ui/web/above_game.hpp): its main thread (script, layout, the input), its compositor (the
// frames) and its IO thread (the messages to and from the game). Chromium moves the whole process
// between normal and idle priority as its views show and hide, so the threads themselves are
// raised; they keep it.
void raise_page_threads() {
  static const wchar_t* const kNames[] = {L"CrRendererMain", L"Compositor",
                                          L"Chrome_ChildIOThread"};
  HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (threads == INVALID_HANDLE_VALUE) {
    return;
  }
  const DWORD self = GetCurrentProcessId();
  THREADENTRY32 entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL more = Thread32First(threads, &entry); more; more = Thread32Next(threads, &entry)) {
    if (entry.th32OwnerProcessID != self) {
      continue;
    }
    HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION,
                               FALSE, entry.th32ThreadID);
    if (!thread) {
      continue;
    }
    PWSTR name = nullptr;
    if (SUCCEEDED(GetThreadDescription(thread, &name)) && name) {
      for (const wchar_t* wanted : kNames) {
        if (std::wcscmp(name, wanted) == 0) {
          SetThreadPriority(thread, THREAD_PRIORITY_HIGHEST);
        }
      }
      LocalFree(name);
    }
    CloseHandle(thread);
  }
  CloseHandle(threads);
}

// window.sendToGame(name, json)
class PageEventCall : public CefV8Handler {
 public:
  bool Execute(const CefString& /*name*/, CefRefPtr<CefV8Value> /*object*/,
               const CefV8ValueList& arguments, CefRefPtr<CefV8Value>& result,
               CefString& exception) override {
    if (well_formed(arguments)) {
      forward_to_browser(arguments);
      result = CefV8Value::CreateUndefined();
    } else {
      exception = "sendToGame(name, json) takes an event name and a string or null";
    }
    return true;
  }

 private:
  static bool well_formed(const CefV8ValueList& arguments) {
    return arguments.size() == 2 && arguments[0]->IsString() &&
           (arguments[1]->IsNull() || arguments[1]->IsString());
  }

  // Name, payload and the sending page's address go to the browser process.
  static void forward_to_browser(const CefV8ValueList& arguments) {
    CefRefPtr<CefFrame> page = CefV8Context::GetCurrentContext()->GetFrame();
    CefRefPtr<CefProcessMessage> call = CefProcessMessage::Create(protocol::kCallEvent);
    CefRefPtr<CefListValue> fields = call->GetArgumentList();
    fields->SetString(0, arguments[0]->GetStringValue());
    fields->SetString(2, page->GetURL());
    if (arguments[1]->IsNull()) {
      fields->SetNull(1);
    } else {
      fields->SetString(1, arguments[1]->GetStringValue());
    }
    page->SendProcessMessage(PID_BROWSER, call);
  }

  IMPLEMENT_REFCOUNTING(PageEventCall);
};

class HelperApp : public CefApp, public CefRenderProcessHandler {
 public:
  void OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar) override {
    protocol::register_schemes(registrar);
  }

  CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override {
    return this;
  }

  void OnContextCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                        CefRefPtr<CefV8Context> context) override {
    (void)browser;
    (void)frame;
    raise_page_threads();
    CefRefPtr<CefV8Value> function = CefV8Value::CreateFunction("sendToGame", new PageEventCall());
    context->GetGlobal()->SetValue("sendToGame", function, V8_PROPERTY_ATTRIBUTE_READONLY);
  }

  void OnFocusedNodeChanged(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                            CefRefPtr<CefDOMNode> node) override {
    bool editable = node && node->IsEditable();
    bool& editing = editing_[browser ? browser->GetIdentifier() : 0];
    if (editable == editing) {
      return;
    }
    editing = editable;
    if (!frame) {
      return;
    }
    CefRefPtr<CefProcessMessage> message = CefProcessMessage::Create(protocol::kInputFocus);
    message->GetArgumentList()->SetBool(0, editable);
    frame->SendProcessMessage(PID_BROWSER, message);
  }

 private:
  std::map<int, bool> editing_;  // per browser: an editable element has the focus

  IMPLEMENT_REFCOUNTING(HelperApp);
};

}  // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
  // Above the game's busy threads (above_game.hpp): a page's renderer otherwise ran only every few
  // seconds while the game took every core, and typed keys and clicks showed that late. Chromium
  // sets a renderer's priority again (raise_page_threads); its GPU and utility processes keep this.
  SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
  CefMainArgs arguments(instance);
  CefRefPtr<HelperApp> application = new HelperApp();
  return CefExecuteProcess(arguments, application, nullptr);
}
