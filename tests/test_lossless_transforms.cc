// Copyright 2012 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: urvang@google.com (Urvang Joshi)
//
//  Test image transforms and color space conversion methods for lossless.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dec/vp8li_dec.h"  // VP8LTransform
#include "src/dsp/cpu.h"
#include "src/dsp/lossless.h"
#include "src/webp/decode.h"
#include "src/webp/format_constants.h"
#include "tests/test_utils.h"

namespace {

class TransformTest : public ::testing::TestWithParam<VP8CPUInfo> {
  void SetUp() override {
    VP8GetCPUInfo = GetParam();
    VP8LDspInit();
  }
};

void TransformAndCompare(const VP8LTransform* const transform, size_t row_start,
                         size_t row_end, const uint32_t* const data_in,
                         uint32_t* const data_out,
                         const uint32_t* const expected_out) {
  VP8LInverseTransform(transform, row_start, row_end, data_in, data_out);
  const size_t num_pix = transform->xsize * transform->ysize;
  for (size_t i = 0; i < num_pix; ++i) {
    EXPECT_EQ(expected_out[i], data_out[i]) << "Transform: " << transform->type;
  }
}

void DoInverseTransformTest(VP8LTransform* const transform,
                            const uint32_t* const in_data, size_t in_data_size,
                            size_t row_interm,
                            const uint32_t* const expected_out) {
  uint32_t* data = new uint32_t[in_data_size];
  {
    // Transform full image in one go.
    size_t row_start = 0;
    size_t row_end = transform->ysize;
    TransformAndCompare(transform, row_start, row_end, in_data, data,
                        expected_out);
  }
  {
    // Transform image in two steps.
    // Step 1: Transform rows 0 to row_interm.
    size_t row_start = 0;
    size_t row_end = row_interm;
    VP8LInverseTransform(transform, row_start, row_end, in_data, data);

    // Step 2: Transform rows (row_interm + 1) to (transform->ysize - 1).
    row_start = row_interm;
    row_end = transform->ysize;
    uint32_t* data_interm = data + row_interm * transform->xsize;
    VP8LInverseTransform(transform, row_start, row_end,
                         in_data + row_interm * transform->xsize, data_interm);

    const size_t num_pix = transform->xsize * transform->ysize;
    for (size_t i = 0; i < num_pix; ++i) {
      EXPECT_EQ(expected_out[i], data[i]) << "Transform: " << transform->type;
    }
  }
  delete[] data;
}

void CheckRGBData(const uint8_t expected[], const uint8_t actual[], int bpp,
                  int count) {
  for (int i = 0; i < count; ++i) {
    ASSERT_TRUE(!memcmp(expected, actual + i * bpp, bpp)) << "index: " << i;
  }
}

}  //  namespace

TEST_P(TransformTest, AddGreenToBlueAndRed) {
  VP8LTransform transform;
  transform.type = SUBTRACT_GREEN_TRANSFORM;
  transform.xsize = 2;
  transform.ysize = 3;
  const uint32_t in_data[] = {0xffbe7c16, 0xf033cc67, 0x011e7aa4,
                              0x10d84a0d, 0x2466669a, 0x7f006400};
  const size_t in_data_size = std::size(in_data);
  const uint32_t expected_out[] = {0xff3a7c92, 0xf0ffcc33, 0x01987a1e,
                                   0x10224a57, 0x24cc6600, 0x7f646464};
  const size_t row_interm = 2;
  DoInverseTransformTest(&transform, in_data, in_data_size, row_interm,
                         expected_out);
}

TEST_P(TransformTest, ColorSpaceInverseTransform) {
  VP8LTransform transform;
  transform.type = CROSS_COLOR_TRANSFORM;
  transform.xsize = 5;
  transform.ysize = 2;
  transform.bits = 2;
  transform.data = new uint32_t[2];
  transform.data[0] = 0xff010203;
  transform.data[1] = 0xff040506;
  const uint32_t in_data[] = {0xff563412, 0xaa77aa9f, 0xbbcd24ff, 0x001278ab,
                              0xcc995511, 0xff563412, 0xaa77aa9f, 0xbbcd24ff,
                              0x001278ab, 0xcc995511};
  const size_t in_data_size = std::size(in_data);
  const uint32_t expected_out[] = {
      0xff5a3417, 0xaa6eaa9c, 0xbbd024ff, 0x001d78b2, 0xcca85513,
      0xff5a3417, 0xaa6eaa9c, 0xbbd024ff, 0x001d78b2, 0xcca85513,
  };
  const size_t row_interm = 1;
  DoInverseTransformTest(&transform, in_data, in_data_size, row_interm,
                         expected_out);
  delete[] transform.data;
}

TEST_P(TransformTest, ColorIndexingInverse) {
  absl::BitGen rnd;
  const int num_colors = absl::Uniform<int32_t>(rnd, 1, 256);
  VP8LTransform transform;
  transform.type = COLOR_INDEXING_TRANSFORM;

  // Fill up some random data.
  transform.bits = 0;
  transform.xsize = absl::Uniform<int32_t>(rnd, 1, 500);
  transform.ysize = absl::Uniform<int32_t>(rnd, 2, 500);
  transform.data = new uint32_t[num_colors];
  for (int i = 0; i < num_colors; ++i) {
    // 0x7fffffff is max limit for rnd().
    transform.data[i] = absl::Uniform<int32_t>(rnd, 0, 0x7fffffff);
  }
  const int in_data_size = transform.xsize * transform.ysize;
  uint32_t* const in_data = new uint32_t[in_data_size];
  for (int i = 0; i < in_data_size; ++i) {
    in_data[i] = absl::Uniform<int32_t>(rnd, 0, num_colors) << 8;
  }
  uint32_t* const expected_out = new uint32_t[in_data_size];
  for (int i = 0; i < in_data_size; ++i) {
    expected_out[i] = transform.data[(in_data[i] >> 8) & 0xff];
  }
  const size_t row_interm =
      1 + absl::Uniform<int32_t>(rnd, 0, transform.ysize - 1);

  DoInverseTransformTest(&transform, in_data, in_data_size, row_interm,
                         expected_out);

  delete[] transform.data;
  delete[] in_data;
  delete[] expected_out;
}

// TODO(later): Add predictor test after writing a "forward" predictor
// transform. Test that Transform + Inverse transform generates same data.
TEST_P(TransformTest, BGRAToOthers) {
  const size_t num_pix = 10;
  const size_t num_bytes_4 = 4 * num_pix;
  uint32_t bgra_data[num_bytes_4];
  uint8_t output_data[num_bytes_4];

  for (int i = 0; i < num_pix; ++i) {
    bgra_data[i] = 0xff995511;
  }

  {
    const uint8_t expected_rgb_data[] = {0x99, 0x55, 0x11};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_RGB, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_rgb_data, output_data, 3, num_pix));
  }
  {
    const uint8_t expected_rgba_data[] = {0x99, 0x55, 0x11, 0xff};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_RGBA, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_rgba_data, output_data, 4, num_pix));
  }
  {
    const uint8_t expected_bgr_data[] = {0x11, 0x55, 0x99};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_BGR, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_bgr_data, output_data, 3, num_pix));
  }
  {
    const uint8_t expected_bgra_data[] = {0x11, 0x55, 0x99, 0xff};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_BGRA, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_bgra_data, output_data, 4, num_pix));
  }
  {
    const uint8_t expected_argb_data[] = {0xff, 0x99, 0x55, 0x11};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_ARGB, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_argb_data, output_data, 4, num_pix));
  }
  {
    const uint8_t expected_rgb_data[] = {0x9a, 0xa2};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_RGB_565, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_rgb_data, output_data, 2, num_pix));
  }
  {
    const uint8_t expected_rgb_data[] = {0x95, 0x1f};
    VP8LConvertFromBGRA(bgra_data, num_pix, MODE_RGBA_4444, output_data);
    EXPECT_NO_FATAL_FAILURE(
        CheckRGBData(expected_rgb_data, output_data, 2, num_pix));
  }
}

INSTANTIATE_TEST_SUITE_P(Tests, TransformTest, ::testing::ValuesIn(kCPUInfos));
