// server.json blockedScripts: the list read into the paths of the game's script modules.
#include "../local/config/blocked_scripts.hpp"

#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcd2s::local::config::blocked_scripts;

KCD2S_TEST(blocked_scripts, reads_module_paths_written_either_way) {
  std::vector<std::string> paths;
  std::string problem;
  KCD2S_CHECK(
      blocked_scripts(" kutnohorsko::tarasMura, kutnohorsko/eventPlaces/ksta_tarasMura1,"
                      "brambora::Barbora::klaster::artefakt",
                      paths, problem));
  KCD2S_CHECK(paths.size() == 3);
  KCD2S_CHECK(paths[0] == "kutnohorsko::tarasMura");
  KCD2S_CHECK(paths[1] == "kutnohorsko::eventPlaces::ksta_tarasMura1");
  KCD2S_CHECK(paths[2] == "klaster::artefakt");
}

KCD2S_TEST(blocked_scripts, an_empty_list_is_none) {
  std::vector<std::string> paths = {"left over"};
  std::string problem;
  KCD2S_CHECK(blocked_scripts("", paths, problem));
  KCD2S_CHECK(paths.empty());
  KCD2S_CHECK(blocked_scripts(" , ,", paths, problem));
  KCD2S_CHECK(paths.empty());
}

KCD2S_TEST(blocked_scripts, refuses_what_is_not_a_module_path) {
  std::vector<std::string> paths;
  std::string problem;
  KCD2S_CHECK(!blocked_scripts("kutnohorsko::taras.xml", paths, problem));
  KCD2S_CHECK(problem.find("taras.xml") != std::string::npos);
  std::string many;
  for (int i = 0; i < 65; ++i) {
    many += "a,";
  }
  KCD2S_CHECK(!blocked_scripts(many, paths, problem));
}
