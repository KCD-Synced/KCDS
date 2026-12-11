#include "soul_death.hpp"

#include <cstddef>
#include <cstdint>

#include "MinHook.h"
#include "knockout.hpp"

namespace kcds::runtime::knockout::soul_death {
namespace {

using Check = void(__fastcall*)(void* soul, void* killer);

// The soul's health, which the check compares with 0.
constexpr std::size_t kSoulHealth = 1800;

Check original_check = nullptr;
bool (*replica_soul)(void*) = nullptr;

void __fastcall hooked_check(void* soul, void* killer) {
  const bool dying = soul && *reinterpret_cast<const float*>(static_cast<std::uint8_t*>(soul) +
                                                             kSoulHealth) <= 0.0f;
  if (dying) {
    const bool replica = replica_soul && replica_soul(soul);
    if (refuse_death(soul, replica)) {
      return;
    }
  }
  original_check(soul, killer);
}

}  // namespace

bool install(void* check, bool (*is_replica)(void* soul)) {
  replica_soul = is_replica;
  return check &&
         MH_CreateHook(check, reinterpret_cast<void*>(hooked_check),
                       reinterpret_cast<void**>(&original_check)) == MH_OK &&
         MH_EnableHook(check) == MH_OK;
}

}  // namespace kcds::runtime::knockout::soul_death
