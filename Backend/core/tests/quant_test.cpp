#include "kcd2s/core/quant.hpp"

#include <cmath>
#include <limits>
#include <random>
#include <vector>

#include "kcd2s/core/bits.hpp"
#include "kcd2s/testkit.hpp"

using namespace kcd2s::core;

KCD2S_TEST(quant, float_roundtrip_within_error_bound) {
  const float min = -40.0f, max = 40.0f;
  const int bits = 16;
  const float bound = float_quant_max_error(min, max, bits);
  std::mt19937 rng(1);
  std::uniform_real_distribution<float> d(min, max);
  for (int i = 0; i < 2000; ++i) {
    const float v = d(rng);
    BitWriter w;
    write_float_quant(w, v, min, max, bits);
    BitReader r(w.bytes());
    const float back = read_float_quant(r, min, max, bits);
    KCD2S_CHECK(std::fabs(back - v) <= bound + 1e-4f);
  }
}

KCD2S_TEST(quant, float_endpoints_exact_ish) {
  const float min = 0.0f, max = 1.0f;
  const int bits = 10;
  BitWriter w;
  write_float_quant(w, min, min, max, bits);
  write_float_quant(w, max, min, max, bits);
  BitReader r(w.bytes());
  KCD2S_CHECK(std::fabs(read_float_quant(r, min, max, bits) - min) < 1e-3f);
  KCD2S_CHECK(std::fabs(read_float_quant(r, min, max, bits) - max) < 1e-3f);
}

KCD2S_TEST(quant, float_clamps_out_of_range) {
  const float min = 0.0f, max = 1.0f;
  const int bits = 8;
  BitWriter w;
  write_float_quant(w, 5.0f, min, max, bits);   // above
  write_float_quant(w, -5.0f, min, max, bits);  // below
  BitReader r(w.bytes());
  KCD2S_CHECK(read_float_quant(r, min, max, bits) <= max + 1e-3f);
  KCD2S_CHECK(read_float_quant(r, min, max, bits) >= min - 1e-3f);
}

static Quat normalize(Quat q) {
  const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return Quat{q.x / n, q.y / n, q.z / n, q.w / n};
}
static float adot(const Quat& a, const Quat& b) {
  return std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
}

KCD2S_TEST(quant, unit_quat_roundtrip_preserves_rotation) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> d(-1.0f, 1.0f);
  const int qbits = 12;
  for (int i = 0; i < 2000; ++i) {
    Quat q = normalize(Quat{d(rng), d(rng), d(rng), d(rng)});
    BitWriter w;
    write_unit_quat(w, q, qbits);
    BitReader r(w.bytes());
    const Quat back = read_unit_quat(r, qbits);
    // q and back represent the same rotation iff |dot| ~ 1.
    KCD2S_CHECK(adot(q, back) > 0.999f);
    // result stays ~unit length
    const float len =
        std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z + back.w * back.w);
    KCD2S_CHECK(std::fabs(len - 1.0f) < 1e-2f);
  }
}

KCD2S_TEST(quant, unit_quat_identity) {
  BitWriter w;
  write_unit_quat(w, Quat{0, 0, 0, 1}, 10);
  BitReader r(w.bytes());
  const Quat back = read_unit_quat(r, 10);
  KCD2S_CHECK(adot(Quat{0, 0, 0, 1}, back) > 0.999f);
}

static bool same_float_wire_bits(float a, float b, float min, float max, int bits) {
  BitWriter wa;
  BitWriter wb;
  write_float_quant(wa, a, min, max, bits);
  write_float_quant(wb, b, min, max, bits);
  return wa.bit_count() == wb.bit_count() && wa.bytes() == wb.bytes();
}

static bool same_quat_wire_bits(const Quat& a, const Quat& b, int qbits) {
  BitWriter wa;
  BitWriter wb;
  write_unit_quat(wa, a, qbits);
  write_unit_quat(wb, b, qbits);
  return wa.bit_count() == wb.bit_count() && wa.bytes() == wb.bytes();
}

KCD2S_TEST(quant, same_quantized_float_matches_wire_bits_edge_cases) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float pos_inf = std::numeric_limits<float>::infinity();
  const float neg_inf = -std::numeric_limits<float>::infinity();
  const float min = -10.0f;
  const float max = 10.0f;
  const std::vector<float> samples{
      min,
      max,
      0.0f,
      -0.0f,
      nan,
      -nan,
      pos_inf,
      neg_inf,
      -1000.0f,
      1000.0f,
      min - 1e-4f,
      min + 1e-4f,
      max - 1e-4f,
      max + 1e-4f,
      0.0f + (max - min) / 512.0f,
      0.0f + (max - min) / 510.0f,
      std::nextafter(0.0f, 1.0f),
      std::nextafter(0.0f, -1.0f),
  };
  for (const int bits : {1, 8, 12, 16, 20, 32}) {
    for (const float a : samples) {
      for (const float b : samples) {
        KCD2S_CHECK_EQ(same_quantized_float(a, b, min, max, bits),
                       same_float_wire_bits(a, b, min, max, bits));
      }
    }
  }
  // Signed zero and clamping match expected equivalence.
  KCD2S_CHECK(same_quantized_float(0.0f, -0.0f, min, max, 16));
  KCD2S_CHECK(same_quantized_float(pos_inf, 1000.0f, min, max, 16));
  KCD2S_CHECK(same_quantized_float(neg_inf, -1000.0f, min, max, 16));
  // Degenerate range.
  KCD2S_CHECK(same_quantized_float(1.0f, 2.0f, 5.0f, 5.0f, 8));
  // Near-boundary rounding against half-step.
  const float step = 1.0f / 255.0f;
  KCD2S_CHECK(same_quantized_float(0.0f, 0.4f * step, 0.0f, 1.0f, 8));
  KCD2S_CHECK(!same_quantized_float(0.0f, 0.6f * step, 0.0f, 1.0f, 8));
}

KCD2S_TEST(quant, quantize_unit_quat_matches_wire_bits_edge_cases) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float pos_inf = std::numeric_limits<float>::infinity();
  const float neg_inf = -std::numeric_limits<float>::infinity();
  const std::vector<Quat> samples{
      Quat{0.0f, 0.0f, 0.0f, 1.0f},
      Quat{0.0f, 0.0f, 0.0f, -1.0f},
      Quat{-0.0f, -0.0f, -0.0f, -1.0f},
      Quat{1.0f, 0.0f, 0.0f, 0.0f},
      Quat{-1.0f, 0.0f, 0.0f, 0.0f},
      Quat{0.5f, 0.5f, 0.5f, 0.5f},
      Quat{-0.5f, -0.5f, -0.5f, -0.5f},
      Quat{0.5f, -0.5f, 0.5f, -0.5f},
      Quat{-0.5f, 0.5f, -0.5f, 0.5f},
      normalize(Quat{0.2f, -0.3f, 0.4f, 0.8f}),
      normalize(Quat{-0.2f, 0.3f, -0.4f, -0.8f}),
      Quat{0.0f, 0.0f, 0.0f, 0.0f},
      Quat{-0.0f, -0.0f, -0.0f, -0.0f},
      Quat{nan, 0.0f, 0.0f, 1.0f},
      Quat{pos_inf, 0.0f, 0.0f, 0.0f},
      Quat{neg_inf, 0.0f, 0.0f, 0.0f},
  };
  for (const int qbits : {1, 8, 9, 12, 16}) {
    for (const Quat& a : samples) {
      for (const Quat& b : samples) {
        const bool fast = quantize_unit_quat(a, qbits) == quantize_unit_quat(b, qbits);
        KCD2S_CHECK_EQ(fast, same_quat_wire_bits(a, b, qbits));
      }
    }
    // Sign flip represents the exact same rotation and encodes identically.
    const Quat q = normalize(Quat{0.2f, -0.3f, 0.4f, 0.8f});
    const Quat neg_q{-q.x, -q.y, -q.z, -q.w};
    KCD2S_CHECK(quantize_unit_quat(q, qbits) == quantize_unit_quat(neg_q, qbits));
  }
}
