#include "kcd2s/integration/model_shapes.hpp"

#include <cmath>
#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace integration = kcd2s::integration;

// The fields Backend/scripting/runtimes/js/model_shapes.test.cjs makes.
KCD2S_TEST(model_shapes, a_field_is_read) {
  integration::ModelShapes shapes;
  const std::vector<integration::ShapeLayer>& layers = shapes.layers;
  KCD2S_CHECK(integration::parse_model_shapes_field(
      "100;body|4000|objects/kcds/bodies/smith.json||arms=750;"
      "coat|2000|objects/kcds/bodies/coat.json|coat01_m_torso.skin,coat01_m_arms.skin|wide=1000",
      shapes));
  KCD2S_CHECK(std::fabs(shapes.longest - 0.1f) < 1e-6f);
  KCD2S_CHECK_EQ(layers.size(), std::size_t(2));
  if (layers.size() != 2) {
    return;
  }
  KCD2S_CHECK(layers[0].name == "body" && layers[0].models.empty());
  KCD2S_CHECK(std::fabs(layers[0].duration - 4.0f) < 1e-6f);
  KCD2S_CHECK(layers[0].file == "objects/kcds/bodies/smith.json");
  KCD2S_CHECK(layers[0].parts.size() == 1 && layers[0].parts[0].name == "arms" &&
              std::fabs(layers[0].parts[0].amount - 0.75f) < 1e-6f);
  KCD2S_CHECK(layers[1].models.size() == 2 && layers[1].models[1] == "coat01_m_arms.skin");
  KCD2S_CHECK(integration::parse_model_shapes_field("", shapes));
  KCD2S_CHECK(layers.empty());
}

KCD2S_TEST(model_shapes, fields_no_server_writes_are_refused) {
  integration::ModelShapes shapes;
  const std::string file = "objects/kcds/a/b.json";
  const std::string layer = "a|1|" + file + "|";
  KCD2S_CHECK(integration::parse_model_shapes_field("500;" + layer, shapes));
  for (const std::string& field : {std::string("a"),
                                   "A|1|" + file + "|",
                                   "a|60001|" + file + "|",
                                   "a|-1|" + file + "|",
                                   std::string("a|1||"),
                                   std::string("a|1|objects/kcds/../b.json|"),
                                   std::string("a|1|objects/characters/b.json|"),
                                   std::string("a|1|objects/kcds/b.json|"),
                                   std::string("a|1|objects/kcds/a/.json|"),
                                   std::string("a|1|objects/kcds/a//b.json|"),
                                   std::string("a|1|objects/kcds/a/./b.json|"),
                                   "a|1|" + file,
                                   layer + "x.cgf",
                                   layer + "a/x.skin",
                                   layer + "|p",
                                   layer + "|p=1001",
                                   layer + "|p=1|p=2",
                                   layer + "|P=1",
                                   layer + ";",
                                   layer + ";" + layer}) {
    KCD2S_CHECK(!integration::parse_model_shapes_field("100;" + field, shapes));
  }
  // How long a bone may get is missing, no number, too much, or stands alone.
  for (const std::string& field : {layer, "x;" + layer, "-1;" + layer, "501;" + layer,
                                   std::string("100"), std::string("100;")}) {
    KCD2S_CHECK(!integration::parse_model_shapes_field(field, shapes));
  }
}
