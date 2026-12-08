// Copyright 2017 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: vrabaud@google.com (Vincent Rabaud)
//
// Verify that encoding an image to WebP lossless and decoding it back
// reproduces the exact same image (pixel-by-pixel).

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

namespace {

constexpr int kQuality = 100;
constexpr int kMethod = 6;

bool LoadRGBA(const std::string& filename, std::vector<uint8_t>* rgba,
              int* width, int* height) {
  WebPPicture pic;
  if (!WebPPictureInit(&pic)) return false;
  if (!testing::LoadPicture(filename, &pic) || !pic.use_argb) {
    WebPPictureFree(&pic);
    return false;
  }
  *width = pic.width;
  *height = pic.height;
  rgba->resize(static_cast<size_t>(*width) * (*height) * 4);
  for (int y = 0; y < *height; ++y) {
    const uint32_t* const row = pic.argb + y * pic.argb_stride;
    for (int x = 0; x < *width; ++x) {
      const uint32_t px = row[x];
      const size_t idx = (static_cast<size_t>(y) * (*width) + x) * 4;
      (*rgba)[idx + 0] = (px >> 16) & 0xff;
      (*rgba)[idx + 1] = (px >> 8) & 0xff;
      (*rgba)[idx + 2] = px & 0xff;
      (*rgba)[idx + 3] = (px >> 24) & 0xff;
    }
  }
  WebPPictureFree(&pic);
  return true;
}

void DoEncodeDecodeTest(const std::vector<uint8_t>& input_rgba, int in_width,
                        int in_height, absl::string_view log_msg, int quality,
                        int method, bool use_mt) {
  const WEBP_CSP_MODE kColorSpace = MODE_RGBA;
  const int in_stride = in_width * 4;

  // Encode.
  std::string enc_str;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_owner(
      &pic, WebPPictureFree);
  pic.width = in_width;
  pic.height = in_height;
  pic.use_argb = 1;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &enc_str;
  ASSERT_TRUE(WebPPictureImportRGBA(&pic, input_rgba.data(), in_stride));

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.exact = 1;
  config.quality = static_cast<float>(quality);
  config.method = method;
  config.thread_level = use_mt ? 1 : 0;
  ASSERT_TRUE(WebPValidateConfig(&config));
  ASSERT_TRUE(WebPEncode(&config, &pic));

  // Decode.
  WebPDecoderConfig dec_config;
  WebPDecBuffer* const output_buffer = &dec_config.output;
  ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
  std::unique_ptr<WebPDecBuffer, decltype(&WebPFreeDecBuffer)> output_owner(
      output_buffer, WebPFreeDecBuffer);
  output_buffer->colorspace = kColorSpace;
  ASSERT_EQ(VP8_STATUS_OK,
            WebPDecode(reinterpret_cast<const uint8_t*>(enc_str.data()),
                       enc_str.size(), &dec_config));

  // Verify.
  ASSERT_EQ(in_width, output_buffer->width);
  ASSERT_EQ(in_height, output_buffer->height);
  ASSERT_EQ(kColorSpace, output_buffer->colorspace);

  EXPECT_TRUE(ComparePlane(input_rgba.data(), output_buffer->u.RGBA.rgba,
                           in_stride, output_buffer->u.RGBA.stride,
                           in_width * 4, in_height))
      << log_msg << ", quality " << quality;
}

class EncodeDecode : public ::testing::TestWithParam<const char*> {};

TEST_P(EncodeDecode, Crunch) {
  const std::string test_file = GetParam();
  if (absl::EndsWith(test_file, ".png")) {
    const char* const have_png = std::getenv("WEBP_HAVE_PNG");
    if (have_png != nullptr && std::string(have_png) == "0") {
      GTEST_SKIP() << "PNG support disabled.";
    }
  }
  std::vector<uint8_t> rgba;
  int width = 0;
  int height = 0;
  ASSERT_TRUE(LoadRGBA(test_file, &rgba, &width, &height)) << test_file;

  for (bool use_mt : {false, true}) {
    DoEncodeDecodeTest(rgba, width, height, absl::StrCat("File: ", test_file),
                       kQuality, kMethod, use_mt);
  }
}

INSTANTIATE_TEST_SUITE_P(LosslessCruncher, EncodeDecode,
                         ::testing::Values("grid.pam", "peak.pam",
                                           "lossless_color_transform.webp",
                                           "circle-trns-before-plte.png",
                                           "test_exif_xmp.png"));

}  // namespace
