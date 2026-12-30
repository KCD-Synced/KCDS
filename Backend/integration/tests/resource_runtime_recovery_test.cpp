// Proves Client restarts a runtime that reports runtimeFailed (even while the child stays alive)
// and only reports resource_runtime_failed() once all automatic restarts are exhausted.
#include "../local/runtime.hpp"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcd2s::local::Client;
using kcd2s::local::process_text;

namespace {

const kcd2s::local::Winsock& winsock() {
  static const kcd2s::local::Winsock instance;
  return instance;
}

bool wait_for_log(Client& client, const std::vector<std::string>& logs,
                  const std::string& substring, double now) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (std::chrono::steady_clock::now() < deadline) {
    client.tick(now);
    for (const auto& entry : logs) {
      if (entry.find(substring) != std::string::npos) {
        return true;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return false;
}

}  // namespace

KCD2S_TEST(resource_runtime_recovery, restarts_before_reporting_failure) {
  (void)winsock();
  Client client("127.0.0.1", 0);
  client.set_offline();
  std::vector<std::string> logs;
  client.set_resource_logger([&](const std::string& text) { logs.push_back(text); });

  const auto start = std::chrono::steady_clock::now();
  client.start_resource_runtime(process_text(KCDS_FAILING_RUNTIME_CHILD));
  double now = 100.0;

  // Five automatic restarts run (generations 1..6) before failure becomes final.
  for (int restart = 1; restart <= 5; ++restart) {
    logs.clear();
    KCD2S_CHECK(client.resource_runtime_generation() == static_cast<std::uint32_t>(restart));
    KCD2S_CHECK(wait_for_log(client, logs, "runtime failed: simulated stall", now));
    // While restarts remain, world loading must keep waiting for the restarted runtime.
    KCD2S_CHECK(!client.resource_runtime_failed());
    // Restart waits for the retry delay before launching a fresh child.
    client.tick(now + 1.0);
    KCD2S_CHECK(client.resource_runtime_generation() == static_cast<std::uint32_t>(restart));
    now += 2.1;
    client.tick(now);
    KCD2S_CHECK(client.resource_runtime_generation() == static_cast<std::uint32_t>(restart + 1));
    KCD2S_CHECK(!client.resource_runtime_failed());
  }

  // Once the final restarted generation fails, no restarts remain and failure is reported.
  logs.clear();
  KCD2S_CHECK(client.resource_runtime_generation() == 6u);
  KCD2S_CHECK(wait_for_log(client, logs, "runtime failed: simulated stall", now));
  KCD2S_CHECK(client.resource_runtime_failed());
  client.tick(now + 10.0);
  KCD2S_CHECK(client.resource_runtime_generation() == 6u);
  KCD2S_CHECK(client.resource_runtime_failed());

  // Terminating the stalled child immediately avoids waiting for the normal shutdown grace period.
  const auto elapsed = std::chrono::steady_clock::now() - start;
  KCD2S_CHECK(elapsed < std::chrono::seconds(10));
}
