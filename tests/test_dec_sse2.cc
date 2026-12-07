// Copyright 2011 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: somnath@google.com (Somnath Banerjee)
//
// Unit-tests to compare C and SSE2 decoding bitwise-exactness

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <random>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dsp/cpu.h"
#include "src/webp/decode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

using testing::ReadTestFileToStringOrDie;

ABSL_FLAG(bool, details, false, "if true, print extra test details.");
ABSL_FLAG(int32_t, num_tests, 100, "how many tests to perform.");
ABSL_FLAG(std::string, test_file, "lossy_extreme_probabilities.webp",
          "WebP file from testdata/ to use for cropping test.");

namespace {

void ComparePlainCAndSSE2(const uint8_t* data, size_t data_size,
                          WebPDecoderConfig& config) {
  EXPECT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);

  // Copy config
  WebPDecoderConfig config2;
  ASSERT_EQ(WebPInitDecoderConfig(&config2), 1);
  config2.options = config.options;
  config2.output.colorspace = config.output.colorspace;

  // Switch off SSE2
  VP8CPUInfo tmp_cpuinfo = VP8GetCPUInfo;
  VP8GetCPUInfo = kCPUInfos[0];  // only C

  // Decode without using SSE2 optimization
  EXPECT_EQ(WebPDecode(data, data_size, &config2), VP8_STATUS_OK);

  EXPECT_EQ(config.output.height, config2.output.height);
  EXPECT_EQ(config.output.width, config2.output.width);

  const WEBP_CSP_MODE mode = config.output.colorspace;
  if (!WebPIsRGBMode(mode)) {
    const WebPYUVABuffer yuv1 = config.output.u.YUVA;
    const WebPYUVABuffer yuv2 = config2.output.u.YUVA;

    EXPECT_TRUE(ComparePlane(yuv1.y, yuv2.y, yuv1.y_stride, yuv2.y_stride,
                             config.output.width, config.output.height));

    const int uv_w = (config.output.width + 1) / 2;
    const int uv_h = (config.output.height + 1) / 2;
    EXPECT_TRUE(
        ComparePlane(yuv1.u, yuv2.u, yuv1.u_stride, yuv2.u_stride, uv_w, uv_h));
    EXPECT_TRUE(
        ComparePlane(yuv1.v, yuv2.v, yuv1.v_stride, yuv2.v_stride, uv_w, uv_h));
  } else {
    const WebPRGBABuffer rgba1 = config.output.u.RGBA;
    const WebPRGBABuffer rgba2 = config2.output.u.RGBA;
    const int length = config.output.width * kModeBpp[mode];

    EXPECT_TRUE(ComparePlane(rgba1.rgba, rgba2.rgba, rgba1.stride, rgba2.stride,
                             length, config.output.height))
        << " mode: " << mode;
  }

  WebPFreeDecBuffer(&config.output);
  WebPFreeDecBuffer(&config2.output);
  VP8GetCPUInfo = tmp_cpuinfo;
}

}  // namespace

//------------------------------------------------------------------------------

TEST(SSE2Test, TestSSE2SmallImages) {
  const std::string images[] = {"small_13x1.webp", "small_1x1.webp",
                                "small_1x13.webp", "small_31x13.webp"};

  for (int use_fancy = 0; use_fancy <= 1; ++use_fancy) {
    for (size_t i = 0; i < std::size(images); i++) {
      std::string webp;
      ReadTestFileToStringOrDie(images[i], &webp);
      const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
      const size_t data_size = webp.size();

      WebPDecoderConfig config;
      ASSERT_EQ(WebPInitDecoderConfig(&config), 1);
      config.options.use_cropping = 0;
      config.options.no_fancy_upsampling = !use_fancy;
      for (int csp = MODE_RGB; csp <= MODE_YUV; csp += 1) {
        config.output.colorspace = static_cast<WEBP_CSP_MODE>(csp);
        ComparePlainCAndSSE2(data, data_size, config);
      }
    }
  }
}

TEST(SSE2Test, TestSSE2WithCropping) {
  std::string webp;
  ReadTestFileToStringOrDie(absl::GetFlag(FLAGS_test_file), &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  // Retrieve bitstream specs.
  WebPBitstreamFeatures input;
  CHECK_EQ(WebPGetFeatures(data, data_size, &input), VP8_STATUS_OK);
  const int width = input.width;
  const int height = input.height;

  // Initialize configuration (once for all, note).
  WebPDecoderConfig config;
  ASSERT_EQ(WebPInitDecoderConfig(&config), 1);

  for (int csp = MODE_RGB; csp <= MODE_YUV; csp += 1) {
    std::seed_seq seq{5671829};
    absl::BitGen rnd(seq);
    config.output.colorspace = static_cast<WEBP_CSP_MODE>(csp);

    // Decode full image
    config.options.use_cropping = 0;
    ComparePlainCAndSSE2(data, data_size, config);

    config.options.use_cropping = 1;  // activate cropping
    for (int n = 0; n < absl::GetFlag(FLAGS_num_tests); ++n) {
      const int left = absl::Uniform<uint32_t>(rnd, 0, width / 2);
      const int right =
          left + 1 +
          (n <= 2 ? 0 : absl::Uniform<uint32_t>(rnd, 0, width - left - 1));
      const int top = absl::Uniform<uint32_t>(rnd, 0, height / 2);
      const int bottom =
          top + 1 +
          (n <= 4 ? 0 : absl::Uniform<uint32_t>(rnd, 0, height - top - 1));
      config.options.crop_left = left;
      config.options.crop_top = top;
      config.options.crop_width = right - left;
      config.options.crop_height = bottom - top;
      if (absl::GetFlag(FLAGS_details)) {  // print infos
        printf("-crop %d %d %d %d \n", config.options.crop_left,
               config.options.crop_top, config.options.crop_width,
               config.options.crop_height);
      }
      EXPECT_TRUE(WebPValidateDecoderConfig(&config));
      ComparePlainCAndSSE2(data, data_size, config);
    }
  }
}
