// A tiny resource runtime child that reports runtimeFailed and stays alive until terminated,
// so recovery tests can verify the client tears down the stalled host and retries before failing.
#include "kcd2s/sdk/marshal.hpp"
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

using kcd2s::sdk::Value;

int main() {
#ifdef _WIN32
  if (_setmode(_fileno(stdout), _O_BINARY) == -1) {
    return 4;
  }
#endif
  const auto bytes = kcd2s::sdk::encode(
      Value(Value::Map{{"op", Value("runtimeFailed")}, {"text", Value("simulated stall")}}));
  static constexpr char hex[] = "0123456789abcdef";
  std::string line;
  line.reserve(bytes.size() * 2 + 1);
  for (const auto byte : bytes) {
    line += hex[byte >> 4];
    line += hex[byte & 15];
  }
  line += '\n';
  std::cout << line << std::flush;
  // Stay alive longer than the test deadline so the parent must terminate this child itself.
  std::this_thread::sleep_for(std::chrono::seconds(30));
  return 0;
}
