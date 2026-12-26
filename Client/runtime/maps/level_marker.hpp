// Marker packs: how KCDS makes the game's level scan list a level it keeps in memory or in its own
// folder, without writing a byte into the game's install folder (a Microsoft Store / Xbox Game Pass
// install is read-only).
//
// The level system lists a folder of Levels/ as a level when CryPak finds <folder>/level.pak in it
// (CLevelSystem scan, FindFirst Levels/*.*, then IsFileExist). A marker pack is a small zip with an
// empty Levels/<level>/level.pak entry for every such level; mounted through ICryPak::OpenPacks
// before the scan it makes the scan list them. The pack itself lives in a folder KCDS owns,
// %LOCALAPPDATA%\KCDS\markers\<scope>\, with a name of this process, so two games never share or
// lock one another's file.
//
// Paths are wide all the way: the folder is read as a wide string (a Windows user name with other
// letters than ASCII is no reason to give up), files are written through the extended-length form
// when the path is long, and the narrow path CryPak opens is the plain ASCII one, else its Windows
// short (8.3) form when that is ASCII, else UTF-8. A path is never refused for its letters.
//
// Portable (Windows.h only where the Windows short names are asked), header only; any thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "../files/stored_zip.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace kcds::runtime::maps::marker {

// The most names tried for one marker pack when a file of that name cannot be written (held open
// by another process).
inline constexpr unsigned kMostCollisions = 8;
// A path this long (characters) is written through its extended-length form.
inline constexpr std::size_t kLongPath = 240;

// The marker pack's bytes: Levels/<level>/level.pak for every level, each an empty file (one zero
// byte; the scan only asks whether it is there).
inline std::vector<std::uint8_t> pack_bytes(const std::vector<std::string>& levels) {
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> entries;
  for (const std::string& level : levels) {
    entries.emplace_back("Levels/" + level + "/level.pak", std::vector<std::uint8_t>{0});
  }
  return files::stored_zip_entries(entries);
}

// Whether every character is ASCII.
inline bool is_ascii(const std::wstring& text) {
  for (const wchar_t c : text) {
    if (c == 0 || c > 0x7F) {
      return false;
    }
  }
  return true;
}

// An ASCII wide string as a narrow one.
inline std::string ascii_of(const std::wstring& text) {
  std::string out;
  out.reserve(text.size());
  for (const wchar_t c : text) {
    out += char(c);
  }
  return out;
}

// A wide string as UTF-8 (UTF-16 surrogate pairs joined); empty for empty text or text that is not
// valid (a lone surrogate).
inline std::string utf8_of(const std::wstring& text) {
  std::string out;
  for (std::size_t at = 0; at < text.size(); ++at) {
    std::uint32_t code = std::uint32_t(text[at]);
    if (sizeof(wchar_t) == 2 && code >= 0xD800 && code <= 0xDBFF) {
      const std::uint32_t low = at + 1 < text.size() ? std::uint32_t(text[at + 1]) : 0;
      if (low < 0xDC00 || low > 0xDFFF) {
        return {};
      }
      code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
      ++at;
    } else if (code >= 0xD800 && code <= 0xDFFF) {
      return {};
    }
    if (code > 0x10FFFF) {
      return {};
    }
    if (code < 0x80) {
      out += char(code);
    } else if (code < 0x800) {
      out += char(0xC0 | (code >> 6));
      out += char(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
      out += char(0xE0 | (code >> 12));
      out += char(0x80 | ((code >> 6) & 0x3F));
      out += char(0x80 | (code & 0x3F));
    } else {
      out += char(0xF0 | (code >> 18));
      out += char(0x80 | ((code >> 12) & 0x3F));
      out += char(0x80 | ((code >> 6) & 0x3F));
      out += char(0x80 | (code & 0x3F));
    }
  }
  return out;
}

// The extended-length form of an absolute Windows path (\\?\C:\... or \\?\UNC\server\share\...),
// which has no 260-character limit; any other text, and a path already extended, as it is. Only
// text of kLongPath characters or more is changed.
inline std::wstring extended_path(const std::wstring& path) {
  if (path.size() < kLongPath || path.rfind(L"\\\\?\\", 0) == 0 || path.rfind(L"\\\\.\\", 0) == 0) {
    return path;
  }
  std::wstring text = path;
  for (wchar_t& c : text) {
    if (c == L'/') {
      c = L'\\';
    }
  }
  if (text.rfind(L"\\\\", 0) == 0) {
    return L"\\\\?\\UNC\\" + text.substr(2);
  }
  const bool drive = text.size() > 2 && text[1] == L':' && text[2] == L'\\' &&
                     ((text[0] >= L'a' && text[0] <= L'z') || (text[0] >= L'A' && text[0] <= L'Z'));
  return drive ? L"\\\\?\\" + text : path;
}

// The path a file operation uses: extended-length on Windows when the path is long.
inline std::filesystem::path io_path(const std::filesystem::path& path) {
#ifdef _WIN32
  return std::filesystem::path(extended_path(path.wstring()));
#else
  return path;
#endif
}

// The narrow path CryPak opens for a file that is there; empty only for an empty or invalid path.
inline std::string engine_path(const std::filesystem::path& file) {
  const std::wstring wide = file.wstring();
  if (wide.empty()) {
    return {};
  }
  if (is_ascii(wide)) {
    return ascii_of(wide);
  }
#ifdef _WIN32
  // The short form exists only for files and folders that are there.
  const std::wstring source = extended_path(wide);
  const DWORD needed = GetShortPathNameW(source.c_str(), nullptr, 0);
  if (needed != 0) {
    std::wstring short_form(needed, L'\0');
    const DWORD written = GetShortPathNameW(source.c_str(), short_form.data(), needed);
    if (written != 0 && written < needed) {
      short_form.resize(written);
      if (short_form.rfind(L"\\\\?\\", 0) == 0) {
        short_form.erase(0, 4);
      }
      if (is_ascii(short_form)) {
        return ascii_of(short_form);
      }
    }
  }
#endif
  return utf8_of(wide);
}

// %LOCALAPPDATA% (wide, with no length limit); empty when it is not set.
inline std::filesystem::path local_app_data() {
#ifdef _WIN32
  wchar_t* value = nullptr;
  std::size_t length = 0;
  if (_wdupenv_s(&value, &length, L"LOCALAPPDATA") != 0 || !value) {
    return {};
  }
  std::filesystem::path out =
      value[0] != L'\0' ? std::filesystem::path(value) : std::filesystem::path();
  std::free(value);
  return out;
#else
  const char* value = std::getenv("LOCALAPPDATA");
  return value ? std::filesystem::path(value) : std::filesystem::path();
#endif
}

// The folder KCDS keeps one kind of marker packs in: <local app data>\KCDS\markers\<scope>. Empty
// when there is no local app data folder.
inline std::filesystem::path folder_for(const std::filesystem::path& local_app_data_folder,
                                        const std::wstring& scope) {
  if (local_app_data_folder.empty() || scope.empty()) {
    return {};
  }
  return local_app_data_folder / L"KCDS" / L"markers" / scope;
}

// Where a marker pack was written, and why not when it was not.
struct Placement {
  std::filesystem::path file;
  // The narrow path for CryPak's OpenPacks; empty when the pack was not written.
  std::string path;
  std::string error;

  bool ok() const {
    return !path.empty();
  }
};

// The name of a marker pack of this process: <stem>-<process>-<sequence>[-<try>].pak.
inline std::wstring pack_name(const std::wstring& stem, unsigned long process, unsigned sequence,
                              unsigned attempt) {
  std::wstring name = stem + L"-" + std::to_wstring(process) + L"-" + std::to_wstring(sequence);
  if (attempt != 0) {
    name += L"-" + std::to_wstring(attempt);
  }
  return name + L".pak";
}

// Earlier games' marker packs of this stem in the folder are removed (one a running game has open
// is locked and stays).
inline void remove_earlier(const std::filesystem::path& folder, const std::wstring& stem) {
  std::error_code error;
  std::vector<std::filesystem::path> earlier;
  std::filesystem::directory_iterator at(io_path(folder), error);
  const std::filesystem::directory_iterator end;
  // Stepped with the non-throwing increment: a folder that stops being readable ends the walk.
  while (!error && at != end) {
    const std::wstring name = at->path().filename().wstring();
    if (name.rfind(stem + L"-", 0) == 0 && at->path().extension() == L".pak") {
      earlier.push_back(at->path());
    }
    at.increment(error);
  }
  for (const auto& old : earlier) {
    std::error_code ignored;
    std::filesystem::remove(io_path(old), ignored);
  }
}

// Writes a marker pack into `folder` under a name of this process and returns CryPak's path for
// it. The name is never shared with another process; a file of that name that cannot be written is
// skipped for the next name, kMostCollisions times.
inline Placement place(const std::filesystem::path& folder, const std::wstring& stem,
                       unsigned long process, unsigned sequence,
                       const std::vector<std::uint8_t>& bytes) {
  Placement placed;
  if (folder.empty()) {
    placed.error = "no folder of KCDS's own for the marker pack (LOCALAPPDATA is not set)";
    return placed;
  }
  std::error_code error;
  std::filesystem::create_directories(io_path(folder), error);
  // Never the throwing forms: a file system error here is a reason to report, not an exception out
  // of the game's start.
  std::error_code probe;
  if (error && !std::filesystem::is_directory(io_path(folder), probe)) {
    placed.error = "the marker folder could not be created: " + error.message();
    return placed;
  }
  for (unsigned attempt = 0; attempt < kMostCollisions; ++attempt) {
    const std::filesystem::path file = folder / pack_name(stem, process, sequence, attempt);
    bool written = false;
    {
      std::ofstream out(io_path(file), std::ios::binary | std::ios::trunc);
      if (out) {
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        out.flush();
        written = bool(out);
      }
    }
    if (!written) {
      std::error_code ignored;
      std::filesystem::remove(io_path(file), ignored);
      continue;
    }
    const std::string narrow = engine_path(file);
    if (narrow.empty()) {
      std::error_code ignored;
      std::filesystem::remove(io_path(file), ignored);
      placed.error = "the marker pack's path cannot be given to the game";
      return placed;
    }
    placed.file = file;
    placed.path = narrow;
    return placed;
  }
  placed.error = "the marker pack could not be written (the folder is not writable)";
  return placed;
}

}  // namespace kcds::runtime::maps::marker
