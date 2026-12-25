#pragma once

#include <array>
#include <cstddef>

namespace kcds::runtime::identity {

// Epic Games Store sandbox namespace for Kingdom Come: Deliverance II.
inline constexpr char kEpicCatalogNamespace[] = "e5429798296d4f78b8090f243b00cf11";

// EOS limits a single QueryOwnershipToken call to 32 catalog item IDs.
inline constexpr std::size_t kMaxEpicCatalogItems = 32;

// Base-game audience catalog items recognized by the game's Epic releases.
// Querying both keeps post-launch editions (including Royal Edition) and
// pre-purchase copies working together in one ownership token request.
inline constexpr std::array<const char*, 2> kEpicCatalogItems = {
    "f885cfa7f3974f46abfbf4ae5dcb11a0",  // Base game audience (DevGeneralAudience).
    "d7a97fd7d48c4963bdae64681e4cd874",  // Pre-purchase audience (PrePurchaseDevGeneralAudience).
};

static_assert(!kEpicCatalogItems.empty());
static_assert(kEpicCatalogItems.size() <= kMaxEpicCatalogItems);

}  // namespace kcds::runtime::identity
