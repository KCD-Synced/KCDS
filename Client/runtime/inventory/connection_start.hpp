// Tells the first inventory tick of each connection to a server. A rejoin in the same game is a new
// connection even when the server started again: that server counts its inventory epochs from the
// start, so an epoch does not tell the two apart.
#pragma once

#include <cstdint>

namespace kcds::game_client {

class ConnectionStart {
 public:
  // Returns true once for each connection; `connection` counts the clients from 1.
  bool begin(std::uint64_t connection) {
    if (connection == connection_) {
      return false;
    }
    connection_ = connection;
    return true;
  }

 private:
  std::uint64_t connection_ = 0;
};

}  // namespace kcds::game_client
