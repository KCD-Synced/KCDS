// Standalone engine-thread tests with a counting proxy and no game process.
#include "../resource_audio.hpp"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "MinHook.h"
#include "../../branding/runtime_branding.hpp"
#include "../../crafting/sounds.hpp"
#include "../voice_files.hpp"
#include "kcd2s/integration/script_channel.hpp"
#include "kcd2s/testkit.hpp"

namespace {

using kcd2s::sdk::Value;
namespace audio = kcds::runtime::audio;

int starts = 0;
int stops = 0;
int releases = 0;
using SetPurpose = void(__fastcall*)(void*, std::uint32_t, std::uint32_t, std::uint32_t);
using PlayFile = void(__fastcall*)(void*, const char*, float, std::uint32_t, void*);
SetPurpose set_purpose = nullptr;
PlayFile play_file = nullptr;
int switch_calls = 0;
int play_calls = 0;
void set_switch(void*, std::uint32_t, std::uint32_t, std::uint32_t) {
  ++switch_calls;
}

void play_voice(void*, const char*, float, std::uint32_t, void*) {
  ++play_calls;
}
void* proxy_slots[14] = {};
void** proxy = proxy_slots;
void* system_slots[19] = {};
void** system_table = system_slots;
kcds::runtime::branding::StartupSettingSource startup = nullptr;
std::string configured;

void* empty_callback() {
  return &starts;
}

void setup() {
  audio::stop_resource_loops();
  starts = stops = releases = 0;
  system_slots[18] = reinterpret_cast<void*>(+[](void*) -> void* { return &proxy; });
  proxy_slots[1] = reinterpret_cast<void*>(+[](void*, const char*, bool) {});
  proxy_slots[2] = reinterpret_cast<void*>(+[](void*) { ++releases; });
  proxy_slots[6] =
      reinterpret_cast<void*>(+[](void*, std::uint32_t, std::uint32_t, void*) { ++starts; });
  proxy_slots[8] = reinterpret_cast<void*>(+[](void*) { ++stops; });
  proxy_slots[13] = reinterpret_cast<void*>(+[](void*, const float*) {});
  audio::install({nullptr, reinterpret_cast<void*>(&empty_callback), nullptr});
}

void request(const char* op, double loop = 1, std::string trigger = "sound") {
  Value body(
      Value::Map{{"op", op}, {"loop", loop}, {"trigger", trigger}, {"x", 1}, {"y", 2}, {"z", 3}});
  audio::handle_runtime_message(
      Value(Value::Map{{"op", "syncRequest"}, {"id", 1}, {"request", body}}));
}

int drain(bool sent = true) {
  int answers = 0;
  audio::pump([&](const Value&) {
    ++answers;
    return sent;
  });
  return answers;
}

}  // namespace

namespace kcds::runtime::branding {
bool add_startup_setting_source(StartupSettingSource source) {
  startup = source;
  return true;
}

std::string cvar_value(const char*) {
  return configured;
}
}  // namespace kcds::runtime::branding

namespace kcds::game_client {
std::atomic<void*> local_combat_actor{nullptr};
std::atomic<std::uint32_t> local_network_id{0};

void* placed_body_entity(std::uint32_t) {
  return nullptr;
}

void* resolve_unique(const char*, const char*, int, int) {
  return nullptr;
}

void log(const char*, ...) {
}
}  // namespace kcds::game_client

namespace kcds::runtime::props::placed {
void* entity_of(std::uint32_t) {
  return nullptr;
}
}  // namespace kcds::runtime::props::placed

namespace kcds::runtime::crafting::sounds {
void* audio_system() {
  return &system_table;
}

void* audio_of(void*) {
  return nullptr;
}

std::uint32_t trigger_id(const char* name) {
  return *name ? 1 : 0;
}

void play(void*, std::uint32_t, bool) {
}

void set_local_body(void*) {
}
}  // namespace kcds::runtime::crafting::sounds

MH_STATUS WINAPI MH_CreateHook(void* target, void* detour, void** original) {
  *original = target;
  if (target == reinterpret_cast<void*>(&set_switch)) {
    set_purpose = reinterpret_cast<SetPurpose>(detour);
  } else {
    play_file = reinterpret_cast<PlayFile>(detour);
  }
  return MH_OK;
}

MH_STATUS WINAPI MH_EnableHook(void*) {
  return MH_OK;
}

KCD2S_TEST(audio, reset_forgets_voice_files_and_component_purposes) {
  setup();
  system_slots[9] = reinterpret_cast<void*>(+[](void*, const char*, std::uint32_t* id) {
    *id = 7;
    return true;
  });
  void* slots[34] = {};
  slots[28] = reinterpret_cast<void*>(&play_voice);
  slots[33] = reinterpret_cast<void*>(&set_switch);
  void** component = slots;
  audio::voices::watch(&component, &component, nullptr);
  KCD2S_CHECK(set_purpose && play_file);
  if (!set_purpose || !play_file) {
    return;
  }
  set_purpose(&component, 7, 42, 1);
  play_file(&component, "first", 0, 1, nullptr);
  auto lines = audio::voices::take_played();
  KCD2S_CHECK(lines.size() == 1 && lines[0].purpose == 42);
  play_file(&component, "pending", 0, 1, nullptr);
  audio::stop_resource_loops();
  play_file(&component, "next", 0, 1, nullptr);
  lines = audio::voices::take_played();
  KCD2S_CHECK(lines.size() == 1 && lines[0].purpose == 0 && lines[0].file == "next");
}

KCD2S_TEST(audio, pool_requested_at_startup_preserves_larger_values) {
  KCD2S_CHECK(startup != nullptr);
  if (!startup) {
    return;
  }
  std::string name;
  std::string value;
  for (const char* current : {"", "143360"}) {
    configured = current;
    KCD2S_CHECK(startup(name, value));
    KCD2S_CHECK_EQ(name, "s_FmodPrimaryPoolSize");
    KCD2S_CHECK_EQ(value, "262144");
  }
  configured = "524288";
  KCD2S_CHECK(!startup(name, value));
}

KCD2S_TEST(audio, reset_discards_old_work_and_releases_each_proxy_once) {
  setup();
  request("audioPlayAt");
  request("audioLoopAt");
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(starts, 2);
  KCD2S_CHECK_EQ(releases, 1);
  request("audioLoopAt", 2);
  audio::stop_resource_loops();
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(drain(), 0);
  KCD2S_CHECK_EQ(starts, 2);
  KCD2S_CHECK_EQ(stops, 1);
  KCD2S_CHECK_EQ(releases, 2);
}

KCD2S_TEST(audio, abandoned_starts_are_stopped_on_the_engine_thread) {
  setup();
  request("audioLoopAt");
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(drain(false), 1);
  KCD2S_CHECK_EQ(stops, 0);
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(stops, 1);
  KCD2S_CHECK_EQ(releases, 1);
  request("audioLoopAt");
  audio::frame(nullptr, nullptr);
  drain();
  request("audioLoopStop");
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(releases, 2);
}

KCD2S_TEST(audio, expired_start_cannot_leave_a_loop_behind) {
  setup();
  request("audioLoopAt");
  audio::frame(nullptr, nullptr);
  request("audioLoopAt", 2);
  std::this_thread::sleep_for(std::chrono::milliseconds(1050));
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(starts, 1);
  KCD2S_CHECK_EQ(releases, 1);
  audio::pump([&](const Value& reply) {
    KCD2S_CHECK(!kcd2s::integration::script_field(reply, "value")->as_bool());
    return true;
  });
}

KCD2S_TEST(audio, replies_count_towards_the_limit) {
  setup();
  for (int batch = 0; batch < 2; ++batch) {
    for (int i = 0; i < 256; ++i) {
      request("audioPlayAt");
    }
    audio::frame(nullptr, nullptr);
  }
  KCD2S_CHECK_EQ(starts, 256);
  KCD2S_CHECK_EQ(drain(), 256);
  request("audioPlayAt");
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(starts, 257);
}

KCD2S_TEST(audio, invalid_starts_do_not_acquire_a_proxy) {
  setup();
  request("audioLoopAt", 1.5);
  request("audioLoopAt", 1e30);
  request("audioLoopAt", 1, std::string(257, 'a'));
  request("audioLoopAt", 1, std::string("sound\0other", 11));
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(starts, 0);
  KCD2S_CHECK_EQ(releases, 0);
}

KCD2S_TEST(audio, posted_loop_stop_stops_without_sending_a_reply) {
  setup();
  request("audioLoopAt", 1);
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(starts, 1);
  KCD2S_CHECK_EQ(drain(), 1);
  Value stop(Value::Map{{"op", Value(std::string("audioLoopStop"))}, {"loop", Value(1)}});
  Value message(Value::Map{{"op", Value(std::string("syncRequest"))},
                           {"id", Value(0)},
                           {"posted", Value(true)},
                           {"request", std::move(stop)}});
  KCD2S_CHECK(audio::handle_runtime_message(message));
  audio::frame(nullptr, nullptr);
  KCD2S_CHECK_EQ(stops, 1);
  KCD2S_CHECK_EQ(releases, 1);
  int sent = 0;
  audio::pump([&](const Value&) {
    ++sent;
    return true;
  });
  KCD2S_CHECK_EQ(sent, 0);
}
