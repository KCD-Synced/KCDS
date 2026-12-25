#include "../game_folder.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::game_folder::root_of;

KCD2S_TEST(game_folder, bin_build_layout_is_two_folders_up) {
  KCD2S_CHECK(root_of("C:/Games/KCD2/Bin/Win64MasterMasterSteamPGO/KingdomCome.exe") ==
              std::filesystem::path("C:/Games/KCD2"));
  KCD2S_CHECK(root_of("C:/Games/KCD2/bin/Win64MasterMasterGogPGO/KingdomCome.exe") ==
              std::filesystem::path("C:/Games/KCD2"));
  KCD2S_CHECK(root_of("C:/Games/KCD2/Bin/Win64MasterMasterEgsPGO/KingdomCome.exe") ==
              std::filesystem::path("C:/Games/KCD2"));
#ifdef _WIN32
  const std::filesystem::path steam_root =
      root_of(L"C:\\Games\\KCD2\\Bin\\Win64MasterMasterSteamPGO\\KingdomCome.exe");
  KCD2S_CHECK(steam_root == std::filesystem::path(L"C:\\Games\\KCD2"));
  KCD2S_CHECK((steam_root / L"Data" / L"Levels" / L"klaster" / L"level.pak") ==
              std::filesystem::path(L"C:\\Games\\KCD2\\Data\\Levels\\klaster\\level.pak"));
#endif
}

KCD2S_TEST(game_folder, store_layout_keeps_the_exe_in_the_install_folder) {
  const std::filesystem::path xbox_root =
      root_of("D:/XboxGames/Kingdom Come- Deliverance II/Content/KingdomCome.exe");
  KCD2S_CHECK(xbox_root ==
              std::filesystem::path("D:/XboxGames/Kingdom Come- Deliverance II/Content"));
  KCD2S_CHECK(
      (xbox_root / "Data" / "Levels" / "klaster" / "level.pak") ==
      std::filesystem::path("D:/XboxGames/Kingdom Come- Deliverance II/Content/Data/Levels/klaster/"
                            "level.pak"));
  KCD2S_CHECK((xbox_root / "Data" / "Levels" / "kcds_studio" / "level.pak") ==
              std::filesystem::path(
                  "D:/XboxGames/Kingdom Come- Deliverance II/Content/Data/Levels/kcds_studio/"
                  "level.pak"));
#ifdef _WIN32
  const std::filesystem::path xbox_wide =
      root_of(L"D:\\XboxGames\\Kingdom Come- Deliverance II\\Content\\KingdomCome.exe");
  KCD2S_CHECK(xbox_wide ==
              std::filesystem::path(L"D:\\XboxGames\\Kingdom Come- Deliverance II\\Content"));
#endif
  // A folder only named like Bin's build folder is not mistaken for one.
  KCD2S_CHECK(root_of("C:/Binaries/Game/KingdomCome.exe") ==
              std::filesystem::path("C:/Binaries/Game"));
  // Mixed-case BIN inside a Content folder still resolves to Content.
  KCD2S_CHECK(root_of("D:/XboxGames/KCD2/Content/BIN/Win64MasterMaster/KingdomCome.exe") ==
              std::filesystem::path("D:/XboxGames/KCD2/Content"));
  KCD2S_CHECK(root_of("") == std::filesystem::path());
}
