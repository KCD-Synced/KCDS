#include "kcd2s/integration/server.hpp"
#include "kcd2s/integration/client_peer.hpp"
#include "kcd2s/integration/world_config.hpp"
#include "kcd2s/testkit.hpp"
using namespace kcd2s;
using namespace kcd2s::integration;

KCD2S_TEST(world_config, server_map_and_ready_gate) {
  replication::SchemaRegistry schema;
  auto type = schema.define("Player")
                  .field("position", replication::FieldKind::Vec3, replication::Priority::High,
                         replication::Authority::Owner)
                  .id();
  Server server(schema);
  server.world().set_tick(1);
  auto e = server.world().spawn(type);
  server.world().write(e, 0, core::Vec3{});
  auto links = transport::make_loopback_pair();
  auto p = server.add_client(links.first.get(), e, 10000);
  WorldConfig c;
  c.map = "klaster";
  KCD2S_CHECK(server.configure_world(p, c));
  server.set_owner(e, p);
  ClientPeer client(schema, links.second.get());
  double now = 0;
  auto tick = [&] {
    now += 1.0 / 60;
    server.world().set_tick(server.world().tick() + 1);
    server.tick(now);
    client.tick(now);
  };
  for (int i = 0; i < 8; ++i)
    tick();
  KCD2S_CHECK(client.world_config().has_value());
  KCD2S_CHECK_EQ(client.world_config()->map, std::string("klaster"));
  KCD2S_CHECK(client.world_config()->debug);
  KCD2S_CHECK(!client.world_config()->quests);
  client.send_input(e, {{0, core::Vec3{7, 8, 9}}});
  for (int i = 0; i < 5; ++i)
    tick();
  KCD2S_CHECK(std::get<core::Vec3>(*server.world().read(e, 0)) == core::Vec3{});
  KCD2S_CHECK(!client.mark_world_ready(99));
  KCD2S_CHECK(client.mark_world_ready(1));
  for (int i = 0; i < 5; ++i)
    tick();
  client.send_input(e, {{0, core::Vec3{7, 8, 9}}});
  for (int i = 0; i < 5; ++i)
    tick();
  auto pos = std::get<core::Vec3>(*server.world().read(e, 0));
  KCD2S_CHECK_EQ(pos.x, 7.0f);
  c.map = "trosecko";
  c.revision = 2;
  KCD2S_CHECK(server.configure_world(p, c));
  for (int i = 0; i < 5; ++i)
    tick();
  KCD2S_CHECK(!client.world_ready());
  KCD2S_CHECK(!client.mark_world_ready(1));
  KCD2S_CHECK_EQ(client.world_config()->map, std::string("trosecko"));
}
KCD2S_TEST(world_config, rejects_unsafe_or_malformed_configuration) {
  WorldConfig c;
  auto good = encode_world_config(c);
  WorldConfig out;
  KCD2S_CHECK(decode_world_config(good, out));
  for (std::size_t i = 0; i < good.size(); ++i) {
    std::vector<std::uint8_t> prefix(good.begin(), good.begin() + i);
    KCD2S_CHECK(!decode_world_config(prefix, out));
  }
  c.map = "trosecko;quit";
  KCD2S_CHECK(encode_world_config(c).empty());
  c.map = "trosecko";
  c.quests = true;
  KCD2S_CHECK(encode_world_config(c).empty());
  c.quests = false;
  c.debug = false;
  KCD2S_CHECK(encode_world_config(c).empty());
}
KCD2S_TEST(world_config, carries_whether_the_map_is_revealed) {
  WorldConfig c;
  WorldConfig out;
  KCD2S_CHECK(decode_world_config(encode_world_config(c), out));
  KCD2S_CHECK(out.reveal_map);
  c.reveal_map = false;
  auto unrevealed = encode_world_config(c);
  KCD2S_CHECK(decode_world_config(unrevealed, out));
  KCD2S_CHECK(!out.reveal_map);
  unrevealed[5] = 8;
  KCD2S_CHECK(!decode_world_config(unrevealed, out));
}
KCD2S_TEST(world_config, carries_whether_the_level_people_live) {
  WorldConfig c;
  WorldConfig out;
  KCD2S_CHECK(decode_world_config(encode_world_config(c), out));
  KCD2S_CHECK(!out.level_people);
  c.level_people = true;
  c.reveal_map = false;
  KCD2S_CHECK(decode_world_config(encode_world_config(c), out));
  KCD2S_CHECK(out.level_people);
  KCD2S_CHECK(!out.reveal_map);
}
KCD2S_TEST(world_config, carries_whether_horses_are_kept_slow_in_towns) {
  WorldConfig c;
  WorldConfig out;
  KCD2S_CHECK(decode_world_config(encode_world_config(c), out));
  KCD2S_CHECK(out.horse_town_limit);
  c.horse_town_limit = false;
  c.level_people = true;
  const auto encoded = encode_world_config(c);
  KCD2S_CHECK(encoded[5] == (kWorldDebug | kWorldLevelPeople | kWorldNoHorseTownLimit));
  KCD2S_CHECK(decode_world_config(encoded, out));
  KCD2S_CHECK(!out.horse_town_limit);
  KCD2S_CHECK(out.level_people);
  KCD2S_CHECK(out.reveal_map);
}
KCD2S_TEST(world_config, carries_the_blocked_scripts_after_the_map) {
  WorldConfig c;
  WorldConfig out;
  // None: laid out as before, without the flag.
  const auto plain = encode_world_config(c);
  KCD2S_CHECK((plain[5] & kWorldBlockedScripts) == 0);
  KCD2S_CHECK(plain.size() == 7 + c.map.size());
  KCD2S_CHECK(decode_world_config(plain, out));
  KCD2S_CHECK(out.blocked_scripts.empty());

  c.map = "kutnohorsko";
  c.blocked_scripts = {"kutnohorsko::tarasMura", "kutnohorsko::eventPlaces::ksta_tarasMura1"};
  const auto encoded = encode_world_config(c);
  KCD2S_CHECK((encoded[5] & kWorldBlockedScripts) != 0);
  KCD2S_CHECK(decode_world_config(encoded, out));
  KCD2S_CHECK(out.map == "kutnohorsko");
  KCD2S_CHECK(out.blocked_scripts == c.blocked_scripts);

  // Cut short, or with bytes left over, it is refused.
  auto shorter = encoded;
  shorter.pop_back();
  KCD2S_CHECK(!decode_world_config(shorter, out));
  auto longer = encoded;
  longer.push_back('x');
  KCD2S_CHECK(!decode_world_config(longer, out));
  // The flag with no list after the map is refused too.
  auto empty_list = plain;
  empty_list[5] |= kWorldBlockedScripts;
  KCD2S_CHECK(!decode_world_config(empty_list, out));
}
KCD2S_TEST(world_config, a_blocked_script_is_a_module_path) {
  WorldConfig c;
  c.blocked_scripts = {"kutnohorsko::tarasMura"};
  KCD2S_CHECK(valid_world_config(c));
  c.blocked_scripts = {"../Quests"};
  KCD2S_CHECK(!valid_world_config(c));
  KCD2S_CHECK(encode_world_config(c).empty());
  c.blocked_scripts = {""};
  KCD2S_CHECK(!valid_world_config(c));
  c.blocked_scripts = {std::string(kLongestScriptPath + 1, 'a')};
  KCD2S_CHECK(!valid_world_config(c));
  c.blocked_scripts.assign(kMostBlockedScripts + 1, "a");
  KCD2S_CHECK(!valid_world_config(c));
}
