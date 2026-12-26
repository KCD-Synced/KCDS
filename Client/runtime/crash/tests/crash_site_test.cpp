#include "../crash_site.hpp"

#include <cstdint>

#include "kcd2s/testkit.hpp"

using kcds::runtime::crash::crash_site;

KCD2S_TEST(crash_site, names_the_module_and_the_offset_in_lower_case) {
  KCD2S_CHECK_EQ(crash_site("kcd2s-game-client-v4.dll", 0x7ffcd348dc82ull, 0x7ffcd2ea0000ull),
                 std::string("kcd2s-game-client-v4.dll+0x5edc82"));
  KCD2S_CHECK_EQ(
      crash_site("C:\\Games\\KCDS\\KCD2S-Game-Client-V4.DLL", 0x180000010ull, 0x180000000ull),
      std::string("kcd2s-game-client-v4.dll+0x10"));
  KCD2S_CHECK_EQ(crash_site("/opt/kcds/WHGame.DLL", 0x1000ull, 0x400ull),
                 std::string("whgame.dll+0xc00"));
}

KCD2S_TEST(crash_site, is_the_same_for_every_load_base_of_one_build) {
  const std::uint64_t offset = 0x5d4478;
  const std::uint64_t bases[] = {0x7ffcd2ea0000ull, 0x7ffcd71a0000ull, 0x7ffcda070000ull,
                                 0x7ff9e5890000ull};
  const std::string first = crash_site("kcd2s-game-client-v4.dll", bases[0] + offset, bases[0]);
  for (const std::uint64_t base : bases) {
    KCD2S_CHECK_EQ(crash_site("kcd2s-game-client-v4.dll", base + offset, base), first);
  }
  KCD2S_CHECK_EQ(first, std::string("kcd2s-game-client-v4.dll+0x5d4478"));
}

KCD2S_TEST(crash_site, falls_back_to_the_bare_address_without_a_module) {
  KCD2S_CHECK_EQ(crash_site("", 0x7ffcd348dc82ull, 0x7ffcd2ea0000ull),
                 std::string("0x7ffcd348dc82"));
  KCD2S_CHECK_EQ(crash_site("C:\\Windows\\System32\\", 0x2000ull, 0x1000ull),
                 std::string("0x2000"));
  // An address below the module's base is not inside it.
  KCD2S_CHECK_EQ(crash_site("a.dll", 0x10ull, 0x20ull), std::string("0x10"));
  KCD2S_CHECK_EQ(crash_site("", 0ull, 0ull), std::string("0x0"));
}

KCD2S_TEST(crash_site, the_module_start_is_offset_zero) {
  KCD2S_CHECK_EQ(crash_site("x.dll", 0x5000ull, 0x5000ull), std::string("x.dll+0x0"));
}
