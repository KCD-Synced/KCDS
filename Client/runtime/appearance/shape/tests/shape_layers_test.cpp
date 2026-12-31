#include "../shape_layers.hpp"

#include <memory>
#include <string>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance::shape;

namespace {

const auto file = std::make_shared<const ShapeFile>();
const std::string coat = "objects/characters/humans/male/clothing/coat01/coat01_m_torso.skin";

}  // namespace

KCD2S_TEST(shape_layers, a_layer_is_for_the_models_it_names) {
  const Layer all{"objects/kcds/a/body.json", file, {}};
  const Layer one{"objects/kcds/a/coat.json", file, {"coat01_m_torso.skin"}};
  KCD2S_CHECK(is_for(all, coat) && is_for(one, coat));
  KCD2S_CHECK(is_for(one, "Objects\\kcds_female_Coat01_m_torso.skin"));
  KCD2S_CHECK(!is_for(one, "objects/coat02_m_torso.skin"));
  KCD2S_CHECK(layers_for({all, one}, coat).size() == 2);
  KCD2S_CHECK(layers_for({one}, "objects/hair.skin").empty());
}

KCD2S_TEST(shape_layers, the_last_layer_that_fits_a_model_places_it) {
  auto first = std::make_shared<ShapeFile>();
  first->fitted["coat01_m_torso.skin"] = {1.0f, 2.0f, 3.0f};
  auto second = std::make_shared<ShapeFile>();
  second->fitted["coat01_m_torso.skin"] = {4.0f, 5.0f, 6.0f};
  const Layer one{"objects/kcds/a/one.json", first, {}};
  const Layer two{"objects/kcds/a/two.json", second, {}};
  const Layer other{"objects/kcds/a/two.json", second, {"coat02_m_torso.skin"}};
  KCD2S_CHECK(fitted_places({one, two, other}, coat) == &second->fitted["coat01_m_torso.skin"]);
  KCD2S_CHECK(fitted_places({one, other}, coat) == &first->fitted["coat01_m_torso.skin"]);
  KCD2S_CHECK(!fitted_places({one}, "objects/hair.skin"));
  // Two layers that fit it differ by their order, and one that leaves fits nothing.
  KCD2S_CHECK(layers_id({one, two}, coat) != layers_id({two, one}, coat));
  KCD2S_CHECK(layers_for({one, two, one}, coat).back().path == one.path);
  Layer gone = two;
  gone.leaves = true;
  KCD2S_CHECK(fitted_places({one, gone}, coat) == &first->fitted["coat01_m_torso.skin"]);
}

KCD2S_TEST(shape_layers, layers_that_are_alike_are_one) {
  const Layer one{"objects/kcds/a/coat.json", file, {"a.skin", "b.skin"}};
  const Layer other{"objects/kcds/a/coat.json", file, {"b.skin", "a.skin"}};
  const Layer body{"objects/kcds/a/coat.json", file, {}};
  KCD2S_CHECK(shape_name(one, "wide") == shape_name(other, "wide"));
  KCD2S_CHECK(shape_name(one, "wide") != shape_name(body, "wide"));
  KCD2S_CHECK(is_shape_name(shape_name(one, "wide")) && !is_shape_name("#kcds_cut_1"));
  KCD2S_CHECK(layers_for({one, other, body}, "objects/a.skin").size() == 2);
  KCD2S_CHECK(layers_id({one, body}, "hair.skin") == layers_id({body, other}, "hair.skin"));
  // Nor does one that only tells how joints swing.
  auto swings = std::make_shared<ShapeFile>();
  swings->parts.emplace_back();
  KCD2S_CHECK(layers_for({{"objects/kcds/a/loose.json", swings, {}}}, coat).empty());
  swings->parts[0].reshapes = true;
  KCD2S_CHECK(layers_for({{"objects/kcds/a/loose.json", swings, {}}}, coat).size() == 1);
  // A file that could not be read reshapes nothing.
  KCD2S_CHECK(layers_for({{"objects/kcds/a/none.json", nullptr, {}}}, coat).empty());
}

KCD2S_TEST(shape_layers, a_skin_is_made_anew_only_for_what_it_lacks) {
  auto places = std::make_shared<ShapeFile>();
  places->fitted["coat01_m_torso.skin"] = {1.0f, 2.0f, 3.0f};
  const Layer body{"objects/kcds/a/body.json", file, {}};
  const Layer coat_only{"objects/kcds/a/coat.json", file, {"coat01_m_torso.skin"}};
  const Layer fits{"objects/kcds/a/fits.json", places, {}};
  KCD2S_CHECK(has_shapes({body, coat_only}, {coat_only, body}, coat));
  // A layer that is taken away leaves its shapes behind, without a weight.
  KCD2S_CHECK(has_shapes({body, coat_only}, {body}, coat));
  KCD2S_CHECK(!has_shapes({body}, {body, coat_only}, coat));
  KCD2S_CHECK(has_shapes({body}, {body, coat_only}, "objects/hair.skin"));
  // One that places the vertices does not.
  KCD2S_CHECK(!has_shapes({body, fits}, {body}, coat));
  KCD2S_CHECK(!has_shapes({body}, {body, fits}, coat));
}
