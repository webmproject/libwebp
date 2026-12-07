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

INSTANTIATE_TEST_SUITE_P(Tests, LosslessEncDspTest,
                         ::testing::ValuesIn(kCPUInfos));

}  // namespace
