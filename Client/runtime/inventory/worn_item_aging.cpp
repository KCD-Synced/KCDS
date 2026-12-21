#include "worn_item_aging.hpp"

#include <atomic>
#include <cstdint>

#include "MinHook.h"
#include "worn_item_aging_check.hpp"

namespace kcds::runtime::inventory::worn_aging {
namespace {

// (the step's owner, the person's inventory, their worn-item records { begin, end }, the result
// it adds to, the time's scale) -> whether anything changed.
using AgingStep = std::uint8_t(__fastcall*)(void* self, void* inventory, void** records,
                                            void* result, int scale);

// The most left-out persons logged in a game.
constexpr unsigned kToldMax = 20;

AgingStep original_aging_step = nullptr;
Logger log_line = nullptr;
std::atomic<unsigned> told{0};

std::uint8_t __fastcall guarded_aging_step(void* self, void* inventory, void** records,
                                           void* result, int scale) {
  if (inventory && records && !every_worn_item_has_record(inventory, records)) {
    if (log_line && told.fetch_add(1) < kToldMax) {
      log_line(
          "INVENTORY worn-item aging left out a person wearing an item without its record "
          "(inventory %p)",
          inventory);
    }
    return 0;
  }
  return original_aging_step(self, inventory, records, result, scale);
}

}  // namespace

bool install(void* aging_step, Logger logger) {
  log_line = logger;
  if (!aging_step) {
    return false;
  }
  const bool hooked = MH_CreateHook(aging_step, reinterpret_cast<void*>(&guarded_aging_step),
                                    reinterpret_cast<void**>(&original_aging_step)) == MH_OK &&
                      MH_EnableHook(aging_step) == MH_OK;
  if (!hooked) {
    original_aging_step = nullptr;
  }
  return hooked;
}

}  // namespace kcds::runtime::inventory::worn_aging
