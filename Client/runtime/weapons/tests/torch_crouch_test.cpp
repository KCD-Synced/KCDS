#include "../torch_crouch.hpp"

#include <cstdio>

namespace {

using kcds::runtime::weapons::free_left_hand_to_draw;
using kcds::runtime::weapons::is_crouch_action;
using kcds::runtime::weapons::is_interaction_action;
using kcds::runtime::weapons::is_torch_action;
using kcds::runtime::weapons::keep_torch_in_hand;
using kcds::runtime::weapons::left_hand_left_alone;
using kcds::runtime::weapons::takes_left_hand;
using kcds::runtime::weapons::TorchHolster;

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
  }
}

TorchHolster torch() {
  TorchHolster holster;
  holster.local_torch = true;
  return holster;
}

}  // namespace

int main() {
  expect(free_left_hand_to_draw(true, false, 1), "crouched, no torch: the left hand is given back");
  expect(free_left_hand_to_draw(true, false, 3), "both hands held: the left one is given back");
  expect(!free_left_hand_to_draw(true, true, 1), "a torch in the hand: nothing to free");
  expect(!free_left_hand_to_draw(false, false, 1), "standing: the game draws by itself");
  expect(!free_left_hand_to_draw(true, false, 0), "the left hand is free already");
  expect(!free_left_hand_to_draw(true, false, 2), "only the right hand is held");
  expect(!free_left_hand_to_draw(true, false, -1), "no usage seen yet");
  {
    TorchHolster crouching = torch();
    crouching.since_crouch_key = 0.0;
    expect(keep_torch_in_hand(crouching), "the crouch key's frame keeps the torch");
    crouching.since_crouch_key = 0.3;
    expect(keep_torch_in_hand(crouching), "before the stance shows it is kept");
    TorchHolster crouched = torch();
    crouched.crouched = true;
    expect(keep_torch_in_hand(crouched), "crouched without a key: kept");
  }
  {
    TorchHolster standing = torch();
    expect(!keep_torch_in_hand(standing), "standing: the game's own hands");
    standing.since_crouch_key = 5.0;
    expect(!keep_torch_in_hand(standing), "a crouch key long ago is no crouch");
  }
  {
    TorchHolster key = torch();
    key.crouched = true;
    key.since_torch_key = 0.1;
    expect(!keep_torch_in_hand(key), "the torch key puts it away while crouched");
    key.since_torch_key = 2.0;
    expect(keep_torch_in_hand(key), "a torch key long ago does not");
  }
  {
    TorchHolster interaction = torch();
    interaction.crouched = true;
    interaction.since_interaction = 1.0;
    expect(!keep_torch_in_hand(interaction), "an interaction while crouched puts it away");
    interaction.since_interaction = 10.0;
    expect(keep_torch_in_hand(interaction), "an old interaction does not");
  }
  {
    TorchHolster other;
    other.crouched = true;
    other.since_crouch_key = 0.0;
    expect(!keep_torch_in_hand(other), "another item or player: the game's own hands");
  }
  expect(is_crouch_action("toggle_crouch") && is_crouch_action("movedown"), "the C key's actions");
  expect(is_crouch_action("crouch") && is_crouch_action("xi_crouch"), "crouch keys");
  expect(!is_interaction_action("toggle_crouch") && !is_interaction_action("movedown"),
         "crouching with C is no interaction");
  expect(is_torch_action("toggle_torch") && !is_torch_action("crouch"), "torch keys");
  expect(is_interaction_action("use"), "use is an interaction");
  expect(!is_interaction_action("moveforward"), "moving is no interaction");
  expect(!is_interaction_action("crouch"), "crouching is no interaction");
  expect(!is_interaction_action("toggle_torch"), "the torch key is no interaction");
  expect(!is_interaction_action(nullptr) && !is_interaction_action(""), "no action");
  expect(takes_left_hand(1) && takes_left_hand(3), "usages that take the left hand");
  expect(!takes_left_hand(0) && !takes_left_hand(2), "usages that leave it");
  expect(left_hand_left_alone(1) == 0, "left only: both free");
  expect(left_hand_left_alone(3) == 2, "both: the right only");
  expect(left_hand_left_alone(0) == 0 && left_hand_left_alone(2) == 2, "others unchanged");
  if (failures == 0) {
    std::printf("torch_crouch: all checks passed\n");
  }
  return failures == 0 ? 0 : 1;
}
