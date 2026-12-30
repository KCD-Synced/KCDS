// Pure C++ 1:N enemy relationship tracking for server NPCs fighting multiple foes.
#pragma once

#include <cstddef>
#include <unordered_map>
#include <unordered_set>

namespace kcds::runtime::npcs::attack {

// Maps each attacking NPC soul to the set of target souls it is currently hostile toward.
// Symmetrical lookup lets both the NPC and every engaged target see each other as enemies.
class EnemyPairs {
 public:
  void mark(const void* npc_soul, const void* target_soul) {
    if (!npc_soul || !target_soul) {
      return;
    }
    by_npc_[npc_soul].insert(target_soul);
  }

  void unmark(const void* npc_soul) {
    if (!npc_soul) {
      return;
    }
    by_npc_.erase(npc_soul);
  }

  void unmark_pair(const void* npc_soul, const void* target_soul) {
    if (!npc_soul || !target_soul) {
      return;
    }
    auto it = by_npc_.find(npc_soul);
    if (it == by_npc_.end()) {
      return;
    }
    it->second.erase(target_soul);
    if (it->second.empty()) {
      by_npc_.erase(it);
    }
  }

  void unmark_target(const void* target_soul) {
    if (!target_soul) {
      return;
    }
    for (auto it = by_npc_.begin(); it != by_npc_.end();) {
      it->second.erase(target_soul);
      if (it->second.empty()) {
        it = by_npc_.erase(it);
      } else {
        ++it;
      }
    }
  }

  void clear() {
    by_npc_.clear();
  }

  bool enemies(const void* source, const void* target) const {
    if (!source || !target) {
      return false;
    }
    if (const auto it = by_npc_.find(source); it != by_npc_.end() && it->second.count(target)) {
      return true;
    }
    if (const auto it = by_npc_.find(target); it != by_npc_.end() && it->second.count(source)) {
      return true;
    }
    return false;
  }

  std::size_t foe_count(const void* npc_soul) const {
    if (!npc_soul) {
      return 0;
    }
    const auto it = by_npc_.find(npc_soul);
    return it != by_npc_.end() ? it->second.size() : 0;
  }

 private:
  std::unordered_map<const void*, std::unordered_set<const void*>> by_npc_;
};

}  // namespace kcds::runtime::npcs::attack
