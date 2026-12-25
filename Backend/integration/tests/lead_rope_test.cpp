#include "kcd2s/integration/lead_rope.hpp"

#include "kcd2s/testkit.hpp"

namespace integration = kcd2s::integration;

KCD2S_TEST(lead_rope, field_round_trip) {
  integration::LeadRope rope;
  rope.target = 12;
  rope.from = "RightHand";
  rope.to = "Bip01 Pelvis";
  rope.length = 2.5f;
  KCD2S_CHECK(integration::lead_rope_field(rope) == "12|RightHand|Bip01 Pelvis|2.50");
  const auto back = integration::lead_rope_of("12|RightHand|Bip01 Pelvis|2.50");
  KCD2S_CHECK(back.has_value());
  KCD2S_CHECK(back->target == 12);
  KCD2S_CHECK(back->from == "RightHand");
  KCD2S_CHECK(back->to == "Bip01 Pelvis");
  KCD2S_CHECK(back->length > 2.49f && back->length < 2.51f);
}

KCD2S_TEST(lead_rope, none_and_bad_fields) {
  KCD2S_CHECK(!integration::lead_rope_of("").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12|RightHand|Hips").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12|RightHand|Hips|2.5|x").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("0|RightHand|Hips|2.5").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("x|RightHand|Hips|2.5").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("4294967296|RightHand|Hips|2.5").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12||Hips|2.5").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12|RightHand|Hips|0.1").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12|RightHand|Hips|25").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12|RightHand|Hips|long").has_value());
  KCD2S_CHECK(!integration::lead_rope_of("12|" + std::string(49, 'a') + "|Hips|2").has_value());
}

KCD2S_TEST(lead_rope, tether_round_trip) {
  integration::Tether tether;
  tether.at = "Jaw";
  tether.x = 512.4f;
  tether.y = -88.1f;
  tether.z = 34.25f;
  tether.length = 2.0f;
  KCD2S_CHECK(integration::tether_field(tether) == "Jaw|512.40|-88.10|34.25|2.00");
  const auto back = integration::tether_of("Jaw|512.40|-88.10|34.25|2.00");
  KCD2S_CHECK(back.has_value());
  if (back) {
    KCD2S_CHECK(back->at == "Jaw");
    KCD2S_CHECK(back->y < -88.0f && back->y > -88.2f);
    KCD2S_CHECK(back->length == 2.0f);
  }
  const auto head = integration::tether_of("|1|2|3|1.5");
  KCD2S_CHECK(head.has_value() && head->at.empty());
  KCD2S_CHECK(!integration::tether_of("").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|2|3").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|2|3|2|4").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|x|3|2").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1||3|2").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|2|3|0.1").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|2|3|25").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|2|inf|2").has_value());
  KCD2S_CHECK(!integration::tether_of("Jaw|1|2|200000|2").has_value());
  KCD2S_CHECK(!integration::tether_of(std::string(49, 'a') + "|1|2|3|2").has_value());
}
