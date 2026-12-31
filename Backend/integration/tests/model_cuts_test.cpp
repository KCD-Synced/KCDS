#include "kcd2s/integration/model_cuts.hpp"

#include <cmath>
#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace integration = kcd2s::integration;

// The field Backend/scripting/runtimes/js/model_cuts.test.cjs makes.
constexpr const char* kField =
    "1|coat01_torso.skin|0|3000|60|0,150,1200|-10000,0,0|0,0,10000|-1000,0 0,55 1000,0;"
    "3|coat01_torso.skin|1|0|60|0,150,1200|-10000,0,0|0,0,10000|0,0 500,0 0,500";

namespace {

// A field in which no cut waits.
bool read_cuts(const std::string& field, std::vector<integration::ModelCut>& cuts) {
  return integration::parse_model_cuts(field, "", cuts);
}

}  // namespace

KCD2S_TEST(model_cuts, a_field_is_read) {
  std::vector<integration::ModelCut> cuts;
  KCD2S_CHECK(read_cuts(kField, cuts));
  KCD2S_CHECK(cuts.size() == 2);
  KCD2S_CHECK(cuts[0].id == 1 && cuts[1].id == 3);
  KCD2S_CHECK(cuts[0].model == "coat01_torso.skin");
  KCD2S_CHECK(!cuts[0].closed && cuts[1].closed);
  KCD2S_CHECK(std::fabs(cuts[0].duration - 3.0f) < 1e-6f);
  KCD2S_CHECK(std::fabs(cuts[0].depth - 0.06f) < 1e-6f);
  KCD2S_CHECK(std::fabs(cuts[0].origin[2] - 1.2f) < 1e-6f);
  KCD2S_CHECK(cuts[0].points.size() == 3);
  KCD2S_CHECK(std::fabs(cuts[0].points[1][1] - 0.0055f) < 1e-6f);
  KCD2S_CHECK(read_cuts("", cuts));
  KCD2S_CHECK(cuts.empty());
}

KCD2S_TEST(model_cuts, an_open_line_says_what_falls) {
  using integration::CutFalls;
  const auto read = [](const char* side) {
    std::vector<integration::ModelCut> cuts;
    const bool known = read_cuts(
        std::string("1|a.skin|") + side + "|0|60|0,0,0|10000,0,0|0,0,10000|0,0 10,0 10,10", cuts);
    return known ? cuts.at(0) : integration::ModelCut{};
  };
  KCD2S_CHECK(read("0").falls == CutFalls::Right && read("2").falls == CutFalls::Left);
  KCD2S_CHECK(read("3").falls == CutFalls::Smaller && !read("3").closed && read("1").closed);
  KCD2S_CHECK(read("4").id == 0);
}

KCD2S_TEST(model_cuts, a_look_changes_only_what_it_names) {
  const std::string cut = "1|a.skin|0|3000|60|0,0,0|10000,0,0|0,0,10000|0,0 10,0";
  std::vector<integration::ModelCut> cuts;
  KCD2S_CHECK(read_cuts(cut + "|gape=300,lag=1200,weight=4000,stays=300000", cuts));
  const integration::CutLook look = cuts.at(0).look;
  KCD2S_CHECK(std::fabs(look.gape - 0.03f) < 1e-6f && std::fabs(look.lag - 0.12f) < 1e-6f);
  KCD2S_CHECK(std::fabs(look.weight - 0.4f) < 1e-6f && std::fabs(look.stays - 30.0f) < 1e-4f);
  KCD2S_CHECK(look.softness == integration::CutLook{}.softness);
  for (const char* bad : {"|", "|gape", "|gape=", "|gape=3000", "|soft=0", "|size=1", "|gape=1|"}) {
    KCD2S_CHECK(!read_cuts(cut + bad, cuts));
  }
}

KCD2S_TEST(model_cuts, a_piece_is_held_or_gone) {
  const std::string cut = "1|a.skin|0|3000|60|0,0,0|10000,0,0|0,0,10000|0,0 10,0";
  std::vector<integration::ModelCut> cuts;
  KCD2S_CHECK(read_cuts(cut, cuts));
  KCD2S_CHECK(!cuts[0].fate.gone && cuts[0].fate.holder == 0);
  KCD2S_CHECK(read_cuts(cut + "||7,1", cuts));
  KCD2S_CHECK(cuts[0].fate.holder == 7 && cuts[0].fate.left && !cuts[0].fate.gone);
  KCD2S_CHECK(read_cuts(cut + "|gape=300|gone", cuts));
  KCD2S_CHECK(cuts[0].fate.gone && std::fabs(cuts[0].look.gape - 0.03f) < 1e-6f);
  for (const char* bad : {"||", "||7", "||0,0", "||7,2", "||7,1,1", "||gone,1", "||gone|"}) {
    KCD2S_CHECK(!read_cuts(cut + bad, cuts));
  }
}

KCD2S_TEST(model_cuts, a_cut_can_wait_on_its_way) {
  std::vector<integration::ModelCut> cuts;
  const auto entry = [](const std::string& start) {
    return start + "|60|0,0,0|10000,0,0|0,0,10000|0,0 3000,0";
  };
  const std::string field =
      entry("1|a.skin|0|") + ";" + entry("2|b.skin|0|4000") + ";" + entry("5|c.skin|0|");
  KCD2S_CHECK(integration::parse_model_cuts(field, "1,5000,1000;5,0,20", cuts));
  KCD2S_CHECK(std::fabs(cuts[0].duration - 5.0f) < 1e-6f);
  KCD2S_CHECK(std::fabs(cuts[0].reach - 0.1f) < 1e-6f);
  KCD2S_CHECK(std::fabs(cuts[1].duration - 4.0f) < 1e-6f && cuts[1].reach < 0.0f);
  KCD2S_CHECK(cuts[2].duration == 0.0f && std::fabs(cuts[2].reach - 0.002f) < 1e-6f);
  for (const char* bad : {"", "1,5000,1000", "1,5000,1000;5,0,", "1,5000;5,0,20", "2,1,1;5,0,20",
                          "5,0,20;1,5000,1000", "1,5000,1000;5,0,20;6,0,20", "1,5000,1000;5,0,20;",
                          "1,5000,1000;5,0,10000001"}) {
    KCD2S_CHECK(!integration::parse_model_cuts(field, bad, cuts));
    KCD2S_CHECK(cuts.empty());
  }
  KCD2S_CHECK(!integration::parse_model_cuts("", "1,5000,1000", cuts));
  // Its line may still be one place.
  const std::string start = "|60|0,0,0|10000,0,0|0,0,10000|50,0 50,0";
  KCD2S_CHECK(integration::parse_model_cuts("1|a.skin|0|" + start, "1,0,0", cuts));
  KCD2S_CHECK(!integration::parse_model_cuts("1|a.skin|0|3000" + start, "", cuts));
}

KCD2S_TEST(model_cuts, bad_fields) {
  std::vector<integration::ModelCut> cuts;
  const std::string tail = "|0|3000|60|0,0,0|10000,0,0|0,0,10000|0,0 10,0";
  KCD2S_CHECK(read_cuts("1|a.skin" + tail, cuts));
  for (const std::string& field : {
           std::string("|"),
           "0|a.skin" + tail,
           "1|../a.skin" + tail,
           "1|a.cgf" + tail,
           "1|.skin" + tail,
           "2|a.skin" + tail + ";2|a.skin" + tail,
           "1|a.skin" + tail + " ",
           std::string("1|a.skin|0|3000|60|0,0,0|10000,0,0|10000,0,0|0,0 10,0"),
           std::string("1|a.skin|0|3000|60|0,0,9000|10000,0,0|0,0,10000|0,0 10,0"),
           std::string("1|a.skin|1|3000|60|0,0,0|10000,0,0|0,0,10000|0,0 10,0"),
           std::string("1|a.skin|0|3000|0|0,0,0|10000,0,0|0,0,10000|0,0 10,0"),
           std::string(integration::kMaxModelCutsField + 1, 'a'),
       }) {
    KCD2S_CHECK(!read_cuts(field, cuts));
    KCD2S_CHECK(cuts.empty());
  }
}
