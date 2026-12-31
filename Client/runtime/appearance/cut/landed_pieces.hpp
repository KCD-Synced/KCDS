// Tells the server where the pieces cut off the local player's clothes lie (loose_pieces.hpp).
#pragma once

#include <mutex>
#include <string>
#include <utility>

#include "../../core/client_internal.hpp"
#include "loose_pieces.hpp"

namespace kcds::game_client {

inline void tell_landed_pieces() {
  namespace loose_pieces = kcds::runtime::appearance::cut::loose_pieces;
  using State = loose_pieces::PieceState;
  const auto name_of = [](State state) -> std::string {
    if (state == State::Held) {
      return "held";
    }
    return state == State::Gone ? "gone" : "lies";
  };
  namespace sdk = kcd2s::sdk;
  loose_pieces::tell_landed([&](const loose_pieces::Landed& piece) {
    std::lock_guard<std::mutex> lock(network_mutex);
    sdk::Value::Map position{{"x", sdk::Value(double(piece.position[0]))},
                             {"y", sdk::Value(double(piece.position[1]))},
                             {"z", sdk::Value(double(piece.position[2]))}};
    sdk::Value::Map message{{"op", sdk::Value(std::string("modelPieceLand"))},
                            {"cut", sdk::Value(std::int64_t(piece.cut))},
                            {"state", sdk::Value(name_of(piece.state))},
                            {"position", sdk::Value(std::move(position))},
                            {"area", sdk::Value(double(piece.area))}};
    return client->peer().send_script(sdk::Value(std::move(message)));
  });
}

}  // namespace kcds::game_client
