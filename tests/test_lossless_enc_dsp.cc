// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <memory>

#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dsp/cpu.h"
#include "src/dsp/lossless.h"
#include "src/webp/encode.h"
#include "tests/test_utils.h"

namespace {

constexpr uint32_t kAddVectorRangeHi = WEBP_MAX_DIMENSION * WEBP_MAX_DIMENSION;
// See VP8LHistogramAdd().
constexpr int kAddVectorBufSizes[] = {40, 256, 280, 282, 284};

class LosslessEncDspTest : public ::testing::TestWithParam<VP8CPUInfo> {
 public:
  ~LosslessEncDspTest() override = default;

 protected:
  void SetUp() override {
    ResetDSPFunctionPointers();
    VP8GetCPUInfo = GetParam();
    VP8LEncDspInit();
  }
};

TEST_P(LosslessEncDspTest, AddVector) {
  absl::BitGen bitgen;

  for (int buf_size : kAddVectorBufSizes) {
    auto input1 = std::make_unique<uint32_t[]>(buf_size);
    auto input2 = std::make_unique<uint32_t[]>(buf_size);
    auto output = std::make_unique<uint32_t[]>(buf_size);

    for (int i = 0; i < buf_size; ++i) {
      input1[i] = absl::Uniform(bitgen, 0u, kAddVectorRangeHi);
      input2[i] = absl::Uniform(bitgen, 0u, kAddVectorRangeHi);
    }

    VP8LAddVector(input1.get(), input2.get(), output.get(), buf_size);

    for (int i = 0; i < buf_size; ++i) {
      ASSERT_EQ(output[i], input1[i] + input2[i]) << "index: " << i;
    }
  }
}

TEST_P(LosslessEncDspTest, AddVectorEq) {
  absl::BitGen bitgen;

  for (int buf_size : kAddVectorBufSizes) {
    auto input = std::make_unique<uint32_t[]>(buf_size);
    auto output = std::make_unique<uint32_t[]>(buf_size);
    auto output_ref = std::make_unique<uint32_t[]>(buf_size);

    for (int i = 0; i < buf_size; ++i) {
      input[i] = absl::Uniform(bitgen, 0u, kAddVectorRangeHi);
      output_ref[i] = output[i] = absl::Uniform(bitgen, 0u, kAddVectorRangeHi);
    }

    VP8LAddVectorEq(input.get(), output.get(), buf_size);

    for (int i = 0; i < buf_size; ++i) {
      ASSERT_EQ(output[i], output_ref[i] + input[i]) << "index: " << i;
    }
  }
}

TEST_P(LosslessEncDspTest, GetCombinedEntropyUnrefined) {
  ResetDSPFunctionPointers();
  VP8GetCPUInfo = nullptr;
  VP8LEncDspInit();
  const VP8LGetCombinedEntropyUnrefinedFunc ref_fn =
      VP8LGetCombinedEntropyUnrefined;

  ResetDSPFunctionPointers();
  VP8GetCPUInfo = GetParam();
  VP8LEncDspInit();

  absl::BitGen bitgen;
  const int kLengths[] = {0, 1, 3, 7, 8, 9, 15, 17, 40, 280, 300};
  for (int length : kLengths) {
    auto x = std::make_unique<uint32_t[]>(length + 1);
    auto y = std::make_unique<uint32_t[]>(length + 1);
    for (int mode = 0; mode < 4; ++mode) {
      for (int i = 0; i < length; ++i) {
        if (mode == 0) {
          // All zeros.
          x[i] = y[i] = 0;
        } else if (mode == 1) {
          // Leading/trailing zeros and a gap > 138 when length == 300.
          const bool active = (i == 2) || (i == length - 2);
          x[i] = active ? absl::Uniform(bitgen, 1u, 1000u) : 0;
          y[i] = (i == length - 2) ? absl::Uniform(bitgen, 1u, 1000u) : 0;
        } else if (mode == 2) {
          // Sparse random.
          x[i] = absl::Bernoulli(bitgen, 0.2) ? absl::Uniform(bitgen, 1u, 1000u)
                                              : 0;
          y[i] = absl::Bernoulli(bitgen, 0.2) ? absl::Uniform(bitgen, 1u, 1000u)
                                              : 0;
        } else {
          // Dense random.
          x[i] = absl::Uniform(bitgen, 0u, 1000u);
          y[i] = absl::Uniform(bitgen, 0u, 1000u);
        }
      }

      VP8LBitEntropy e_ref, e_simd;
      uint32_t z_ref = 0xdeadbeefu, z_simd = 0xdeadbeefu;
      ref_fn(x.get(), y.get(), length, &e_ref, &z_ref);
      VP8LGetCombinedEntropyUnrefined(x.get(), y.get(), length, &e_simd,
                                      &z_simd);

      EXPECT_EQ(e_simd.entropy, e_ref.entropy)
          << "length=" << length << " mode=" << mode;
      EXPECT_EQ(e_simd.sum, e_ref.sum)
          << "length=" << length << " mode=" << mode;
      EXPECT_EQ(e_simd.nonzeros, e_ref.nonzeros)
          << "length=" << length << " mode=" << mode;
      EXPECT_EQ(e_simd.max_val, e_ref.max_val)
          << "length=" << length << " mode=" << mode;
      EXPECT_EQ(e_simd.nonzero_code, e_ref.nonzero_code)
          << "length=" << length << " mode=" << mode;
      EXPECT_EQ(z_simd, z_ref) << "length=" << length << " mode=" << mode;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Tests, LosslessEncDspTest,
                         ::testing::ValuesIn(kCPUInfos));

}  // namespace
