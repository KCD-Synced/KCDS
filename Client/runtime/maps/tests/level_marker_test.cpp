// Marker packs (maps/level_marker.hpp): the zip's validity, wide / Unicode / long paths, and the
// placement in a folder of KCDS's own. Portable: no game, only the file system.
#include "../level_marker.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

#include "../../files/zip_read.hpp"
#include "kcd2s/testkit.hpp"

namespace marker = kcds::runtime::maps::marker;
namespace files = kcds::runtime::files;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

// A folder of this test under the temp folder, named with letters outside ASCII (a Windows user
// with such a name is the case this exists for); removed when the test ends.
struct TempFolder {
  fs::path path;

  explicit TempFolder(const std::wstring& name) {
    path = fs::temp_directory_path() / (L"kcds-marker-test-" + name);
    std::error_code error;
    fs::remove_all(marker::io_path(path), error);
  }

  ~TempFolder() {
    std::error_code error;
    fs::remove_all(marker::io_path(path), error);
  }
};

Bytes read_all(const fs::path& file) {
  std::ifstream in(marker::io_path(file), std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool touch(const fs::path& file) {
  std::ofstream out(marker::io_path(file), std::ios::binary);
  out << "x";
  return bool(out);
}

}  // namespace

KCD2S_TEST(level_marker, pack_is_a_valid_zip_with_empty_level_files) {
  const Bytes pack = marker::pack_bytes({"kcds_studio"});
  const files::ZipReadAt read = files::zip_in_memory(pack);
  const auto entries = files::zip_entries(read, pack.size());
  KCD2S_CHECK(entries.has_value());
  KCD2S_CHECK_EQ(entries->size(), std::size_t(1));
  KCD2S_CHECK_EQ((*entries)[0].name, std::string("Levels/kcds_studio/level.pak"));
  KCD2S_CHECK_EQ((*entries)[0].method, std::uint16_t(0));
  // The bytes read back with their size and CRC checked.
  const auto data = files::zip_entry_bytes(read, (*entries)[0]);
  KCD2S_CHECK(data.has_value());
  KCD2S_CHECK_EQ(data->size(), std::size_t(1));
}

KCD2S_TEST(level_marker, pack_lists_every_level_in_order) {
  const Bytes pack = marker::pack_bytes({"kcds_map_a", "kcds_map_b", "kcds_studio"});
  const auto entries = files::zip_entries(files::zip_in_memory(pack), pack.size());
  KCD2S_CHECK(entries.has_value());
  KCD2S_CHECK_EQ(entries->size(), std::size_t(3));
  KCD2S_CHECK_EQ((*entries)[0].name, std::string("Levels/kcds_map_a/level.pak"));
  KCD2S_CHECK_EQ((*entries)[1].name, std::string("Levels/kcds_map_b/level.pak"));
  KCD2S_CHECK_EQ((*entries)[2].name, std::string("Levels/kcds_studio/level.pak"));
}

KCD2S_TEST(level_marker, utf8_of_joins_surrogates_and_refuses_broken_text) {
  KCD2S_CHECK_EQ(marker::utf8_of(L"abc"), std::string("abc"));
  KCD2S_CHECK_EQ(marker::utf8_of(L"\u00e9"), std::string("\xC3\xA9"));
  KCD2S_CHECK_EQ(marker::utf8_of(L"\u65e5\u672c"), std::string("\xE6\x97\xA5\xE6\x9C\xAC"));
  KCD2S_CHECK_EQ(marker::utf8_of(L"\U0001F600"), std::string("\xF0\x9F\x98\x80"));
  KCD2S_CHECK(marker::utf8_of(L"").empty());
  if constexpr (sizeof(wchar_t) == 2) {
    // A lone surrogate is not text.
    KCD2S_CHECK(marker::utf8_of(std::wstring(1, wchar_t(0xD83D))).empty());
    KCD2S_CHECK(marker::utf8_of(std::wstring(1, wchar_t(0xDE00))).empty());
  }
}

KCD2S_TEST(level_marker, is_ascii_tells_plain_text_from_other_letters) {
  KCD2S_CHECK(marker::is_ascii(L"C:\\Users\\player\\AppData"));
  KCD2S_CHECK(!marker::is_ascii(L"C:\\Users\\J\u00fcrgen"));
  KCD2S_CHECK(!marker::is_ascii(L"C:\\Users\\\u65e5\u672c"));
}

KCD2S_TEST(level_marker, extended_path_only_changes_long_absolute_windows_paths) {
  const std::wstring shorter = L"C:\\Users\\player\\KCDS";
  KCD2S_CHECK(marker::extended_path(shorter) == shorter);
  const std::wstring segment(60, L'a');
  const std::wstring tail =
      segment + L"\\" + segment + L"\\" + segment + L"\\" + segment + L"\\" + segment;
  KCD2S_CHECK(marker::extended_path(L"C:\\" + tail) == L"\\\\?\\C:\\" + tail);
  // Forward slashes are what the extended form needs backslashes for.
  std::wstring slashes = L"C:/" + tail;
  for (wchar_t& c : slashes) {
    if (c == L'\\') {
      c = L'/';
    }
  }
  KCD2S_CHECK(marker::extended_path(slashes) == L"\\\\?\\C:\\" + tail);
  KCD2S_CHECK(marker::extended_path(L"\\\\server\\share\\" + tail) ==
              L"\\\\?\\UNC\\server\\share\\" + tail);
  // Already extended, or not absolute: as it is.
  KCD2S_CHECK(marker::extended_path(L"\\\\?\\C:\\" + tail) == L"\\\\?\\C:\\" + tail);
  KCD2S_CHECK(marker::extended_path(tail) == tail);
}

KCD2S_TEST(level_marker, engine_path_is_never_refused_for_its_letters) {
  KCD2S_CHECK_EQ(marker::engine_path(fs::path(L"C:\\KCDS\\markers\\studio\\a.pak")),
                 std::string("C:\\KCDS\\markers\\studio\\a.pak"));
  KCD2S_CHECK(marker::engine_path(fs::path()).empty());
  // A file that is not there has no short form: UTF-8.
  const fs::path unicode = fs::path(L"C:\\Users\\J\u00fcrgen\\\u65e5\u672c\\none-such-file.pak");
  const std::string narrow = marker::engine_path(unicode);
  KCD2S_CHECK(!narrow.empty());
  KCD2S_CHECK_EQ(narrow, marker::utf8_of(unicode.wstring()));
}

KCD2S_TEST(level_marker, folder_for_lies_under_kcds_in_local_app_data) {
  KCD2S_CHECK(marker::folder_for(fs::path(), L"studio").empty());
  KCD2S_CHECK(marker::folder_for(fs::path(L"C:\\Users\\p\\AppData\\Local"), L"").empty());
  const fs::path folder = marker::folder_for(fs::path(L"C:\\Users\\p\\AppData\\Local"), L"studio");
  KCD2S_CHECK(folder.filename().wstring() == L"studio");
  KCD2S_CHECK(folder.parent_path().filename().wstring() == L"markers");
  KCD2S_CHECK(folder.parent_path().parent_path().filename().wstring() == L"KCDS");
}

KCD2S_TEST(level_marker, names_are_of_the_process_and_never_shared) {
  const std::wstring first = marker::pack_name(L"studio", 4242, 1, 0);
  KCD2S_CHECK(first == L"studio-4242-1.pak");
  KCD2S_CHECK(marker::pack_name(L"studio", 4242, 2, 0) != first);
  KCD2S_CHECK(marker::pack_name(L"studio", 4243, 1, 0) != first);
  KCD2S_CHECK(marker::pack_name(L"studio", 4242, 1, 1) == L"studio-4242-1-1.pak");
}

KCD2S_TEST(level_marker, place_writes_the_pack_into_a_unicode_folder) {
  TempFolder temp(L"\u00fcnicode-\u65e5\u672c");
  const Bytes bytes = marker::pack_bytes({"kcds_studio"});
  const marker::Placement placed =
      marker::place(temp.path / L"KCDS" / L"markers" / L"studio", L"studio", 4242, 1, bytes);
  KCD2S_CHECK(placed.ok());
  KCD2S_CHECK(placed.error.empty());
  KCD2S_CHECK(!placed.path.empty());
  KCD2S_CHECK(fs::is_regular_file(placed.file));
  KCD2S_CHECK(read_all(placed.file) == bytes);
  KCD2S_CHECK(placed.file.filename().wstring() == L"studio-4242-1.pak");
  // The pack on disk is the marker zip.
  const Bytes on_disk = read_all(placed.file);
  const auto entries = files::zip_entries(files::zip_in_memory(on_disk), on_disk.size());
  KCD2S_CHECK(entries.has_value());
  KCD2S_CHECK_EQ((*entries)[0].name, std::string("Levels/kcds_studio/level.pak"));
}

KCD2S_TEST(level_marker, place_fails_with_a_reason_instead_of_writing_elsewhere) {
  const Bytes bytes = marker::pack_bytes({"kcds_studio"});
  const marker::Placement none = marker::place(fs::path(), L"studio", 1, 1, bytes);
  KCD2S_CHECK(!none.ok());
  KCD2S_CHECK(!none.error.empty());
  KCD2S_CHECK(none.path.empty());

  // A folder that is a file cannot be made.
  TempFolder temp(L"blocked");
  KCD2S_CHECK(fs::create_directories(temp.path));
  KCD2S_CHECK(touch(temp.path / L"markers"));
  const marker::Placement blocked =
      marker::place(temp.path / L"markers" / L"studio", L"studio", 1, 1, bytes);
  KCD2S_CHECK(!blocked.ok());
  KCD2S_CHECK(!blocked.error.empty());
}

KCD2S_TEST(level_marker, remove_earlier_takes_only_the_stems_packs) {
  TempFolder temp(L"earlier");
  KCD2S_CHECK(fs::create_directories(temp.path));
  KCD2S_CHECK(touch(temp.path / L"studio-1-1.pak"));
  KCD2S_CHECK(touch(temp.path / L"studio-2-1.pak"));
  KCD2S_CHECK(touch(temp.path / L"maps-1-1.pak"));
  KCD2S_CHECK(touch(temp.path / L"studio-notes.txt"));
  marker::remove_earlier(temp.path, L"studio");
  KCD2S_CHECK(!fs::exists(temp.path / L"studio-1-1.pak"));
  KCD2S_CHECK(!fs::exists(temp.path / L"studio-2-1.pak"));
  KCD2S_CHECK(fs::exists(temp.path / L"maps-1-1.pak"));
  KCD2S_CHECK(fs::exists(temp.path / L"studio-notes.txt"));
}

#ifdef _WIN32
KCD2S_TEST(level_marker, place_works_past_the_260_character_limit) {
  TempFolder temp(L"long");
  fs::path folder = temp.path;
  for (int level = 0; level < 6; ++level) {
    folder /= std::wstring(55, wchar_t(L'a' + level));
  }
  KCD2S_CHECK(folder.wstring().size() > 300);
  const Bytes bytes = marker::pack_bytes({"kcds_studio"});
  const marker::Placement placed = marker::place(folder, L"studio", 4242, 1, bytes);
  KCD2S_CHECK(placed.ok());
  KCD2S_CHECK(read_all(placed.file) == bytes);
  marker::remove_earlier(folder, L"studio");
  std::error_code error;
  KCD2S_CHECK(!fs::exists(marker::io_path(placed.file), error));
}
#endif

KCD2S_TEST(level_marker, place_reports_a_bad_folder_instead_of_throwing) {
  const Bytes bytes = marker::pack_bytes({"kcds_studio"});
  // A name Windows refuses (and a folder under a file): reasons to report, never exceptions out of
  // the game's start.
  const fs::path bad = fs::temp_directory_path() / L"kcds-marker-test-bad|name?" / L"studio";
  const marker::Placement placed = marker::place(bad, L"studio", 1, 1, bytes);
  KCD2S_CHECK(placed.ok() != !placed.error.empty());
  if (placed.ok()) {
    std::error_code error;
    fs::remove_all(bad.parent_path(), error);
  }
  // A folder that is not there is walked as an empty one.
  marker::remove_earlier(fs::temp_directory_path() / L"kcds-marker-test-none-such" / L"x",
                         L"studio");
  marker::remove_earlier(fs::path(), L"studio");
}
