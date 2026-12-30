// MenuSession: the page protocol of the in-game server browser over a fake master.
#include "kcd2s/platform/menu_session.hpp"

#include <optional>
#include <string>
#include <vector>

#include "kcd2s/platform/master_client.hpp"
#include "kcd2s/platform/server_browser.hpp"
#include "kcd2s/testkit.hpp"

using kcd2s::platform::FrontendMenu;
using kcd2s::platform::JoinFailure;
using kcd2s::platform::JoinStep;
using kcd2s::platform::MasterClient;
using kcd2s::platform::MenuSession;
using kcd2s::platform::QueueField;

namespace {

const char* kServers = R"([
  {"id":"kit","name":"Kit & Co","address":"127.0.0.1:7796","gamemode":"",
   "map":"trosecko","players":1,"maxPlayers":32,"version":"0.1.1","tags":[],"protocol":2,
   "lastSeen":"2026-10-13T00:00:00Z","image":"https://cdn.example.com/kit.jpg","queue":false,
   "description":"A kit server.","website":"https://kit.example.com"},
  {"id":"old","name":"Old","address":"old.example:7777","gamemode":"","map":"trosecko",
   "players":0,"maxPlayers":8,"version":"0.1.0","tags":[],"protocol":1,
   "lastSeen":"2026-10-13T00:00:00Z"},
  {"id":"next","name":"Next","address":"next.example:7777","gamemode":"","map":"trosecko",
   "players":0,"maxPlayers":8,"version":"0.1.2","tags":[],"protocol":2,
   "lastSeen":"2026-10-13T00:00:00Z"}
])";

MasterClient make_master(bool* reachable, int* requests = nullptr) {
  MasterClient::HttpGet get = [reachable,
                               requests](const std::string& url) -> std::optional<std::string> {
    if (requests)
      ++*requests;
    if (!*reachable || url != "https://master.test/servers")
      return std::nullopt;
    return std::string(kServers);
  };
  return MasterClient("https://master.test", std::move(get), nullptr);
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

MenuSession ready_session(bool* reachable) {
  MenuSession session(make_master(reachable), 2, "0.1.1", "1.5.6");
  session.handle_page_message(R"({"type":"ready"})");
  return session;
}

}  // namespace

KCD2S_TEST(menu_session, ready_sends_self_then_live_list) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1", "1.5.6");
  auto out = session.handle_page_message(R"({"type":"ready"})");
  KCD2S_CHECK_EQ(out.size(), std::size_t{2});
  if (out.size() != 2)
    return;
  KCD2S_CHECK_EQ(
      out[0],
      std::string(R"({"type":"self","protocol":2,"version":"0.1.1","gameVersion":"1.5.6"})"));
  KCD2S_CHECK(contains(out[1], R"("type":"servers")"));
  KCD2S_CHECK(contains(out[1], R"("name":"Kit & Co")"));
  KCD2S_CHECK(contains(out[1], R"("image":"https://cdn.example.com/kit.jpg")"));
  KCD2S_CHECK(contains(out[1], R"("queue":false)"));
  KCD2S_CHECK(!contains(out[1], R"("error")"));
  KCD2S_CHECK(session.state() == FrontendMenu::State::Browsing);
}

KCD2S_TEST(menu_session, unreachable_master_gives_empty_list_with_reason) {
  bool reachable = false;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  auto out = session.handle_page_message(R"({"type":"refresh"})");
  KCD2S_CHECK_EQ(out.size(), std::size_t{1});
  if (out.empty())
    return;
  KCD2S_CHECK(contains(out[0], R"("servers":[])"));
  KCD2S_CHECK(contains(out[0], R"("error":"could not reach the master server")"));
  KCD2S_CHECK(session.state() == FrontendMenu::State::Browsing);

  session.set_error_detail([] { return std::string("send failed (error 12029)"); });
  out = session.handle_page_message(R"({"type":"refresh"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], "master server: send failed (error 12029)"));

  reachable = true;
  out = session.handle_page_message(R"({"type":"refresh"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], "Kit & Co") && !contains(out[0], "error"));
}

KCD2S_TEST(menu_session, join_reports_steps_once_then_ingame) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  auto out = session.handle_page_message(R"({"type":"connect","id":"kit"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"connecting","server":{)"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("step":0)"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("players":1,"maxPlayers":32)"));
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("127.0.0.1:7796"));
  KCD2S_CHECK(!session.take_connect_target().has_value());
  KCD2S_CHECK(session.handle_page_message(R"({"type":"connect","id":"next"})").empty());

  out = session.join_progress(JoinStep::Resources);
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("step":3)"));
  out = session.resource_progress(3, 5, 19293798, 31037849);
  const std::string progress =
      R"("step":3,"progress":{"resourcesDone":3,"resourcesTotal":5,"bytesDone":19293798,)"
      R"("bytesTotal":31037849})";
  KCD2S_CHECK(!out.empty() && contains(out[0], progress));
  // Out-of-range counts are clamped, never passed through.
  out = session.resource_progress(9, 5, -4, 10);
  const std::string clamped =
      R"("progress":{"resourcesDone":5,"resourcesTotal":5,"bytesDone":0,"bytesTotal":10})";
  KCD2S_CHECK(!out.empty() && contains(out[0], clamped));
  out = session.joined();
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"ingame")"));
  KCD2S_CHECK(session.state() == FrontendMenu::State::InGame);
  KCD2S_CHECK(session.join_progress(JoinStep::World).empty());
  KCD2S_CHECK(session.resource_progress(1, 1, 1, 1).empty());  // only while connecting
}

KCD2S_TEST(menu_session, failures_carry_kind_reason_and_code) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  auto out = session.join_failed(JoinFailure::Full, JoinStep::Admission, "");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"failed")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"full","step":1)"));
  KCD2S_CHECK(!out.empty() &&
              contains(out[0], R"("code":"127.0.0.1:7796 · refused: server full")"));
  KCD2S_CHECK(session.state() == FrontendMenu::State::Browsing);

  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Rejected, JoinStep::Admission, "whitelist");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"rejected")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "playerConnecting · whitelist"));
  KCD2S_CHECK(!out.empty() && !contains(out[0], R"("message")"));  // no server reason given

  // The server's own reason travels as a JSON string: quotes escaped, control bytes removed,
  // markup left as text for the page to show verbatim.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Rejected, JoinStep::Admission, "",
                            "Whitelist only: \"apply\"\x01 <b>now</b>");
  const std::string escaped = R"("message":"Whitelist only: \"apply\" <b>now</b>")";
  KCD2S_CHECK(!out.empty() && contains(out[0], escaped));
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Rejected, JoinStep::Admission, "", std::string(600, 'a'));
  KCD2S_CHECK(!out.empty() && contains(out[0], std::string(512, 'a') + "\""));
  KCD2S_CHECK(!out.empty() && !contains(out[0], std::string(513, 'a')));

  // A server password: the page's password goes with the join, its own failure kind.
  session.handle_page_message(R"({"type":"direct","address":"127.0.0.1:7841","password":"pw"})");
  KCD2S_CHECK(session.join_password() == "pw");
  out = session.join_failed(JoinFailure::Password, JoinStep::Admission, "", "Wrong password.");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"password")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "refused: password"));
  session.handle_page_message(R"({"type":"direct","address":"127.0.0.1:7841"})");
  KCD2S_CHECK(session.join_password().empty());
  session.join_failed(JoinFailure::Timeout, JoinStep::Reaching, "");
  const std::string long_password(65, 'p');
  session.handle_page_message(R"({"type":"connect","id":"kit","password":")" + long_password +
                              R"("})");
  KCD2S_CHECK(session.join_password().empty());
  session.join_failed(JoinFailure::Timeout, JoinStep::Reaching, "");

  // A server asking for a verified Discord account: its own kind, and the
  // page's Verify Discord comes back once.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Discord, JoinStep::Requirements, "",
                            "This server asks for a verified Discord account.");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"discord","step":2)"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "refused: Discord not verified"));
  session.handle_page_message(R"({"type":"verifyDiscord"})");
  KCD2S_CHECK(session.take_verify_discord());
  KCD2S_CHECK(!session.take_verify_discord());
  // Quotes escaped and control bytes removed (a raw string is kept out of the check macro).
  const std::string discord_failed =
      R"({"type":"discord","state":"failed","message":"No \"answer\""})";
  KCD2S_CHECK(MenuSession::discord_message("failed", "No \"answer\"\x01") == discord_failed);

  // A copy that could not be proven an original one: its own kind and code.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Licence, JoinStep::Admission, "", "GOG is not supported");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"licence")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "licence not proven"));

  // A server on the Kingdom Come: Deliverance map without KCD1 on this PC: a missing level that
  // says what to install.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Kcd1Level, JoinStep::Resources, "level kcd1_rataje");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"level")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "Install Kingdom Come: Deliverance from Steam"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "missing Kingdom Come: Deliverance"));

  // A game build this release does not support: its own kind and code.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::GameVersion, JoinStep::Reaching, "");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"gameVersion")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "unsupported game version"));

  // A central ban: its own kind and code, the Master's words as the message.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Banned, JoinStep::Admission, "", "Reason: Cheating.");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"banned")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "refused: KCDS central ban"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("message":"Reason: Cheating.")"));

  // A banned/unauthorized host server: distinct hostBanned kind with player-reassuring copy.
  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::HostBanned, JoinStep::Admission, "",
                            "Server token revoked.");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"hostBanned")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], "Other servers are unaffected."));
  KCD2S_CHECK(!out.empty() && contains(out[0], "refused: server unauthorized or banned"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("message":"Server token revoked.")"));

  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  out = session.join_failed(JoinFailure::Timeout, JoinStep::Reaching, "");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"timeout","step":0)"));
  KCD2S_CHECK(session.join_failed(JoinFailure::Timeout, JoinStep::Reaching, "").empty());
}

KCD2S_TEST(menu_session, other_protocol_or_silent_other_version_asks_for_update) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  auto out = session.handle_page_message(R"({"type":"connect","id":"old"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"update")"));
  KCD2S_CHECK(!out.empty() &&
              contains(out[0], R"("yours":"0.1.1","required":"0.1.0","newer":false)"));
  KCD2S_CHECK(!session.take_connect_target().has_value());

  // Same protocol, newer version: the join is tried; a timeout then reads as an update.
  out = session.handle_page_message(R"({"type":"connect","id":"next"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"connecting")"));
  out = session.join_failed(JoinFailure::Timeout, JoinStep::Reaching, "");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"update")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("required":"0.1.2","newer":true)"));

  session.handle_page_message(R"({"type":"update"})");
  KCD2S_CHECK(session.take_update());
  KCD2S_CHECK(!session.take_update());
  KCD2S_CHECK(session.switch_version().empty());

  // A version older than the first one that runs under the KCDS loader: no switch is offered.
  KCD2S_CHECK(!out.empty() && !contains(out[0], "switchTo"));
  session.handle_page_message(R"({"type":"update","switch":true})");
  KCD2S_CHECK(session.switch_version().empty());
}

// A server of a version whose client runs under the KCDS loader: the update dialog offers to switch
// to it in place and join; an older one (1.1.4) only the plain update.
KCD2S_TEST(menu_session, switch_offered_from_the_first_switchable_version) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "1.2.0");
  session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  auto out = session.version_refused("1.1.4");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("required":"1.1.4","newer":false)"));
  KCD2S_CHECK(!out.empty() && !contains(out[0], "switchTo"));

  session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  out = session.version_refused("1.2.0");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("switchTo":"1.2.0")"));

  session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  out = session.version_refused("1.3.1");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("switchTo":"1.3.1")"));
  session.handle_page_message(R"({"type":"update","switch":true})");
  KCD2S_CHECK(session.take_update());
  KCD2S_CHECK_EQ(session.switch_version(), std::string("1.3.1"));
  KCD2S_CHECK_EQ(session.switch_join(), std::string("play.example.com:7777"));
  const auto shown = session.switching("1.3.1", "Getting KCDS 1.3.1", false);
  KCD2S_CHECK(!shown.empty() && contains(shown[0], R"("state":"switching")"));
  KCD2S_CHECK(!shown.empty() && contains(shown[0], R"("stage":"Getting KCDS 1.3.1")"));
}

// A direct join refused by a server of another version: the update message names the
// version the server gave, older or newer than ours.
KCD2S_TEST(menu_session, direct_join_refused_by_other_version_asks_for_update) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  auto out = session.version_refused("0.1.0");
  KCD2S_CHECK(!out.empty() &&
              contains(out[0], R"("yours":"0.1.1","required":"0.1.0","newer":false)"));
  KCD2S_CHECK(session.version_refused("0.1.0").empty());

  session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  out = session.version_refused("0.1.2");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("required":"0.1.2","newer":true)"));

  // A refusal whose text named no version still says another version is needed.
  session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  out = session.version_refused("");
  KCD2S_CHECK(!out.empty() && !contains(out[0], "switchTo"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"update")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("required":"another version")"));
}

KCD2S_TEST(menu_session, direct_connect_validates_address) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  auto out = session.handle_page_message(R"({"type":"direct","address":"not an address"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"address")"));
  KCD2S_CHECK(!session.take_connect_target().has_value());

  out = session.handle_page_message(R"({"type":"direct","address":"play.example.com:7777"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"connecting")"));
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("play.example.com:7777"));
}

// A join by the address of a listed server shows that server's card while connecting: its name,
// art and players, as a join from the list does. The join still dials the address given.
KCD2S_TEST(menu_session, direct_join_to_a_listed_address_shows_its_card) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  auto out = session.handle_page_message(R"({"type":"direct","address":"127.0.0.1:7796"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("name":"Kit & Co")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("image":"https://cdn.example.com/kit.jpg")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("address":"127.0.0.1:7796")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("maxPlayers":32)"));
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("127.0.0.1:7796"));
  session.handle_page_message(R"({"type":"cancel"})");

  // The host in another case is the same server.
  out = session.handle_page_message(R"({"type":"direct","address":"OLD.example:7777"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("name":"Old")"));
  session.handle_page_message(R"({"type":"cancel"})");

  // An address the list does not have: only the address, no art.
  out = session.handle_page_message(R"({"type":"direct","address":"127.0.0.1:7797"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("name":"127.0.0.1:7797")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("image":"")"));
}

// A host typed without a port, a DNS name or an IP, joins the default game port.
KCD2S_TEST(menu_session, direct_connect_without_port_uses_default_port) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  auto out = session.handle_page_message(R"({"type":"direct","address":" game.example.com "})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"connecting")"));
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("game.example.com:7777"));
  session.handle_page_message(R"({"type":"cancel"})");

  out = session.handle_page_message(R"({"type":"direct","address":"192.168.1.10"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"connecting")"));
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("192.168.1.10:7777"));
  session.handle_page_message(R"({"type":"cancel"})");

  // A port the player typed stays; a broken one is still refused.
  out = session.handle_page_message(R"({"type":"direct","address":"game.example.com:7800"})");
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("game.example.com:7800"));
  session.handle_page_message(R"({"type":"cancel"})");

  out = session.handle_page_message(R"({"type":"direct","address":"game.example.com:"})");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("kind":"address")"));
  KCD2S_CHECK(!session.take_connect_target().has_value());
}

// The gear opens the game's settings from the list, once per press, never during a join.
KCD2S_TEST(menu_session, settings_from_the_list_only) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  KCD2S_CHECK(session.handle_page_message(R"({"type":"settings"})").empty());
  KCD2S_CHECK(session.take_settings());
  KCD2S_CHECK(!session.take_settings());

  session.handle_page_message(R"({"type":"direct","address":"play.example.com"})");
  session.handle_page_message(R"({"type":"settings"})");
  KCD2S_CHECK(!session.take_settings());
}

// The logs button opens the logs folder from the list, once per press, never during a join.
KCD2S_TEST(menu_session, logs_folder_from_the_list_only) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  KCD2S_CHECK(session.handle_page_message(R"({"type":"logs"})").empty());
  KCD2S_CHECK(session.take_logs());
  KCD2S_CHECK(!session.take_logs());

  session.handle_page_message(R"({"type":"direct","address":"play.example.com"})");
  session.handle_page_message(R"({"type":"logs"})");
  KCD2S_CHECK(!session.take_logs());
}

// Open website opens the website the list gives the named server, never an address from the page,
// and the page gets each server's description and website.
KCD2S_TEST(menu_session, website_of_a_listed_server_only) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  const auto out = session.handle_page_message(R"({"type":"refresh"})");
  KCD2S_CHECK(!out.empty() && contains(out.back(), R"("description":"A kit server.")"));
  KCD2S_CHECK(!out.empty() && contains(out.back(), R"("website":"https://kit.example.com")"));
  session.handle_page_message(R"({"type":"website","id":"kit"})");
  KCD2S_CHECK_EQ(session.take_website(), std::string("https://kit.example.com"));
  KCD2S_CHECK(session.take_website().empty());
  // A server without a website, an unknown one, an address the page names: nothing opens.
  session.handle_page_message(R"({"type":"website","id":"old"})");
  session.handle_page_message(R"({"type":"website","id":"nobody"})");
  session.handle_page_message(R"({"type":"website","url":"https://evil.example.com"})");
  KCD2S_CHECK(session.take_website().empty());
  // The Discord button opens the KCDS Discord, whatever the page adds.
  session.handle_page_message(R"({"type":"discord","url":"https://evil.example.com"})");
  KCD2S_CHECK_EQ(session.take_website(), std::string(kcd2s::platform::kCommunityDiscord));
  KCD2S_CHECK(session.take_website().empty());
}

KCD2S_TEST(menu_session, cancel_and_quit) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  session.handle_page_message(R"({"type":"direct","address":"127.0.0.1:7796"})");
  KCD2S_CHECK(!session.take_cancel());
  session.handle_page_message(R"({"type":"cancel"})");
  KCD2S_CHECK(session.take_cancel());
  KCD2S_CHECK(!session.take_cancel());
  KCD2S_CHECK(session.state() == FrontendMenu::State::Browsing);
  session.handle_page_message(R"({"type":"quit"})");
  KCD2S_CHECK(session.take_quit());
}

KCD2S_TEST(menu_session, tools_on_the_list_only) {
  bool reachable = true;
  MenuSession session(make_master(&reachable), 2, "0.1.1");
  KCD2S_CHECK(session.take_tool() == MenuSession::Tool::None);
  session.handle_page_message(R"({"type":"tool","tool":"studio"})");
  KCD2S_CHECK(session.take_tool() == MenuSession::Tool::Studio);
  KCD2S_CHECK(session.take_tool() == MenuSession::Tool::None);
  session.handle_page_message(R"({"type":"tool","tool":"architect"})");
  KCD2S_CHECK(session.take_tool() == MenuSession::Tool::Architect);
  session.handle_page_message(R"({"type":"tool","tool":"editor"})");
  KCD2S_CHECK(session.take_tool() == MenuSession::Tool::None);
  // Not while a join is in progress.
  session.handle_page_message(R"({"type":"direct","address":"127.0.0.1:7796"})");
  session.handle_page_message(R"({"type":"tool","tool":"studio"})");
  KCD2S_CHECK(session.take_tool() == MenuSession::Tool::None);
}

KCD2S_TEST(menu_session, disconnect_and_queue_fields_are_plain_bounded_text) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  auto out = session.disconnected("The server stopped\nanswering");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("reason":"The server stoppedanswering")"));
  KCD2S_CHECK(contains(out[0], R"("cause":"lost")"));
  out = session.disconnected("You are banned from this server: Cheating.", "banned");
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("cause":"banned")"));

  std::vector<QueueField> fields = {
      {"Priority", "<b>VIP</b>"},
      {std::string(40, 'L'), std::string(120, 'v')},
      {"", ""},
      {"Third", "3"},
      {"Fourth", "dropped"},
  };
  out = session.queue_update(4, 161, fields);
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("state":"queue")"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("place":4,"waited":161)"));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"({"label":"Priority","value":"<b>VIP</b>"})"));
  const std::string long_label = std::string("\"label\":\"") + std::string(32, 'L') + "\"";
  const std::string long_value = std::string(96, 'v') + "\"}";
  KCD2S_CHECK(!out.empty() && contains(out[0], long_label));
  KCD2S_CHECK(!out.empty() && contains(out[0], long_value));
  KCD2S_CHECK(!out.empty() && contains(out[0], R"("label":"Third")"));
  KCD2S_CHECK(!out.empty() && !contains(out[0], "Fourth"));

  const auto utf8 =
      kcd2s::platform::sanitize_queue_fields({{"", std::string(95, 'x') + "\xC3\xA9"}});
  KCD2S_CHECK_EQ(utf8.size(), std::size_t{1});
  KCD2S_CHECK_EQ(utf8.empty() ? 0 : utf8[0].value.size(), std::size_t{95});
}

KCD2S_TEST(menu_session, malformed_messages_are_ignored) {
  bool reachable = true;
  int requests = 0;
  MenuSession session(make_master(&reachable, &requests), 2, "0.1.1");
  KCD2S_CHECK(session.handle_page_message("not json").empty());
  KCD2S_CHECK(session.handle_page_message("[1,2]").empty());
  KCD2S_CHECK(session.handle_page_message(R"({"type":7})").empty());
  KCD2S_CHECK(session.handle_page_message(R"({"type":"unknown"})").empty());
  KCD2S_CHECK(session.handle_page_message(std::string(5000, ' ') + "{}").empty());
  KCD2S_CHECK_EQ(requests, 0);
}

KCD2S_TEST(menu_session, server_list_round_trips_through_encoder) {
  auto parsed = kcd2s::platform::parse_server_list(kServers);
  KCD2S_CHECK(parsed.has_value());
  if (!parsed)
    return;
  auto again = kcd2s::platform::parse_server_list(kcd2s::platform::encode_server_list(*parsed));
  KCD2S_CHECK(again.has_value());
  if (!again)
    return;
  KCD2S_CHECK_EQ(again->size(), std::size_t{3});
  KCD2S_CHECK_EQ((*again)[0].name, std::string("Kit & Co"));
  KCD2S_CHECK_EQ((*again)[0].image, std::string("https://cdn.example.com/kit.jpg"));
  KCD2S_CHECK_EQ((*again)[2].version, std::string("0.1.2"));
}

// After a join the player can leave the world for the list, or leave and join the same server
// again; both are refused outside a world.
KCD2S_TEST(menu_session, leaving_a_world_returns_to_the_list_or_reconnects) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  KCD2S_CHECK(session.handle_page_message(R"({"type":"back"})").empty());
  KCD2S_CHECK(session.take_leave() == MenuSession::Leave::None);

  session.handle_page_message(R"({"type":"connect","id":"kit"})");
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("127.0.0.1:7796"));
  session.joined();
  KCD2S_CHECK(session.state() == FrontendMenu::State::InGame);

  session.handle_page_message(R"({"type":"reconnect"})");
  KCD2S_CHECK(session.take_leave() == MenuSession::Leave::Reconnect);
  KCD2S_CHECK(session.take_leave() == MenuSession::Leave::None);

  auto list = session.returned_to_list();
  KCD2S_CHECK(contains(list.front(), R"("state":"browsing")"));
  KCD2S_CHECK(session.state() == FrontendMenu::State::Browsing);
  auto again = session.reconnect();
  KCD2S_CHECK_EQ(again.size(), std::size_t{1});
  KCD2S_CHECK(contains(again[0], R"("state":"connecting")"));
  KCD2S_CHECK_EQ(session.take_connect_target().value_or(""), std::string("127.0.0.1:7796"));
}

// a kcds:// join link is joined once the page is first ready, by address or by the
// listed server's id, and only once.
KCD2S_TEST(menu_session, join_link_joins_when_the_page_is_ready) {
  bool reachable = true;
  MenuSession by_address(make_master(&reachable), 2, "0.1.1", "1.5.6");
  by_address.set_join_link("play.example.com:7777", "");
  auto out = by_address.handle_page_message(R"({"type":"ready"})");
  KCD2S_CHECK_EQ(out.size(), std::size_t{3});
  KCD2S_CHECK(!out.empty() && contains(out.back(), R"("state":"connecting")"));
  KCD2S_CHECK(!out.empty() && contains(out.back(), R"("address":"play.example.com:7777")"));
  KCD2S_CHECK(by_address.take_connect_target() ==
              std::optional<std::string>("play.example.com:7777"));
  by_address.join_failed(JoinFailure::Timeout, JoinStep::Reaching, "");
  // A second ready (the page reloaded) does not join again.
  out = by_address.handle_page_message(R"({"type":"ready"})");
  KCD2S_CHECK_EQ(out.size(), std::size_t{2});

  MenuSession by_id(make_master(&reachable), 2, "0.1.1", "1.5.6");
  by_id.set_join_link("", "kit");
  out = by_id.handle_page_message(R"({"type":"ready"})");
  KCD2S_CHECK(!out.empty() && contains(out.back(), R"("state":"connecting")"));
  KCD2S_CHECK(!out.empty() && contains(out.back(), R"("id":"kit")"));
  KCD2S_CHECK(by_id.take_connect_target() == std::optional<std::string>("127.0.0.1:7796"));
}

KCD2S_TEST(menu_session, favourites_by_address_are_asked_again_when_they_change_or_refresh) {
  bool reachable = true;
  MenuSession session = ready_session(&reachable);
  KCD2S_CHECK(session.favourite_addresses().empty());
  const auto before = session.address_generation();
  // Valid, once each, the default port added; junk left out.
  auto out = session.handle_page_message(
      R"({"type":"addresses","addresses":["clan.example.eu:27015","10.0.0.5"," clan.example.eu:27015",)"
      R"("bad host:1",7,"x:99999"]})");
  KCD2S_CHECK(out.empty());
  KCD2S_CHECK_EQ(session.favourite_addresses().size(), std::size_t{2});
  KCD2S_CHECK_EQ(session.favourite_addresses()[0], std::string("clan.example.eu:27015"));
  KCD2S_CHECK_EQ(session.favourite_addresses()[1], std::string("10.0.0.5:7777"));
  const auto asked = session.address_generation();
  KCD2S_CHECK(asked > before);
  // The same list again asks nothing; a refresh asks again.
  session.handle_page_message(
      R"({"type":"addresses","addresses":["clan.example.eu:27015","10.0.0.5:7777"]})");
  KCD2S_CHECK_EQ(session.address_generation(), asked);
  session.handle_page_message(R"({"type":"refresh"})");
  KCD2S_CHECK(session.address_generation() > asked);
}

KCD2S_TEST(menu_session, a_servers_own_card_is_read_as_plain_bounded_text) {
  MenuSession::AddressCard card;
  card.address = "clan.example.eu:27015";
  card.ping = 19;
  KCD2S_CHECK(MenuSession::read_address_card(
      R"({"name":"Sternberk \u0007Clan Nights","players":6,"maxPlayers":16,"version":"1.0.4",)"
      R"("protocol":3,"image":"http://plain.example/x.png","password":true,"level":"trosecko"})",
      card));
  KCD2S_CHECK(card.reached);
  KCD2S_CHECK_EQ(card.name, std::string("Sternberk Clan Nights"));
  KCD2S_CHECK_EQ(card.players, std::int64_t{6});
  KCD2S_CHECK_EQ(card.max_players, std::int64_t{16});
  KCD2S_CHECK_EQ(card.version, std::string("1.0.4"));
  KCD2S_CHECK(card.image.empty());  // only https art
  KCD2S_CHECK(card.password);
  const std::string message = MenuSession::address_servers_message({card});
  KCD2S_CHECK(contains(message, R"("type":"addressServers")"));
  KCD2S_CHECK(contains(message, R"("address":"clan.example.eu:27015","reached":true)"));
  KCD2S_CHECK(contains(message, R"("players":6,"maxPlayers":16,"ping":19)"));
  // Not a card: no name, not JSON.
  MenuSession::AddressCard other;
  KCD2S_CHECK(!MenuSession::read_address_card(R"({"players":3})", other));
  KCD2S_CHECK(!MenuSession::read_address_card("<html>", other));
  KCD2S_CHECK(!other.reached);
}
