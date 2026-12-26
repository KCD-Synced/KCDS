#include "../changed_files.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::native_ui::FileBytes;
using kcds::runtime::native_ui::files_to_mount;

namespace {

FileBytes bytes(const std::string& text) {
  return FileBytes(text.begin(), text.end());
}

// The game's file system: packs stay open until the game ends, and the last one opened that has
// the path answers.
struct Game {
  std::vector<std::map<std::string, FileBytes>> packs;

  bool reads(const std::string& path, const FileBytes& wanted) const {
    for (auto pack = packs.rbegin(); pack != packs.rend(); ++pack) {
      const auto found = pack->find(path);
      if (found != pack->end()) {
        return found->second == wanted;
      }
    }
    return false;
  }

  // Joins a server whose resource sends these files; answers how many were mounted.
  std::size_t join(const std::map<std::string, FileBytes>& files) {
    std::size_t mounted = 0;
    const auto folders = files_to_mount(
        files,
        [this](const std::string& path, const FileBytes& wanted) { return reads(path, wanted); });
    for (const auto& [folder, entries] : folders) {
      std::map<std::string, FileBytes> pack;
      for (const auto& [path, data] : entries) {
        pack[folder + path] = data;
      }
      mounted += entries.size();
      packs.push_back(std::move(pack));
    }
    return mounted;
  }

  bool reads_all(const std::map<std::string, FileBytes>& files) const {
    for (const auto& [path, data] : files) {
      if (!reads(path, data)) {
        return false;
      }
    }
    return true;
  }
};

const char* kTable = "Libs/Tables/item/item__tailor.xml";
const char* kCoat = "Objects/characters/tailor/coat.mtl";
const char* kHat = "Objects/characters/tailor/hat.mtl";

}  // namespace

KCD2S_TEST(changed_files, a_first_join_mounts_a_pack_per_top_folder) {
  Game game;
  const std::map<std::string, FileBytes> files{
      {kTable, bytes("one")}, {kCoat, bytes("red")}, {kHat, bytes("blue")}};
  KCD2S_CHECK_EQ(game.join(files), std::size_t{3});
  KCD2S_CHECK_EQ(game.packs.size(), std::size_t{2});
  KCD2S_CHECK(game.reads_all(files));
}

KCD2S_TEST(changed_files, a_rejoin_without_changes_mounts_nothing) {
  Game game;
  const std::map<std::string, FileBytes> files{{kTable, bytes("one")}, {kCoat, bytes("red")}};
  game.join(files);
  KCD2S_CHECK_EQ(game.join(files), std::size_t{0});
  KCD2S_CHECK_EQ(game.packs.size(), std::size_t{2});
}

KCD2S_TEST(changed_files, a_rejoin_mounts_the_changed_and_the_added_files_only) {
  Game game;
  game.join({{kTable, bytes("one")}, {kCoat, bytes("red")}});
  const std::map<std::string, FileBytes> files{
      {kTable, bytes("two")}, {kCoat, bytes("red")}, {kHat, bytes("blue")}};
  KCD2S_CHECK_EQ(game.join(files), std::size_t{2});
  KCD2S_CHECK(game.reads_all(files));
}

KCD2S_TEST(changed_files, a_file_that_goes_back_to_an_older_version_is_mounted_again) {
  Game game;
  const std::map<std::string, FileBytes> old_files{{kCoat, bytes("red")}};
  game.join(old_files);
  game.join({{kCoat, bytes("green")}});
  KCD2S_CHECK_EQ(game.join(old_files), std::size_t{1});
  KCD2S_CHECK(game.reads_all(old_files));
}

KCD2S_TEST(changed_files, a_path_without_a_folder_is_left_out) {
  Game game;
  KCD2S_CHECK_EQ(game.join({{"coat.mtl", bytes("red")}, {"/coat.mtl", bytes("red")}}),
                 std::size_t{0});
}
