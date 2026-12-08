// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Roundtrip test lossless WebP with and without alpha cleanup.

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

namespace {

constexpr int kNumEncodingMethods = 7;  // Valid range [0 .. 6]

void DoEncodeDecodeTest(const std::string& test_file, int quality, int method,
                        bool exact) {
  WebPPicture pic;
  ASSERT_TRUE(testing::LoadPicture(test_file, &pic));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_cleanup(
      &pic, &WebPPictureFree);

  std::string enc_str;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &enc_str;

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.exact = exact;
  config.quality = quality;
  config.method = method;
  ASSERT_TRUE(WebPValidateConfig(&config));
  ASSERT_EQ(1, WebPEncode(&config, &pic));

  WebPDecoderConfig dec_config;
  WebPDecBuffer* const output_buffer = &dec_config.output;
  ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
  std::unique_ptr<WebPDecBuffer, decltype(&WebPFreeDecBuffer)> buffer_cleanup(
      output_buffer, &WebPFreeDecBuffer);
  static const union {
    uint32_t argb;
    uint8_t bytes[4];
  } kTestEndian = {0xff000000u};
  const WEBP_CSP_MODE mode =
      (kTestEndian.bytes[3] == 255) ? MODE_BGRA : MODE_ARGB;
  output_buffer->colorspace = mode;
  ASSERT_EQ(VP8_STATUS_OK,
            WebPDecode(reinterpret_cast<const uint8_t*>(enc_str.data()),
                       enc_str.size(), &dec_config));

  ASSERT_EQ(pic.width, output_buffer->width);
  ASSERT_EQ(pic.height, output_buffer->height);
  ASSERT_EQ(mode, output_buffer->colorspace);
  ASSERT_NE(output_buffer->u.RGBA.rgba, nullptr);

  EXPECT_TRUE(CompareARGBPlane(
      pic.argb, reinterpret_cast<const uint32_t*>(output_buffer->u.RGBA.rgba),
      pic.argb_stride, output_buffer->u.RGBA.stride >> 2, pic.width, pic.height,
      exact));
}

}  // namespace

TEST(Lossless, EncodeDecodeTestRandQuality) {
  const char* const have_png = std::getenv("WEBP_HAVE_PNG");
  if (have_png != nullptr && std::string(have_png) == "0") {
    GTEST_SKIP() << "PNG support disabled.";
  }
  const std::string test_image = "circle-trns-before-plte.png";
  absl::BitGen rnd;
  const int quality = absl::Uniform<int32_t>(rnd, 0, 100);
  const int method = absl::Uniform<int32_t>(rnd, 0, kNumEncodingMethods);
  DoEncodeDecodeTest(test_image, quality, method, /*exact=*/true);
  DoEncodeDecodeTest(test_image, quality, method, /*exact=*/false);
}
