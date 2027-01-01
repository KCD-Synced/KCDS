#include "voice_settings_page.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../appearance/cut/cut_quality.hpp"
#include "../camera/camera_setting.hpp"
#include "../native_ui/native_ui.hpp"
#include "../web/web_audio.hpp"
#include "MinHook.h"
#include "kcd2s/sdk/value.hpp"
#include "voice_client.hpp"

namespace kcds::runtime::voice::settings_page {
namespace {

namespace sdk = kcd2s::sdk;
namespace cut = kcds::runtime::appearance::cut;
namespace camera = kcds::runtime::camera;

using SoundPage = std::int64_t(__fastcall*)(void* settings, void* page);
using ReadVolumes = float*(__fastcall*)(void* settings, float* out);
using ValueEvent = std::int64_t(__fastcall*)(void* settings, void* id, float value);
using ChoiceEvent = std::int64_t(__fastcall*)(void* settings, void* id, unsigned choice);
using ApplyVolumes = double(__fastcall*)(void* settings, const float* volumes, char refresh);

SoundPage original_sound_page = nullptr;
ReadVolumes original_read_volumes = nullptr;
ValueEvent original_value_event = nullptr;
ChoiceEvent original_choice_event = nullptr;
ApplyVolumes original_apply_volumes = nullptr;
Logger log_line = nullptr;

// The list container of the page's rows (menu_buttons.xml: rows without a Container are in 0).
constexpr std::int64_t kListContainer = 0;
constexpr const char* kMenuElement = "Menu";

// The rows' ids: the game's button names know none of them.
constexpr const char* kVolume = "KcdsVoiceVolume";
constexpr const char* kMicVolume = "KcdsVoiceMicVolume";
constexpr const char* kMicTest = "KcdsVoiceMicTest";
constexpr const char* kMode = "KcdsVoiceMode";
constexpr const char* kSensitivity = "KcdsVoiceSensitivity";
constexpr const char* kInput = "KcdsVoiceInput";
constexpr const char* kOutput = "KcdsVoiceOutput";
constexpr const char* kEcho = "KcdsVoiceEcho";
constexpr const char* kNoise = "KcdsVoiceNoise";
constexpr const char* kTalkingIcons = "KcdsVoiceTalkingIcons";
constexpr const char* kOwnMic = "KcdsVoiceOwnMic";
// The third-person camera's rows (camera/camera_setting.hpp), on the same page.
constexpr const char* kCameraWheel = "KcdsCameraWheel";
constexpr const char* kCameraDistance = "KcdsCameraDistance";
constexpr const char* kCameraShoulder = "KcdsCameraShoulder";
constexpr const char* kCameraMovement = "KcdsCameraMovement";
// The web views' sound (web/web_audio.hpp), on the same page.
constexpr const char* kBrowserVolume = "KcdsBrowserVolume";
constexpr const char* kModelCuts = "KcdsModelCuts";

// Raised on the game thread while the game builds its sound page.
// The KCDS page is shown (its microphone meter moves). Its rows apply and save at once, so leaving
// it, by Back or Esc, keeps them.
bool page_open = false;

// The device lists the choices were built from: a choice's id is its place here plus one (0 is
// the computer's default).
std::vector<std::string> shown_inputs;
std::vector<std::string> shown_outputs;

sdk::Value call(const char* function, sdk::Value::Array args) {
  return kcds::runtime::native_ui::request(
      sdk::Value(sdk::Value::Map{{"op", sdk::Value(std::string("elementCall"))},
                                 {"name", sdk::Value(std::string(kMenuElement))},
                                 {"instance", sdk::Value(std::int64_t{0})},
                                 {"fn", sdk::Value(std::string(function))},
                                 {"args", sdk::Value(std::move(args))}}));
}

// A heading over the rows added after it, as the game's Controls page heads its groups (the menu
// movie's SetGroup: an id, the text shown and the place, -1 for next in line).
void add_heading(const char* id, const char* label) {
  call("SetGroup", sdk::Value::Array{sdk::Value(std::string(id)), sdk::Value(std::string(label)),
                                     sdk::Value(std::int64_t{-1})});
}

void add_slider(const char* id, const char* label, float value, float least, float most,
                const char* tooltip, bool disabled = false) {
  call("AddValueButton",
       sdk::Value::Array{sdk::Value(std::string(id)), sdk::Value(kListContainer),
                         sdk::Value(std::string(label)), sdk::Value(double(value)),
                         sdk::Value(double(least)), sdk::Value(double(most)),
                         sdk::Value(std::string(tooltip)), sdk::Value(disabled)});
}

void add_choice(const char* id, const char* label, const std::vector<std::string>& options,
                int chosen, const char* tooltip) {
  call("AddChoicesButton",
       sdk::Value::Array{sdk::Value(std::string(id)), sdk::Value(kListContainer),
                         sdk::Value(std::string(label)), sdk::Value(std::string(tooltip)),
                         sdk::Value(false)});
  for (std::size_t index = 0; index < options.size(); ++index) {
    call("AddChoiceOption",
         sdk::Value::Array{sdk::Value(std::int64_t(index)), sdk::Value(std::string(id)),
                           sdk::Value(kListContainer), sdk::Value(options[index]),
                           sdk::Value(std::string()), sdk::Value(false)});
  }
  call("SetChoice", sdk::Value::Array{sdk::Value(std::string(id)), sdk::Value(kListContainer),
                                      sdk::Value(std::int64_t(chosen))});
}

void add_switch(const char* id, const char* label, bool on, const char* tooltip) {
  add_choice(id, label, {"Off", "On"}, on ? 1 : 0, tooltip);
}

// The device choice: the computer's default first, then each device by name.
int device_choice(const std::vector<std::string>& devices, const std::string& chosen) {
  for (std::size_t index = 0; index < devices.size(); ++index) {
    if (devices[index] == chosen) {
      return int(index) + 1;
    }
  }
  return 0;
}

std::vector<std::string> device_options(const std::vector<std::string>& devices) {
  std::vector<std::string> options{"Default"};
  options.insert(options.end(), devices.begin(), devices.end());
  return options;
}

void add_rows() {
  const Settings values = kcds::runtime::voice::saved_settings();
  shown_inputs = kcds::runtime::voice::input_devices();
  shown_outputs = kcds::runtime::voice::output_devices();
  add_heading("kcds_voice", "Voice chat");
  add_slider(kVolume, "Voice chat volume", values.output_volume, 0.0f, 2.0f,
             "How loud the other players' voices are.");
  add_slider(kMicVolume, "Microphone volume", values.input_volume, 0.0f, 4.0f,
             "How loud your voice is for the others.");
  // frame() sets it to the microphone's level (a disabled slider shows no value).
  add_slider(kMicTest, "Microphone test", 0.0f, 0.0f, 1.0f, "Speak: the bar moves.");
  add_choice(kMode, "Voice chat talk mode", {"Push to talk", "By voice", "Open microphone"},
             int(values.talk_by),
             "Push to talk sends your voice while you hold the talk key (Key bindings). An open "
             "microphone is heard all the time, until you press the mute key.");
  add_slider(kSensitivity, "Voice activation sensitivity",
             kcds::runtime::voice::sensitivity_of(values.voice_threshold), 0.0f, 1.0f,
             "Higher opens the microphone for quieter speech.");
  add_choice(kInput, "Microphone", device_options(shown_inputs),
             device_choice(shown_inputs, values.input_device), "");
  add_choice(kOutput, "Voice chat output", device_options(shown_outputs),
             device_choice(shown_outputs, values.output_device), "");
  add_switch(kEcho, "Echo cancellation", values.echo_cancellation,
             "For speakers: the others' voices are taken back out of your microphone.");
  add_switch(kNoise, "Noise removal", values.noise_removal,
             "Takes background noise out of your microphone. Turn it off to play an instrument.");
  add_switch(kTalkingIcons, "Talking icons", values.show_talking_icons,
             "A microphone beside the names of the players talking.");
  add_switch(kOwnMic, "Own microphone icon", values.show_own_mic,
             "Your voice indicator lights up while you are heard.");
  const camera::setting::Choices view = camera::setting::choices();
  add_heading("kcds_camera", "Third-person camera");
  add_choice(kCameraWheel, "Mouse wheel", {"Off", "Distance", "Distance and first person"},
             int(view.limits.wheel),
             "What the mouse wheel does with the camera. A server can allow less.");
  add_slider(kCameraDistance, "Farthest distance", view.limits.farthest,
             camera::view_steps::kPlayerLeastFarthest, camera::view_steps::kMostFarthest,
             "How far behind you the camera goes, in metres. A server can allow less.");
  add_choice(kCameraShoulder, "Camera position", {"Right shoulder", "Left shoulder", "Middle"},
             int(view.side), "Where the camera looks past you.");
  add_choice(kCameraMovement, "Movement", {"The game's own", "Free"}, view.free_movement ? 1 : 0,
             "Free: you turn to the way you walk and the camera stays. A server can forbid it.");
  add_heading("kcds_browser", "Browser");
  add_slider(kBrowserVolume, "Browser volume", kcds::runtime::web::audio::setting(), 0.0f, 1.0f,
             "How loud web pages play: screens in the world and the servers' pages.");
  add_heading("kcds_effects", "Effects");
  add_choice(kModelCuts, "Model cuts", {"Auto", "High", "Medium", "Low"},
             int(cut::chosen_quality()),
             "Lower settings animate fewer cuts and keep fewer fallen pieces. Auto follows the "
             "game's graphics settings.");
  if (log_line) {
    log_line("VOICE settings rows added to the KCDS page (%zu inputs, %zu outputs)",
             shown_inputs.size(), shown_outputs.size());
  }
}

// The game's Sound page is its own again: KCDS's rows are on the KCDS page.
std::int64_t __fastcall hooked_sound_page(void* settings, void* page) {
  page_open = false;
  return original_sound_page(settings, page);
}

float* __fastcall hooked_read_volumes(void* settings, float* out) {
  return original_read_volumes(settings, out);
}

const char* id_text(void* id) {
  const char* const* text = static_cast<const char* const*>(id);
  return text && *text ? *text : "";
}

std::string device_of(const std::vector<std::string>& devices, unsigned choice) {
  if (choice == 0 || choice > devices.size()) {
    return std::string();
  }
  return devices[choice - 1];
}

std::int64_t __fastcall hooked_value_event(void* settings, void* id, float value) {
  const std::string name = id_text(id);
  Settings values = kcds::runtime::voice::saved_settings();
  bool ours = true;
  if (name == kBrowserVolume) {
    // Heard at once, as the voice rows are.
    kcds::runtime::web::audio::set_setting(value);
    ours = false;
  } else if (name == kCameraDistance) {
    camera::setting::Choices view = camera::setting::choices();
    view.limits.farthest = value;
    camera::setting::set(view);
    ours = false;
  } else if (name == kVolume) {
    if (!std::isfinite(value)) {
      ours = false;
    } else {
      values.output_volume = std::clamp(value, 0.0f, 2.0f);
    }
  } else if (name == kMicVolume) {
    if (!std::isfinite(value)) {
      ours = false;
    } else {
      values.input_volume = std::clamp(value, 0.0f, 4.0f);
    }
  } else if (name == kSensitivity) {
    if (!std::isfinite(value)) {
      ours = false;
    } else {
      values.voice_threshold = kcds::runtime::voice::threshold_of(std::clamp(value, 0.0f, 1.0f));
    }
  } else {
    ours = false;
  }
  if (ours) {
    kcds::runtime::voice::set_settings(values);
  }
  // The game's handler ignores an id of ours, and frees the id.
  return original_value_event(settings, id, value);
}

// Saves a choice of the camera's rows; any other row is left alone.
void apply_camera_choice(const std::string& name, unsigned choice) {
  camera::setting::Choices view = camera::setting::choices();
  if (name == kCameraWheel) {
    view.limits.wheel = camera::view_steps::Wheel(choice);
  } else if (name == kCameraShoulder) {
    view.side = camera::view_steps::Side(choice);
  } else if (name == kCameraMovement) {
    view.free_movement = choice == 1;
  } else {
    return;
  }
  camera::setting::set(view);
}

std::int64_t __fastcall hooked_choice_event(void* settings, void* id, unsigned choice) {
  const std::string name = id_text(id);
  Settings values = kcds::runtime::voice::saved_settings();
  bool ours = true;
  if (name == kModelCuts) {
    if (choice <= unsigned(cut::Quality::Low)) {
      cut::choose_quality(cut::Quality(choice));
    }
    ours = false;
  } else if (name == kMode) {
    values.talk_by = choice <= unsigned(TalkBy::OpenMicrophone) ? TalkBy(choice) : TalkBy::Key;
  } else if (name == kInput) {
    values.input_device = device_of(shown_inputs, choice);
  } else if (name == kOutput) {
    values.output_device = device_of(shown_outputs, choice);
  } else if (name == kEcho) {
    values.echo_cancellation = choice == 1;
  } else if (name == kNoise) {
    values.noise_removal = choice == 1;
  } else if (name == kTalkingIcons) {
    values.show_talking_icons = choice == 1;
  } else if (name == kOwnMic) {
    values.show_own_mic = choice == 1;
  } else {
    ours = false;
    apply_camera_choice(name, choice);
  }
  if (ours) {
    kcds::runtime::voice::set_settings(values);
    if (log_line) {
      log_line("VOICE settings %s -> choice %u", name.c_str(), choice);
    }
  }
  return original_choice_event(settings, id, choice);
}

// Esc on the KCDS page leaves it as the game leaves its Sound page (it applies the volumes in
// effect, unchanged); the KCDS rows stay as they were set.
double __fastcall hooked_apply_volumes(void* settings, const float* volumes, char refresh) {
  page_open = false;
  return original_apply_volumes(settings, volumes, refresh);
}

bool hook(void* target, void* detour, void** original) {
  return MH_CreateHook(target, detour, original) == MH_OK;
}

}  // namespace

void add_kcds_rows() {
  page_open = true;
  add_rows();
}

void kcds_page_closed() {
  page_open = false;
}

void frame() {
  static auto shown_at = std::chrono::steady_clock::time_point{};
  if (!page_open) {
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  if (now - shown_at < std::chrono::milliseconds(100)) {
    return;
  }
  shown_at = now;
  const float meter = kcds::runtime::voice::meter_of(kcds::runtime::voice::input_level());
  call("SetValue", sdk::Value::Array{sdk::Value(std::string(kMicTest)), sdk::Value(kListContainer),
                                     sdk::Value(double(meter))});
}

bool install(const Natives& natives) {
  log_line = natives.log;
  if (!natives.sound_page || !natives.read_volumes || !natives.value_event ||
      !natives.choice_event || !natives.apply_volumes) {
    return false;
  }
  const bool created = hook(natives.sound_page, reinterpret_cast<void*>(hooked_sound_page),
                            reinterpret_cast<void**>(&original_sound_page)) &&
                       hook(natives.read_volumes, reinterpret_cast<void*>(hooked_read_volumes),
                            reinterpret_cast<void**>(&original_read_volumes)) &&
                       hook(natives.value_event, reinterpret_cast<void*>(hooked_value_event),
                            reinterpret_cast<void**>(&original_value_event)) &&
                       hook(natives.choice_event, reinterpret_cast<void*>(hooked_choice_event),
                            reinterpret_cast<void**>(&original_choice_event)) &&
                       hook(natives.apply_volumes, reinterpret_cast<void*>(hooked_apply_volumes),
                            reinterpret_cast<void**>(&original_apply_volumes));
  if (!created) {
    MH_RemoveHook(natives.sound_page);
    MH_RemoveHook(natives.read_volumes);
    MH_RemoveHook(natives.value_event);
    MH_RemoveHook(natives.choice_event);
    MH_RemoveHook(natives.apply_volumes);
    return false;
  }
  MH_EnableHook(natives.sound_page);
  MH_EnableHook(natives.read_volumes);
  MH_EnableHook(natives.value_event);
  MH_EnableHook(natives.choice_event);
  MH_EnableHook(natives.apply_volumes);
  return true;
}

}  // namespace kcds::runtime::voice::settings_page
