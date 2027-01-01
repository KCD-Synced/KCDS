// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "voice_client.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <vector>

#include "../appearance/outfit.hpp"
#include "../camera/photo_mode.hpp"
#include "../carts/cart_parts.hpp"
#include "../core/log.hpp"
#include "../loader_link/payload_link.hpp"
#include "../hud/hud_calls.hpp"
#include "../keybinds/bound_keys.hpp"
#include "../keybinds/keybinds.hpp"
#include "../knockout/body_state.hpp"
#include "../local_player/local_body.hpp"
#include "../physics/line_of_sight.hpp"
#include "../pose_animation/joint_turns.hpp"
#include "../props/prop_entity.hpp"
#include "../replicas/remote.hpp"
#include "../world/interior.hpp"
#include "../world/world_weather.hpp"
#include "listener_place.hpp"
#include "kcd2s/integration/player_stats.hpp"
#include "kcd2s/integration/replica_buffs.hpp"
#include "kcd2s/integration/script_channel.hpp"
#include "kcd2s/integration/voice_messages.hpp"
#include "kcd2s/voice/frame.hpp"
#include "kcds/voice/voice_engine.hpp"
#include "voice_indicator.hpp"
#include "voice_lipsync.hpp"

namespace kcds::runtime::voice {
namespace {

using kcds::game_client::log;
using kcds::voice::EngineStats;
using kcds::voice::TalkMode;
using kcds::voice::VoiceEngine;
namespace integration = kcd2s::integration;

constexpr const char* kTalkAction = "kcds_voice_talk";
constexpr const char* kTierAction = "kcds_voice_tier";
constexpr const char* kMuteAction = "kcds_voice_mute";
// An actor's soul (C_Soul) pointer.
constexpr std::size_t kActorSoul = 1640;

// Voice activation's threshold (how sure it must be that this is speech): hardest to open at a
// sensitivity of 0, easiest at 1.
constexpr float kThresholdHardest = 0.9f;
constexpr float kThresholdEasiest = 0.3f;

// The microphone's level goes to scripts this often, and this long after they last asked.
constexpr std::uint64_t kLevelEveryMilliseconds = 100;
constexpr std::uint64_t kLevelAskedForMilliseconds = 3000;
constexpr float kMostHearSelfSeconds = 30.0f;
constexpr std::size_t kMaxDeviceNameLength = 256;
constexpr std::uint64_t kDevicesCacheTtlMilliseconds = 1000;
constexpr std::uint64_t kScriptReopenCooldownMilliseconds = 500;

constexpr std::uint8_t kMuteByPlayer = 1u << 0;
constexpr std::uint8_t kMuteByScript = 1u << 1;

std::mutex engine_mutex;
// Intentionally non-CRT-destroyed: destroyed explicitly in on_unload("voice") during hot-unload,
// never from CRT atexit during DLL_PROCESS_DETACH when worker threads are already terminated and
// mutexes may be abandoned.
VoiceEngine* engine = nullptr;
std::atomic<DatagramSender> send_datagram{nullptr};

// Session-only overrides set by client scripts; never persisted to voice.json.
struct ScriptSettingsOverlay {
  std::optional<TalkBy> talk_by;
  std::optional<std::string> input_device;
  std::optional<std::string> output_device;
  std::optional<float> input_volume;
  std::optional<float> output_volume;
  std::optional<float> voice_threshold;
  std::optional<bool> echo_cancellation;
  std::optional<bool> noise_removal;
};

std::mutex settings_mutex;
std::mutex settings_write_mutex;
Settings player_settings;
ScriptSettingsOverlay script_overlay;
bool settings_read = false;
bool settings_dirty = false;
// Settings a script changed, for the engine thread: opening a device takes long, and the network
// thread must not wait for it. Protected by settings_mutex.
bool script_settings_pending = false;
bool script_devices_pending = false;
std::uint64_t script_settings_applied_at = 0;

std::atomic<std::uint8_t> self_mute_bits{0};
std::atomic<std::uint64_t> level_asked_at{0};
std::atomic<std::uint64_t> level_told_at{0};

// Snapshot cache for pump(): reset on session_ended() or runtime restart.
std::mutex pump_cache_mutex;
const void* pump_told_session = nullptr;
bool pump_told_any = false;
std::string pump_told_key;

// The devices' names a script asked for: read on the engine thread, told by the network thread.
struct DeviceNames {
  std::vector<std::string> inputs;
  std::vector<std::string> outputs;
};
std::atomic<bool> devices_asked{false};
std::mutex device_names_mutex;
std::optional<DeviceNames> device_names;
std::optional<DeviceNames> cached_script_devices;
std::uint64_t cached_script_devices_at = 0;

// Leaf lock protecting state, have_state, keyed_session, keyed_server, and heard_now across the
// engine, network, and session teardown threads. Lock order: network_mutex -> engine_mutex ->
// state_mutex (state_mutex never acquires another lock).
std::mutex state_mutex;
integration::VoiceState state;
bool have_state = false;
kcd2s::voice::KeyPair own_keys;
std::uint32_t keyed_session = 0;
// Talkers the server muffles (a gag), 0 to 1. Protected by engine_mutex.
std::map<std::uint32_t, float> muffled;

std::array<std::uint8_t, 32> keyed_server{};
bool tier_key_was_down = false;
bool mute_key_was_down = false;
std::vector<std::uint32_t> heard_now;
std::atomic<bool> was_talking{false};

// Test hooks (KCDS_TEST_HOOKS builds' kits only).
std::thread test_thread;
std::atomic<bool> test_running{false};
std::vector<float> test_speech;
std::size_t test_position = 0;
std::atomic<double> test_heard_energy{0.0};
std::atomic<std::uint64_t> test_heard_samples{0};
std::FILE* test_listen_file = nullptr;

std::string settings_path() {
  const char* base = std::getenv("LOCALAPPDATA");
  std::string path = base ? base : ".";
  return path + "\\KCDS\\voice.json";
}

// A small flat JSON object of this file's own writing: the keys in Settings, one per line.
std::string read_text_field(const std::string& text, const char* name) {
  const std::string key = std::string("\"") + name + "\": \"";
  const auto start = text.find(key);
  if (start == std::string::npos) {
    return {};
  }
  const auto from = start + key.size();
  const auto end = text.find('"', from);
  return end == std::string::npos ? std::string{} : text.substr(from, end - from);
}

float read_number_field(const std::string& text, const char* name, float fallback) {
  const std::string key = std::string("\"") + name + "\": ";
  const auto start = text.find(key);
  if (start == std::string::npos) {
    return fallback;
  }
  const float value = float(std::atof(text.c_str() + start + key.size()));
  return std::isfinite(value) ? value : fallback;
}

const char* mode_name(TalkBy talk_by) {
  switch (talk_by) {
    case TalkBy::Voice:
      return "voice";
    case TalkBy::OpenMicrophone:
      return "open";
    default:
      return "push";
  }
}

std::optional<TalkBy> parse_mode(const std::string& name) {
  if (name == "push") {
    return TalkBy::Key;
  }
  if (name == "voice") {
    return TalkBy::Voice;
  }
  if (name == "open") {
    return TalkBy::OpenMicrophone;
  }
  return std::nullopt;
}

TalkBy mode_of(const std::string& name) {
  return parse_mode(name).value_or(TalkBy::Key);
}

Settings sanitize_settings(Settings values) {
  if (values.input_device.size() > kMaxDeviceNameLength) {
    values.input_device.resize(kMaxDeviceNameLength);
  }
  if (values.output_device.size() > kMaxDeviceNameLength) {
    values.output_device.resize(kMaxDeviceNameLength);
  }
  values.input_volume =
      std::isfinite(values.input_volume) ? std::clamp(values.input_volume, 0.0f, 4.0f) : 1.0f;
  values.output_volume =
      std::isfinite(values.output_volume) ? std::clamp(values.output_volume, 0.0f, 2.0f) : 1.0f;
  values.voice_threshold =
      std::isfinite(values.voice_threshold)
          ? std::clamp(values.voice_threshold, kThresholdEasiest, kThresholdHardest)
          : 0.6f;
  return values;
}

// Under settings_mutex.
void read_settings_once() {
  if (settings_read) {
    return;
  }
  settings_read = true;
  std::ifstream file(settings_path());
  if (!file) {
    return;
  }
  std::stringstream text;
  text << file.rdbuf();
  const std::string all = text.str();
  player_settings.talk_by = mode_of(read_text_field(all, "mode"));
  player_settings.input_volume =
      std::clamp(read_number_field(all, "inputVolume", 1.0f), 0.0f, 4.0f);
  player_settings.output_volume =
      std::clamp(read_number_field(all, "outputVolume", 1.0f), 0.0f, 2.0f);
  player_settings.input_device = read_text_field(all, "inputDevice");
  if (player_settings.input_device.size() > kMaxDeviceNameLength) {
    player_settings.input_device.resize(kMaxDeviceNameLength);
  }
  player_settings.output_device = read_text_field(all, "outputDevice");
  if (player_settings.output_device.size() > kMaxDeviceNameLength) {
    player_settings.output_device.resize(kMaxDeviceNameLength);
  }
  player_settings.voice_threshold = std::clamp(read_number_field(all, "voiceThreshold", 0.6f),
                                               kThresholdEasiest, kThresholdHardest);
  player_settings.show_talking_icons = read_number_field(all, "talkingIcons", 1.0f) != 0.0f;
  player_settings.show_own_mic = read_number_field(all, "ownMic", 1.0f) != 0.0f;
  player_settings.echo_cancellation = read_number_field(all, "echoCancellation", 0.0f) != 0.0f;
  player_settings.noise_removal = read_number_field(all, "noiseRemoval", 1.0f) != 0.0f;
}

// Under settings_mutex.
Settings effective_settings_locked() {
  read_settings_once();
  Settings out = player_settings;
  if (script_overlay.talk_by) {
    out.talk_by = *script_overlay.talk_by;
  }
  if (script_overlay.input_device) {
    out.input_device = *script_overlay.input_device;
  }
  if (script_overlay.output_device) {
    out.output_device = *script_overlay.output_device;
  }
  if (script_overlay.input_volume) {
    out.input_volume = *script_overlay.input_volume;
  }
  if (script_overlay.output_volume) {
    out.output_volume = *script_overlay.output_volume;
  }
  if (script_overlay.voice_threshold) {
    out.voice_threshold = *script_overlay.voice_threshold;
  }
  if (script_overlay.echo_cancellation) {
    out.echo_cancellation = *script_overlay.echo_cancellation;
  }
  if (script_overlay.noise_removal) {
    out.noise_removal = *script_overlay.noise_removal;
  }
  return out;
}

bool script_forced_non_ptt() {
  bool has_script_mode = false;
  bool overlay_non_ptt = false;
  {
    std::lock_guard<std::mutex> lock(settings_mutex);
    has_script_mode = script_overlay.talk_by.has_value();
    overlay_non_ptt = has_script_mode && *script_overlay.talk_by != TalkBy::Key;
  }
  if (overlay_non_ptt) {
    return true;
  }
  if (!has_script_mode) {
    return false;
  }
  // Keep returning true while a pending script switch back to push-to-talk has not yet been
  // applied to the active engine.
  std::lock_guard<std::mutex> lock(engine_mutex);
  return engine && engine->active() && engine->mode() != TalkMode::PushToTalk;
}

std::string escaped(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (out.size() >= kMaxDeviceNameLength) {
      break;
    }
    if (c != '"' && c != '\\' && static_cast<unsigned char>(c) >= 0x20) {
      out += c;
    }
  }
  return out;
}

void write_settings(const Settings& values) {
  const char* base = std::getenv("LOCALAPPDATA");
  if (!base) {
    return;
  }
  CreateDirectoryA((std::string(base) + "\\KCDS").c_str(), nullptr);
  std::ofstream file(settings_path(), std::ios::trunc);
  file << "{\n  \"mode\": \"" << mode_name(values.talk_by) << "\",\n"
       << "  \"inputVolume\": " << values.input_volume << ",\n"
       << "  \"outputVolume\": " << values.output_volume << ",\n"
       << "  \"inputDevice\": \"" << escaped(values.input_device) << "\",\n"
       << "  \"outputDevice\": \"" << escaped(values.output_device) << "\",\n"
       << "  \"voiceThreshold\": " << values.voice_threshold << ",\n"
       << "  \"talkingIcons\": " << (values.show_talking_icons ? 1 : 0) << ",\n"
       << "  \"ownMic\": " << (values.show_own_mic ? 1 : 0) << ",\n"
       << "  \"echoCancellation\": " << (values.echo_cancellation ? 1 : 0) << ",\n"
       << "  \"noiseRemoval\": " << (values.noise_removal ? 1 : 0) << "\n}\n";
}

// Coalesced persistence of player-only voice.json settings off the network thread.
void flush_settings_if_dirty() {
  std::lock_guard<std::mutex> write_lock(settings_write_mutex);
  Settings to_write;
  {
    std::lock_guard<std::mutex> lock(settings_mutex);
    if (!settings_dirty) {
      return;
    }
    settings_dirty = false;
    to_write = player_settings;
  }
  write_settings(to_write);
}

void reset_pump_cache() {
  std::lock_guard<std::mutex> lock(pump_cache_mutex);
  pump_told_session = nullptr;
  pump_told_any = false;
  pump_told_key.clear();
}

// Under engine_mutex.
void apply_non_device_settings(const Settings& values) {
  if (!engine) {
    return;
  }
  engine->set_mode(values.talk_by == TalkBy::Voice            ? TalkMode::VoiceActivation
                   : values.talk_by == TalkBy::OpenMicrophone ? TalkMode::OpenMicrophone
                                                              : TalkMode::PushToTalk);
  engine->set_input_volume(values.input_volume);
  engine->set_output_volume(values.output_volume);
  engine->set_voice_threshold(values.voice_threshold);
  engine->set_echo_cancellation(values.echo_cancellation);
  engine->set_noise_removal(values.noise_removal);
}

// Under engine_mutex.
void apply_device_settings(const Settings& values) {
  if (!engine) {
    return;
  }
  engine->set_input_device(values.input_device);
  engine->set_output_device(values.output_device);
}

// Under engine_mutex.
void apply_settings(const Settings& values) {
  apply_non_device_settings(values);
  apply_device_settings(values);
}

bool action_held(const char* action) {
  return kcds::runtime::keybinds::held(action);
}

// The push-to-talk key as the indicator shows it: its first binding in capitals, a mouse button
// as M and its number ("mouse4": "M4"); "" when it is unbound.
std::wstring push_to_talk_key() {
  const std::vector<std::string> keys = kcds::runtime::keybinds::keys_of(kTalkAction);
  if (keys.empty() || keys.front().empty()) {
    return {};
  }
  std::string name = keys.front();
  if (name.rfind("mouse", 0) == 0) {
    name = "m" + name.substr(5);
  }
  std::wstring shown;
  for (const char letter : name) {
    shown += wchar_t(std::toupper(static_cast<unsigned char>(letter)));
  }
  return shown;
}

bool game_in_front() {
  HWND window = GetForegroundWindow();
  DWORD process = 0;
  if (window) {
    GetWindowThreadProcessId(window, &process);
  }
  return process == GetCurrentProcessId();
}

// 10 ms of test audio each 10 ms of real time, as a sound card's clock would run it; sleeping 10 ms
// after each step ran about 8 % slow and made a delay measured through it drift.
void test_thread_main() {
  auto next = std::chrono::steady_clock::now();
  while (test_running.load()) {
    {
      std::lock_guard<std::mutex> lock(engine_mutex);
      if (engine) {
        engine->test_step();
      }
    }
    next += std::chrono::milliseconds(10);
    std::this_thread::sleep_until(next);
  }
}

// Kit tests only: a recording of a synthetic voice in place of the microphone, and a measure of
// what comes out. KCDS_TEST_VOICE_LISTEN_FILE (to hear and time the test sound)
// also writes what this game hears to that file, as 48 kHz stereo floats. A player's game never has
// it.
void start_test_devices_if_asked() {
  const char* path = std::getenv("KCDS_TEST_VOICE_FILE");
  const char* listen = std::getenv("KCDS_TEST_VOICE_LISTEN");
  if ((!path && !listen) || test_running.load()) {
    return;
  }
  if (path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto bytes = file ? static_cast<std::size_t>(file.tellg()) : 0;
    test_speech.resize(bytes / sizeof(float));
    if (bytes != 0) {
      file.seekg(0);
      file.read(reinterpret_cast<char*>(test_speech.data()), std::streamsize(bytes));
    }
  }
  engine->set_test_devices(
      [](float* out, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
          out[i] = test_speech.empty() ? 0.0f : test_speech[test_position % test_speech.size()];
          ++test_position;
        }
      },
      [](const float* stereo, std::size_t count) {
        double energy = 0.0;
        for (std::size_t i = 0; i < count * 2; ++i) {
          energy += double(stereo[i]) * double(stereo[i]);
        }
        test_heard_energy.store(test_heard_energy.load() + energy);
        test_heard_samples.fetch_add(count * 2);
        if (test_listen_file) {
          std::fwrite(stereo, sizeof(float), count * 2, test_listen_file);
        }
      });
  if (const char* listen_file = std::getenv("KCDS_TEST_VOICE_LISTEN_FILE")) {
    test_listen_file = std::fopen(listen_file, "wb");
    log("VOICE test listen file start_ms=%llu", static_cast<unsigned long long>(GetTickCount64()));
  }
  test_running.store(true);
  test_thread = std::thread(test_thread_main);
  log("VOICE test devices: speech %zu samples start_ms=%llu", test_speech.size(),
      static_cast<unsigned long long>(GetTickCount64()));
}

void log_stats_now_and_then() {
  static std::uint64_t logged_at = 0;
  const std::uint64_t now = GetTickCount64();
  const std::uint64_t every = test_running.load() ? 2000 : 60000;
  if (now - logged_at < every) {
    return;
  }
  logged_at = now;
  std::lock_guard<std::mutex> lock(engine_mutex);
  if (!engine || !engine->active()) {
    return;
  }
  const EngineStats stats = engine->stats();
  const std::uint64_t samples = test_heard_samples.exchange(0);
  const double energy = test_heard_energy.exchange(0.0);
  log("VOICE stats mic=%d out=%d hrtf=%d talking=%d sent=%llu got=%llu concealed=%llu late=%llu "
      "streams=%u level=%.3f heard_rms=%.4f",
      int(stats.has_microphone), int(stats.has_output), int(stats.hrtf), int(stats.transmitting),
      static_cast<unsigned long long>(stats.frames_sent),
      static_cast<unsigned long long>(stats.frames_received),
      static_cast<unsigned long long>(stats.frames_concealed),
      static_cast<unsigned long long>(stats.frames_late), stats.streams, stats.input_level,
      samples ? std::sqrt(energy / double(samples)) : 0.0);
}

// Under engine_mutex.
void make_engine() {
  if (engine) {
    return;
  }
  engine = new VoiceEngine([](const std::vector<std::uint8_t>& data) {
    if (const DatagramSender sender = send_datagram.load()) {
      sender(data.data(), data.size());
    }
  });
  start_test_devices_if_asked();
  // Before the KCDS loader unloads the client: do not acquire blocking mutexes or perform
  // synchronous file I/O here (unsafe if invoked near process detach); dirty settings are flushed
  // in frame() and session_ended().
  kcds::runtime::loader_link::on_unload("voice", []() {
    test_running.store(false);
    if (test_thread.joinable()) {
      test_thread.join();
    }
    std::unique_lock<std::mutex> lock(engine_mutex, std::try_to_lock);
    if (!lock.owns_lock()) {
      return false;
    }
    if (engine) {
      engine->set_active(false);
      delete engine;
      engine = nullptr;
    }
    if (test_listen_file) {
      std::fclose(test_listen_file);
      test_listen_file = nullptr;
    }
    return true;
  });
}

void take_state() {
  std::optional<integration::VoiceState> told;
  std::vector<std::pair<std::uint32_t, std::uint8_t>> muffles;
  {
    using kcds::game_client::client;
    using kcds::game_client::network_mutex;
    std::lock_guard<std::mutex> lock(network_mutex);
    if (client) {
      told = client->peer().take_voice_state();
      muffles = client->peer().take_voice_muffles();
    }
  }
  if (!muffles.empty()) {
    std::lock_guard<std::mutex> lock(engine_mutex);
    for (const auto& [talker, amount] : muffles) {
      if (amount == 0) {
        muffled.erase(talker);
      } else {
        muffled[talker] = float(amount) / 255.0f;
      }
    }
  }
  if (!told) {
    return;
  }
  bool new_session = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    state = *told;
    have_state = true;
    new_session = keyed_session != told->session || keyed_server != told->server_key;
  }
  Settings values = settings();
  // The network thread takes the network lock, then the engine lock (pump, on_datagram): this never
  // holds the engine lock while it takes the network lock. Lock order: engine_mutex -> state_mutex.
  if (!told->enabled) {
    std::lock_guard<std::mutex> lock(engine_mutex);
    make_engine();
    log("VOICE off by the server");
    engine->set_active(false);
    engine->clear_session();
    std::lock_guard<std::mutex> state_lock(state_mutex);
    keyed_session = 0;
    keyed_server = {};
    return;
  }
  std::array<std::uint8_t, 32> key_bytes{};
  if (new_session) {
    own_keys = kcd2s::voice::make_key_pair();
    kcd2s::voice::Key server{};
    std::copy(told->server_key.begin(), told->server_key.end(), server.begin());
    kcd2s::voice::Key session_key{};
    if (!kcd2s::voice::derive_session_key(own_keys.secret_key, server, own_keys.public_key, server,
                                          session_key)) {
      log("VOICE the server's key is refused");
      return;
    }
    std::copy(session_key.begin(), session_key.end(), key_bytes.begin());
    std::array<std::uint8_t, 32> own_public{};
    std::copy(own_keys.public_key.begin(), own_keys.public_key.end(), own_public.begin());
    using kcds::game_client::client;
    using kcds::game_client::network_mutex;
    std::lock_guard<std::mutex> lock(network_mutex);
    if (!client) {
      return;
    }
    client->set_voice_endpoint(told->voice_ip, told->voice_port);
    if (!client->peer().send_voice_key(own_public)) {
      return;
    }
  }
  std::lock_guard<std::mutex> lock(engine_mutex);
  make_engine();
  if (new_session) {
    engine->set_active(true);
    apply_settings(values);
    engine->set_session(told->session, key_bytes);
    {
      std::lock_guard<std::mutex> state_lock(state_mutex);
      keyed_session = told->session;
      keyed_server = told->server_key;
    }
    log("VOICE on: session %u", told->session);
  }
  engine->set_tier(told->tier, told->ranges[told->tier]);
  engine->set_muted(told->muted);
  engine->set_deaf(told->deaf);
}

// The view voice is heard from (listener_place.hpp): from the local player's head, facing as the
// camera does.
std::mutex listener_mutex;
kcds::runtime::voice::ListenerPlace listener_place;

void listener_view(float out[12]) {
  const auto body = kcds::runtime::local_body::latest();
  std::lock_guard<std::mutex> lock(listener_mutex);
  const float* view = kcds::runtime::voice::listen_from(
      listener_place, kcds::game_client::view_matrix.data(), body ? &body->position : nullptr,
      body ? body->head : std::nullopt);
  std::copy(view, view + 12, out);
}

void update_positions() {
  using kcds::game_client::remotes;
  using kcds::game_client::view_matrix_valid;
  std::lock_guard<std::mutex> lock(engine_mutex);
  if (!engine || !engine->active()) {
    return;
  }
  if (view_matrix_valid) {
    float m[12];
    listener_view(m);
    engine->set_listener(kcds::voice::Vec3{m[3], m[7], m[11]}, kcds::voice::Vec3{m[1], m[5], m[9]},
                         kcds::voice::Vec3{m[2], m[6], m[10]});
  }
  for (const std::uint32_t talker : engine->talkers()) {
    const auto found = remotes.find(talker);
    if (found == remotes.end()) {
      continue;
    }
    void* body = kcds::runtime::props::entity::by_id(found->second.engine_id);
    if (!body) {
      continue;
    }
    float position[3];
    float rotation[4];
    kcds::runtime::props::entity::world_pose(body, position, rotation);
    // At the head: the body's place is at its feet.
    engine->set_talker_position(
        talker, kcds::voice::Vec3{position[0], position[1], position[2] + kStandingHeadMetres});
  }
}

// Each 200 ms: what is between each talker and the listener, and the room the listener is in.
// Physics on the engine thread, at most 8 rays, 5 times a second.
struct Zone {
  float min[3];
  float max[3];
  kcds::voice::RoomPreset room;
  float occlusion;
};
std::mutex zones_mutex;
std::vector<Zone> zones;

bool inside(const Zone& zone, const float* point) {
  for (int axis = 0; axis < 3; ++axis) {
    if (point[axis] < zone.min[axis] || point[axis] > zone.max[axis]) {
      return false;
    }
  }
  return true;
}

// What the talker's replica says of them: its owner's reports, and its soul for a knock-out.
kcds::voice::TalkerState state_of(const kcds::game_client::Remote& remote) {
  kcds::voice::TalkerState talker;
  talker.visor_closed = remote.voice_visor_closed;
  talker.riding = remote.voice_riding;
  std::vector<integration::ReplicaBuff> buffs;
  if (integration::parse_replica_buffs_field(remote.replica_buffs_applied, buffs)) {
    for (const integration::ReplicaBuff& buff : buffs) {
      if (buff.amount) {
        talker.drunkenness = std::max(talker.drunkenness, float(*buff.amount) / 1000.0f);
      }
      if (buff.injury) {
        talker.injury =
            std::max(talker.injury, float(buff.injury->severity) / integration::kInjurySeverityOne);
      }
    }
  }
  integration::PlayerVitals vitals;
  integration::PlayerAbilities abilities;
  if (integration::parse_vitals_field(remote.voice_vitals, vitals) &&
      integration::parse_abilities_field(remote.voice_abilities, abilities) &&
      abilities.maxima[1] > 0.0f) {
    talker.stamina = vitals.values[1] / abilities.maxima[1];
  }
  if (remote.actor && kcds::game_client::native_soul_is_unconscious) {
    void* soul = *reinterpret_cast<void**>(static_cast<std::uint8_t*>(remote.actor) + kActorSoul);
    talker.unconscious = soul && kcds::game_client::native_soul_is_unconscious(soul);
  }
  return talker;
}

void update_effects() {
  using kcds::game_client::remotes;
  using kcds::game_client::view_matrix_valid;
  static std::uint64_t updated_at = 0;
  const std::uint64_t now = GetTickCount64();
  if (now - updated_at < 200 || !view_matrix_valid) {
    return;
  }
  updated_at = now;
  float view[12];
  listener_view(view);
  const float listener[3] = {view[3], view[7], view[11]};
  // A zone's room wins; without one, the game knows only inside or outside: its own "interior"
  // context on the player (houses), or a vis area (world/interior.hpp).
  const bool interior = kcds::runtime::world::interior::player_inside();
  const bool vis_area = kcds::runtime::world::point_indoors(listener);
  kcds::voice::RoomPreset room = kcds::voice::RoomPreset::Outdoors;
  if (interior || vis_area) {
    room = kcds::voice::RoomPreset::Tavern;
  }
  static int logged_inside = -1;
  const int inside_now = (interior ? 1 : 0) | (vis_area ? 2 : 0);
  if (inside_now != logged_inside) {
    logged_inside = inside_now;
    log("VOICE listener interior=%u vis_area=%u", unsigned(interior), unsigned(vis_area));
  }
  std::vector<Zone> places;
  {
    std::lock_guard<std::mutex> lock(zones_mutex);
    places = zones;
  }
  float listener_zone_occlusion = 0.0f;
  for (const Zone& zone : places) {
    if (inside(zone, listener)) {
      room = zone.room;
      listener_zone_occlusion = zone.occlusion;
      break;
    }
  }
  const float rain = kcds::runtime::world::rain_intensity();
  std::vector<std::uint32_t> talkers;
  std::map<std::uint32_t, float> current_muffled;
  {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (!engine || !engine->active()) {
      return;
    }
    engine->set_room(room);
    talkers = engine->talkers();
    current_muffled = muffled;
  }
  for (const std::uint32_t talker : talkers) {
    const auto found = remotes.find(talker);
    if (found == remotes.end()) {
      continue;
    }
    void* body = kcds::runtime::props::entity::by_id(found->second.engine_id);
    if (!body) {
      continue;
    }
    float position[3];
    float rotation[4];
    kcds::runtime::props::entity::world_pose(body, position, rotation);
    position[2] += kStandingHeadMetres;
    kcds::voice::TalkerEffect effect;
    // A cart's parts are no wall: a seated listener's own cart covered every voice.
    float wall_at = 0.0f;
    const bool wall = kcds::runtime::physics::first_hit_passing(
        listener, position, &kcds::runtime::carts::is_cart_part, nullptr, wall_at);
    if (wall) {
      effect.occlusion = 1.0f;
    }
    float talker_zone_occlusion = 0.0f;
    for (const Zone& zone : places) {
      if (inside(zone, position)) {
        talker_zone_occlusion = zone.occlusion;
        break;
      }
    }
    // In different zones, the larger of the two walls counts.
    effect.occlusion =
        std::max(effect.occlusion, std::max(listener_zone_occlusion, talker_zone_occlusion));
    // Outdoors, heavy rain covers a voice some.
    if (room == kcds::voice::RoomPreset::Outdoors) {
      effect.masking = rain * 0.5f;
    }
    kcds::voice::apply_talker_state(state_of(found->second), effect);
    const auto gag = current_muffled.find(talker);
    if (gag != current_muffled.end()) {
      effect.muffle = std::max(effect.muffle, gag->second);
    }
    // What changes is logged, for the live tests of.
    static std::map<std::uint32_t, std::array<float, 3>> logged;
    const std::array<float, 3> seen{wall ? 1.0f : 0.0f, effect.occlusion, effect.muffle};
    const auto known = logged.find(talker);
    if (known == logged.end() || known->second != seen) {
      logged[talker] = seen;
      log("VOICE talker %u wall=%u occlusion=%.2f muffle=%.2f room=%d from %.1f %.1f %.1f to %.1f "
          "%.1f %.1f",
          talker, unsigned(wall), effect.occlusion, effect.muffle, int(room), listener[0],
          listener[1], listener[2], position[0], position[1], position[2]);
    }
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine) {
      engine->set_talker_effect(talker, effect);
    }
  }
}

void update_keys() {
  const bool hooked_test = std::getenv("KCDS_TEST_VOICE_FILE") != nullptr;
  const bool in_front = game_in_front();
  const bool talk = hooked_test || (in_front && action_held(kTalkAction));
  // Not while the player types or a menu is open: the action may be on a letter or the wheel.
  const bool playing =
      in_front && !kcds::game_client::ui_owns_input() && !kcds::game_client::game_menu_open();
  const bool tier_down = action_held(kTierAction);
  const bool mute_down = action_held(kMuteAction);
  integration::VoiceState current_state;
  bool current_have_state = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    current_state = state;
    current_have_state = have_state;
  }
  if (playing && mute_down && !mute_key_was_down && current_have_state && current_state.enabled) {
    std::uint8_t expected = self_mute_bits.load();
    std::uint8_t desired = 0;
    do {
      desired = expected != 0 ? 0 : kMuteByPlayer;
    } while (!self_mute_bits.compare_exchange_weak(expected, desired));
    log("VOICE microphone %s by its key", desired != 0 ? "muted" : "unmuted");
  }
  mute_key_was_down = mute_down;
  {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine) {
      engine->set_push_to_talk(talk);
      engine->set_self_muted(self_mute_bits.load() != 0);
    }
  }
  if (playing && tier_down && !tier_key_was_down && current_have_state && current_state.enabled) {
    const auto next = std::uint8_t((current_state.tier + 1) % integration::kVoiceTierCount);
    using kcds::game_client::client;
    using kcds::game_client::network_mutex;
    std::lock_guard<std::mutex> lock(network_mutex);
    if (client) {
      client->peer().send_voice_tier(next);
    }
  }
  tier_key_was_down = tier_down;
}

void show_on_hud() {
  static const char* const kTierNames[] = {"Whisper", "Normal", "Shout"};
  bool talking = false;
  std::vector<std::uint32_t> talking_ids;
  {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine && engine->active()) {
      talking = engine->stats().transmitting;
      talking_ids = engine->talkers();
    }
  }
  integration::VoiceState current_state;
  bool current_have_state = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    current_state = state;
    current_have_state = have_state;
    heard_now = std::move(talking_ids);
  }
  if (was_talking.exchange(talking) != talking) {
    log("VOICE %s (%s)", talking ? "transmitting" : "silent",
        current_have_state && current_state.tier < integration::kVoiceTierCount
            ? kTierNames[current_state.tier]
            : "");
  }
  const Settings values = settings();
  // The voice indicator, unless the server shows its own (Voice.setIndicator). If a script
  // overrides talk mode to any non-PTT mode ('voice' or 'open'), keep the indicator visible so the
  // player always sees the mic can open without holding the talk key.
  const bool forced = script_forced_non_ptt();
  indicator::State shown;
  // Not in the pictures the player takes in the photo mode (F1), but a forced one stays there too.
  const bool wanted = current_state.indicator && !kcds::runtime::camera::photo_mode_open();
  shown.shown = current_have_state && current_state.enabled && (wanted || forced);
  shown.forced = forced;
  shown.tier = current_state.tier;
  shown.muted = current_state.muted;
  shown.self_muted = self_muted();
  shown.talking = talking && values.show_own_mic;
  shown.push_to_talk = values.talk_by == TalkBy::Key && !forced;
  shown.key = push_to_talk_key();
  shown.level = meter_of(input_level());
  indicator::set(shown);
}

// What a script asked for: non-device settings apply immediately (so exiting open-mic is never
// delayed), while device-name reopens are throttled by the cooldown. Device names are read here.
void do_what_scripts_asked() {
  const std::uint64_t now = GetTickCount64();
  Settings non_device_values;
  bool apply_non_device = false;
  Settings device_values;
  bool apply_devices = false;
  {
    std::lock_guard<std::mutex> lock(settings_mutex);
    if (script_settings_pending) {
      script_settings_pending = false;
      non_device_values = effective_settings_locked();
      apply_non_device = true;
    }
    if (script_devices_pending &&
        now - script_settings_applied_at >= kScriptReopenCooldownMilliseconds) {
      script_devices_pending = false;
      script_settings_applied_at = now;
      device_values = effective_settings_locked();
      apply_devices = true;
    }
  }
  if (apply_non_device || apply_devices) {
    if (apply_non_device && apply_devices) {
      // Publish forced indicator state before a blocking device reopen can stall the frame.
      show_on_hud();
    }
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine) {
      engine->set_self_muted(self_mute_bits.load() != 0);
    }
    if (apply_non_device) {
      apply_non_device_settings(non_device_values);
    }
    if (apply_devices) {
      apply_device_settings(device_values);
    }
  }
  if (devices_asked.exchange(false)) {
    DeviceNames names;
    bool have_cached = false;
    {
      std::lock_guard<std::mutex> lock(device_names_mutex);
      if (cached_script_devices && now - cached_script_devices_at < kDevicesCacheTtlMilliseconds) {
        names = *cached_script_devices;
        have_cached = true;
      }
    }
    if (!have_cached) {
      names = DeviceNames{input_devices(), output_devices()};
      std::lock_guard<std::mutex> lock(device_names_mutex);
      cached_script_devices = names;
      cached_script_devices_at = now;
    }
    std::lock_guard<std::mutex> lock(device_names_mutex);
    device_names = std::move(names);
  }
}

kcd2s::sdk::Value name_list(const std::vector<std::string>& names) {
  kcd2s::sdk::Value::Array list;
  for (const std::string& name : names) {
    list.push_back(kcd2s::sdk::Value(name));
  }
  return kcd2s::sdk::Value(std::move(list));
}

void tell_devices(const std::function<bool(const kcd2s::sdk::Value&)>& send) {
  using kcd2s::sdk::Value;
  std::lock_guard<std::mutex> lock(device_names_mutex);
  if (!device_names) {
    return;
  }
  Value::Map message{{"op", Value(std::string("voiceDevices"))},
                     {"inputs", name_list(device_names->inputs)},
                     {"outputs", name_list(device_names->outputs)}};
  if (send(Value(std::move(message)))) {
    device_names.reset();
  }
}

void tell_level(const std::function<bool(const kcd2s::sdk::Value&)>& send) {
  const std::uint64_t now = GetTickCount64();
  const std::uint64_t asked = level_asked_at.load();
  if (asked == 0 || now - asked > kLevelAskedForMilliseconds) {
    return;
  }
  const std::uint64_t prev = level_told_at.load();
  if (now - prev < kLevelEveryMilliseconds) {
    return;
  }
  level_told_at.store(now);
  // Never expose microphone loudness to scripts while the player's own mute is active.
  const double level = self_muted() ? 0.0 : double(meter_of(input_level()));
  using kcd2s::sdk::Value;
  send(Value(Value::Map{{"op", Value(std::string("voiceLevel"))}, {"level", Value(level)}}));
}

// A number of a script's message, or `fallback` when it has none.
float number_field(const kcd2s::sdk::Value& message, const char* name, float fallback) {
  const auto* value = integration::script_field(message, name);
  if (value && value->tag() == kcd2s::sdk::Tag::Int) {
    const float result = float(value->as_int());
    return std::isfinite(result) ? result : fallback;
  }
  if (value && value->tag() == kcd2s::sdk::Tag::Double && std::isfinite(value->as_double())) {
    const float result = float(value->as_double());
    return std::isfinite(result) ? result : fallback;
  }
  return fallback;
}

void take_script_settings(const kcd2s::sdk::Value& message) {
  bool non_device_changed = false;
  bool device_changed = false;
  std::lock_guard<std::mutex> lock(settings_mutex);
  read_settings_once();
  if (const auto* mode = integration::script_field(message, "mode");
      mode && mode->tag() == kcd2s::sdk::Tag::Str) {
    if (const auto parsed = parse_mode(mode->as_str())) {
      script_overlay.talk_by = *parsed;
      non_device_changed = true;
    }
  }
  if (const auto* input = integration::script_field(message, "inputDevice");
      input && input->tag() == kcd2s::sdk::Tag::Str &&
      input->as_str().size() <= kMaxDeviceNameLength) {
    script_overlay.input_device = input->as_str();
    device_changed = true;
  }
  if (const auto* output = integration::script_field(message, "outputDevice");
      output && output->tag() == kcd2s::sdk::Tag::Str &&
      output->as_str().size() <= kMaxDeviceNameLength) {
    script_overlay.output_device = output->as_str();
    device_changed = true;
  }
  if (const auto* iv = integration::script_field(message, "inputVolume");
      iv && (iv->tag() == kcd2s::sdk::Tag::Int || iv->tag() == kcd2s::sdk::Tag::Double)) {
    const float v = number_field(message, "inputVolume", -1.0f);
    if (std::isfinite(v) && v >= 0.0f) {
      script_overlay.input_volume = std::clamp(v, 0.0f, 4.0f);
      non_device_changed = true;
    }
  }
  if (const auto* ov = integration::script_field(message, "outputVolume");
      ov && (ov->tag() == kcd2s::sdk::Tag::Int || ov->tag() == kcd2s::sdk::Tag::Double)) {
    const float v = number_field(message, "outputVolume", -1.0f);
    if (std::isfinite(v) && v >= 0.0f) {
      script_overlay.output_volume = std::clamp(v, 0.0f, 2.0f);
      non_device_changed = true;
    }
  }
  if (const auto* sens = integration::script_field(message, "sensitivity");
      sens && (sens->tag() == kcd2s::sdk::Tag::Int || sens->tag() == kcd2s::sdk::Tag::Double)) {
    const float v = number_field(message, "sensitivity", -1.0f);
    if (std::isfinite(v) && v >= 0.0f) {
      script_overlay.voice_threshold = threshold_of(std::clamp(v, 0.0f, 1.0f));
      non_device_changed = true;
    }
  }
  if (const auto* ec = integration::script_field(message, "echoCancellation");
      ec && ec->tag() == kcd2s::sdk::Tag::Bool) {
    script_overlay.echo_cancellation = ec->as_bool();
    non_device_changed = true;
  }
  if (const auto* nr = integration::script_field(message, "noiseRemoval");
      nr && nr->tag() == kcd2s::sdk::Tag::Bool) {
    script_overlay.noise_removal = nr->as_bool();
    non_device_changed = true;
  }
  // Session-only overlay: do NOT write to voice.json. Keep pending flags under settings_mutex.
  if (non_device_changed) {
    script_settings_pending = true;
  }
  if (device_changed) {
    script_devices_pending = true;
  }
}

// Live lip-sync's side in the game: a body's character and joints (props/prop_entity.hpp), and
// its face poses through the joint operator queue.
class GameMouths final : public lipsync::Sink {
 public:
  void* character(void* body) override {
    return kcds::runtime::props::entity::character(body);
  }
  int joint_count(void* body) override {
    return kcds::runtime::props::entity::joint_count(body);
  }
  int joint_id(void* body, const char* name) override {
    return kcds::runtime::props::entity::joint_id(body, name);
  }
  bool set_facial(void* character,
                  std::vector<pose_animation::joint_turns::FacialWeight> weights) override {
    return pose_animation::joint_turns::set_facial(character, std::move(weights));
  }
  void forget_facial(void* character) override {
    pose_animation::joint_turns::forget_facial(character);
  }
};
GameMouths game_mouths;
lipsync::Driver mouths(game_mouths);

// Knocked out, or dead (no health left): the soul's own answer (knockout/body_state.hpp).
bool knocked_out_or_dead(void* actor) {
  const auto is_unconscious = kcds::game_client::native_soul_is_unconscious;
  if (!actor || !is_unconscious) {
    return false;
  }
  void* soul = *reinterpret_cast<void**>(static_cast<std::uint8_t*>(actor) + kActorSoul);
  if (!soul) {
    return false;
  }
  return kcds::runtime::knockout::observe_body(soul, soul, is_unconscious) !=
         kcds::runtime::knockout::BodyState::Awake;
}

// Once per frame: the voice engine's copy of every mouth. Without a running engine every pose is
// closed and no replica's is live.
void update_mouths() {
  kcds::voice::LipsyncPose own;
  std::vector<std::pair<std::uint32_t, kcds::voice::LipsyncPose>> heard;
  bool mixing = false;
  {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine && engine->active()) {
      mixing = engine->lipsync_snapshot(own, heard);
    }
  }
  mouths.take_snapshot(mixing, own, heard);
}

}  // namespace

bool keep_replica_mouth(std::uint32_t player, void* body, bool script_speaking) {
  lipsync::Guards guards;
  guards.script_speaking = script_speaking;
  const auto found = kcds::game_client::remotes.find(player);
  if (found != kcds::game_client::remotes.end()) {
    guards.visor_closed = found->second.voice_visor_closed;
    guards.knocked_out_or_dead = knocked_out_or_dead(found->second.actor);
  }
  const lipsync::Drive drive = mouths.drive_remote(player, body, guards);
  return drive == lipsync::Drive::Unavailable && is_talking(player);
}

void keep_own_mouth(void* actor, void* body, bool script_speaking, bool head_hidden) {
  lipsync::Guards guards;
  guards.script_speaking = script_speaking;
  guards.in_dialogue = kcds::game_client::game_in_dialogue.load();
  guards.knocked_out_or_dead = knocked_out_or_dead(actor);
  guards.visor_closed = actor && kcds::runtime::appearance::outfit::visor_closed(actor);
  guards.head_hidden = head_hidden;
  mouths.drive_local(body, guards);
}

void forget_mouth(std::uint32_t player) {
  mouths.forget(lipsync::Holder(player));
}

void forget_mouths() {
  mouths.forget_all();
}

bool self_muted() {
  return self_mute_bits.load() != 0;
}

float sensitivity_of(float threshold) {
  if (!std::isfinite(threshold)) {
    return 0.5f;
  }
  return std::clamp((kThresholdHardest - threshold) / (kThresholdHardest - kThresholdEasiest), 0.0f,
                    1.0f);
}

float threshold_of(float sensitivity) {
  if (!std::isfinite(sensitivity)) {
    return 0.6f;
  }
  return kThresholdHardest -
         std::clamp(sensitivity, 0.0f, 1.0f) * (kThresholdHardest - kThresholdEasiest);
}

float meter_of(float level) {
  if (!std::isfinite(level) || level <= 0.0f) {
    return 0.0f;
  }
  return (std::min)(1.0f, std::sqrt(level) * 2.0f);
}

bool talking_icons_shown() {
  return settings().show_talking_icons;
}

float input_level() {
  std::lock_guard<std::mutex> lock(engine_mutex);
  return engine && engine->active() ? engine->stats().input_level : 0.0f;
}

bool is_talking(std::uint32_t player) {
  std::lock_guard<std::mutex> lock(state_mutex);
  return std::find(heard_now.begin(), heard_now.end(), player) != heard_now.end();
}

void pump(const void* session, const std::function<bool(const kcd2s::sdk::Value&)>& send) {
  {
    std::lock_guard<std::mutex> lock(pump_cache_mutex);
    if (session != pump_told_session) {
      pump_told_session = session;
      pump_told_any = false;
      pump_told_key.clear();
      level_told_at.store(0);
    }
  }
  tell_devices(send);
  tell_level(send);
  bool transmitting = false;
  bool microphone = false;
  {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine && engine->active()) {
      const EngineStats stats = engine->stats();
      transmitting = stats.transmitting;
      microphone = stats.has_microphone;
    }
  }
  integration::VoiceState current_state;
  bool current_have_state = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    current_state = state;
    current_have_state = have_state;
  }
  const Settings values = settings();
  const std::uint8_t mute_bits = self_mute_bits.load();
  const bool own_mute = mute_bits != 0;
  const bool player_mute = (mute_bits & kMuteByPlayer) != 0;
  const bool enabled = current_have_state && current_state.enabled;
  std::ostringstream key;
  key << enabled << int(current_state.tier) << current_state.muted << current_state.deaf
      << transmitting << microphone << own_mute << player_mute << mode_name(values.talk_by) << '|'
      << values.input_volume << '|' << values.output_volume << '|' << values.voice_threshold << '|'
      << values.echo_cancellation << values.noise_removal << '|' << values.input_device << '|'
      << values.output_device;
  const std::string key_str = key.str();
  {
    std::lock_guard<std::mutex> lock(pump_cache_mutex);
    if (pump_told_any && pump_told_key == key_str) {
      return;
    }
  }
  using kcd2s::sdk::Value;
  Value::Map message{{"op", Value(std::string("voiceState"))},
                     {"enabled", Value(enabled)},
                     {"tier", Value(std::int64_t(current_state.tier))},
                     {"muted", Value(current_state.muted)},
                     {"deaf", Value(current_state.deaf)},
                     {"transmitting", Value(transmitting)},
                     {"hasMicrophone", Value(microphone)},
                     {"selfMuted", Value(own_mute)},
                     {"playerMuted", Value(player_mute)},
                     {"mode", Value(std::string(mode_name(values.talk_by)))},
                     {"inputDevice", Value(values.input_device)},
                     {"outputDevice", Value(values.output_device)},
                     {"inputVolume", Value(double(values.input_volume))},
                     {"outputVolume", Value(double(values.output_volume))},
                     {"sensitivity", Value(double(sensitivity_of(values.voice_threshold)))},
                     {"echoCancellation", Value(values.echo_cancellation)},
                     {"noiseRemoval", Value(values.noise_removal)}};
  if (send(Value(std::move(message)))) {
    std::lock_guard<std::mutex> lock(pump_cache_mutex);
    if (pump_told_session == session) {
      pump_told_key = key_str;
      pump_told_any = true;
    }
  }
}

Settings settings() {
  std::lock_guard<std::mutex> lock(settings_mutex);
  return effective_settings_locked();
}

Settings saved_settings() {
  std::lock_guard<std::mutex> lock(settings_mutex);
  read_settings_once();
  return player_settings;
}

std::vector<std::string> input_devices() {
  std::lock_guard<std::mutex> lock(engine_mutex);
  make_engine();
  return engine->input_devices();
}

std::vector<std::string> output_devices() {
  std::lock_guard<std::mutex> lock(engine_mutex);
  make_engine();
  return engine->output_devices();
}

void set_settings(const Settings& changed) {
  Settings effective;
  {
    std::lock_guard<std::mutex> lock(settings_mutex);
    read_settings_once();
    const Settings sanitized = sanitize_settings(changed);
    player_settings = sanitized;
    script_overlay = ScriptSettingsOverlay{};
    script_settings_pending = false;
    script_devices_pending = false;
    settings_dirty = true;
    effective = effective_settings_locked();
  }
  std::lock_guard<std::mutex> lock(engine_mutex);
  apply_settings(effective);
}

void session_started(DatagramSender sender) {
  send_datagram.store(sender);
  reset_pump_cache();
  namespace keybinds = kcds::runtime::keybinds;
  keybinds::add_builtin_group(keybinds::kKcdsGroup, keybinds::kKcdsGroupLabel);
  keybinds::add_builtin_action(kTalkAction, keybinds::kKcdsGroup, "Talk (push to talk)", "mouse4");
  keybinds::add_builtin_action(kTierAction, keybinds::kKcdsGroup, "Whisper, normal or shout", "f9");
  keybinds::add_builtin_action(kMuteAction, keybinds::kKcdsGroup, "Mute or unmute the microphone",
                               "f11");
}

void session_ended() {
  flush_settings_if_dirty();
  {
    std::lock_guard<std::mutex> lock(settings_mutex);
    script_overlay = ScriptSettingsOverlay{};
    script_settings_pending = false;
    script_devices_pending = false;
  }
  self_mute_bits.fetch_and(static_cast<std::uint8_t>(~kMuteByScript));
  level_asked_at.store(0);
  level_told_at.store(0);
  devices_asked.store(false);
  {
    std::lock_guard<std::mutex> lock(device_names_mutex);
    device_names.reset();
    cached_script_devices.reset();
    cached_script_devices_at = 0;
  }
  {
    std::lock_guard<std::mutex> lock(zones_mutex);
    zones.clear();
  }
  reset_pump_cache();
  {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine) {
      engine->set_active(false);
      engine->clear_session();
    }
    muffled.clear();
    was_talking.store(false);
  }
  send_datagram.store(nullptr);
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    keyed_session = 0;
    keyed_server = {};
    have_state = false;
    state = {};
    heard_now.clear();
  }
}

void on_datagram(const std::uint8_t* data, std::size_t size) {
  std::lock_guard<std::mutex> lock(engine_mutex);
  if (engine) {
    engine->on_datagram(data, size);
  }
}

void say_hello_now_and_then() {
  static std::uint64_t said_at = 0;
  const std::uint64_t now = GetTickCount64();
  if (now - said_at < 1000) {
    return;
  }
  said_at = now;
  std::lock_guard<std::mutex> lock(engine_mutex);
  bool has_keyed_session = false;
  {
    std::lock_guard<std::mutex> state_lock(state_mutex);
    has_keyed_session = keyed_session != 0;
  }
  if (engine && engine->active() && has_keyed_session) {
    engine->say_hello();
  }
}

void frame() {
  flush_settings_if_dirty();
  if (!send_datagram.load()) {
    // No session: no voice moves a mouth. Let go here, on the engine thread: the session's end
    // can come at the process's exit, where the joint queue's lock may be held by a thread that
    // is gone.
    forget_mouths();
    return;
  }
  take_state();
  say_hello_now_and_then();
  do_what_scripts_asked();
  update_keys();
  update_positions();
  update_effects();
  show_on_hud();
  update_mouths();
  log_stats_now_and_then();
}

bool handle_runtime_message(const kcd2s::sdk::Value& message) {
  const auto* op = kcd2s::integration::script_field(message, "op");
  if (!op || op->tag() != kcd2s::sdk::Tag::Str || op->as_str().rfind("voice", 0) != 0) {
    return false;
  }
  if (op->as_str() == "voiceTierAsk") {
    const auto* tier = kcd2s::integration::script_field(message, "tier");
    const std::int64_t asked = !tier                                 ? -1
                               : tier->tag() == kcd2s::sdk::Tag::Int ? tier->as_int()
                               : tier->tag() == kcd2s::sdk::Tag::Double
                                   ? std::int64_t(tier->as_double())
                                   : -1;
    using kcds::game_client::client;
    if (client && asked >= 0 && asked < integration::kVoiceTierCount) {
      // The network thread, with the network lock held: this message came through it.
      client->peer().send_voice_tier(std::uint8_t(asked));
    }
    return true;
  }
  if (op->as_str() == "voiceZones") {
    std::vector<Zone> made;
    const auto* list = kcd2s::integration::script_field(message, "zones");
    if (list && list->tag() == kcd2s::sdk::Tag::Array) {
      const auto& numbers = list->as_array();
      const auto number = [&](std::size_t index) {
        const auto& value = numbers[index];
        const float result = value.tag() == kcd2s::sdk::Tag::Int      ? float(value.as_int())
                             : value.tag() == kcd2s::sdk::Tag::Double ? float(value.as_double())
                                                                      : 0.0f;
        return std::isfinite(result) ? result : 0.0f;
      };
      for (std::size_t at = 0; at + 8 <= numbers.size() && made.size() < 512; at += 8) {
        Zone zone{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
          zone.min[axis] = number(at + axis);
          zone.max[axis] = number(at + 3 + axis);
        }
        const int room = int(number(at + 6));
        zone.room = room >= 0 && room <= 5 ? static_cast<kcds::voice::RoomPreset>(room)
                                           : kcds::voice::RoomPreset::Outdoors;
        zone.occlusion = std::clamp(number(at + 7), 0.0f, 1.0f);
        made.push_back(zone);
      }
    }
    std::lock_guard<std::mutex> lock(zones_mutex);
    zones = std::move(made);
    return true;
  }
  if (op->as_str() == "voiceSettings") {
    take_script_settings(message);
    return true;
  }
  if (op->as_str() == "voiceMute") {
    const auto* muted = integration::script_field(message, "muted");
    if (muted && muted->tag() == kcd2s::sdk::Tag::Bool) {
      if (muted->as_bool()) {
        self_mute_bits.fetch_or(kMuteByScript);
      } else {
        // Scripts may lift only a mute set by a script, never the player's own key mute.
        self_mute_bits.fetch_and(static_cast<std::uint8_t>(~kMuteByScript));
      }
    }
    return true;
  }
  if (op->as_str() == "voiceDevicesAsk") {
    devices_asked.store(true);
    return true;
  }
  if (op->as_str() == "voiceLevelAsk") {
    level_asked_at.store(GetTickCount64());
    return true;
  }
  if (op->as_str() == "voiceHearSelf") {
    const float seconds =
        std::clamp(number_field(message, "seconds", 0.0f), 0.0f, kMostHearSelfSeconds);
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine) {
      engine->hear_self(std::uint32_t(seconds * 1000.0f));
    }
    return true;
  }
  return false;
}

}  // namespace kcds::runtime::voice
