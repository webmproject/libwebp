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
// Test the encoding to near-lossless WebP.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

namespace {

struct RGBAImage {
  int width = 0;
  int height = 0;
  std::vector<uint8_t> pixels;
};

void LoadRGBA(const std::string& test_file, RGBAImage* out) {
  WebPPicture pic;
  CHECK(testing::LoadPicture(test_file, &pic)) << test_file;
  CHECK(pic.use_argb);

  out->width = pic.width;
  out->height = pic.height;
  out->pixels.resize(static_cast<size_t>(pic.width) * pic.height * 4);
  for (int y = 0; y < pic.height; ++y) {
    const uint32_t* const row = pic.argb + y * pic.argb_stride;
    for (int x = 0; x < pic.width; ++x) {
      const uint32_t px = row[x];
      const size_t idx = (static_cast<size_t>(y) * pic.width + x) * 4;
      out->pixels[idx + 0] = (px >> 16) & 0xff;
      out->pixels[idx + 1] = (px >> 8) & 0xff;
      out->pixels[idx + 2] = px & 0xff;
      out->pixels[idx + 3] = (px >> 24) & 0xff;
    }
  }
  WebPPictureFree(&pic);
}

double AlphaWeightedPSNR(const RGBAImage& img1, const RGBAImage& img2) {
  CHECK_EQ(img1.width, img2.width);
  CHECK_EQ(img1.height, img2.height);
  double sum = 0.;
  const size_t num_pixels = static_cast<size_t>(img1.width) * img1.height;
  for (size_t i = 0; i < num_pixels; ++i) {
    const uint8_t* const p1 = img1.pixels.data() + i * 4;
    const uint8_t* const p2 = img2.pixels.data() + i * 4;
    const double alpha1 = p1[3] / 255.;
    const double alpha2 = p2[3] / 255.;
    for (int c = 0; c < 3; ++c) {
      const double diff = alpha1 * p1[c] - alpha2 * p2[c];
      sum += diff * diff;
    }
    const double adiff = static_cast<double>(p1[3]) - p2[3];
    sum += adiff * adiff;
  }
  if (sum == 0.) return 99.;
  sum /= 4. * num_pixels;
  return 10. * std::log10(255. * 255. / sum);
}

void CheckEncode(const RGBAImage& rgba, const std::string& log_msg, int quality,
                 int method, int near_lossless, std::string* enc_str) {
  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  pic.width = rgba.width;
  pic.height = rgba.height;
  pic.use_argb = 1;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = enc_str;
  EXPECT_EQ(1, WebPPictureImportRGBA(&pic, rgba.pixels.data(), rgba.width * 4));

  // Save the original ARGB buffer.
  const size_t argb_size = static_cast<size_t>(pic.height) * pic.argb_stride;
  std::vector<uint32_t> argb_before(pic.argb, pic.argb + argb_size);

  WebPConfig config;
  CHECK(WebPConfigInit(&config));
  config.lossless = 1;
  config.near_lossless = near_lossless;
  config.exact = 1;
  config.quality = static_cast<float>(quality);
  config.method = method;
  CHECK(WebPValidateConfig(&config));
  EXPECT_EQ(1, WebPEncode(&config, &pic));

  // Make sure the buffer has not been touched.
  EXPECT_EQ(0, std::memcmp(argb_before.data(), pic.argb,
                           argb_size * sizeof(*pic.argb)))
      << log_msg;

  WebPPictureFree(&pic);
}

void CheckDecode(const RGBAImage& rgba_in, const std::string& enc_str,
                 RGBAImage* rgba_out) {
  WebPDecoderConfig dec_config;
  WebPDecBuffer* const output_buffer = &dec_config.output;
  CHECK(WebPInitDecoderConfig(&dec_config));
  output_buffer->colorspace = MODE_RGBA;
  EXPECT_EQ(VP8_STATUS_OK,
            WebPDecode(reinterpret_cast<const uint8_t*>(enc_str.data()),
                       enc_str.size(), &dec_config));

  ASSERT_EQ(rgba_in.width, output_buffer->width);
  ASSERT_EQ(rgba_in.height, output_buffer->height);
  ASSERT_EQ(MODE_RGBA, output_buffer->colorspace);

  rgba_out->width = rgba_in.width;
  rgba_out->height = rgba_in.height;
  rgba_out->pixels.resize(static_cast<size_t>(rgba_in.width) * rgba_in.height *
                          4);
  for (int y = 0; y < rgba_in.height; ++y) {
    std::memcpy(
        rgba_out->pixels.data() + static_cast<size_t>(y) * rgba_in.width * 4,
        output_buffer->u.RGBA.rgba +
            static_cast<size_t>(y) * output_buffer->u.RGBA.stride,
        static_cast<size_t>(rgba_in.width) * 4);
  }
  WebPFreeDecBuffer(output_buffer);
}

void DoEncodeDecodeTestFile(const std::string& test_file, int quality,
                            int method, int near_lossless) {
  RGBAImage rgba_in;
  LoadRGBA(test_file, &rgba_in);
  const std::string log_msg =
      absl::StrCat("File: ", test_file, ", near_lossless: ", near_lossless);

  std::string enc_str;
  CheckEncode(rgba_in, log_msg, quality, method, near_lossless, &enc_str);

  RGBAImage rgba_out;
  CheckDecode(rgba_in, enc_str, &rgba_out);

  if (near_lossless == 100) {
    EXPECT_TRUE(ComparePlane(rgba_in.pixels.data(), rgba_out.pixels.data(),
                             rgba_in.width * 4, rgba_out.width * 4,
                             rgba_in.width * 4, rgba_in.height))
        << log_msg;
  } else {
    const int psnr = static_cast<int>(AlphaWeightedPSNR(rgba_in, rgba_out));
    const int psnr_thres = (near_lossless >= 80 ? 50 : 40);
    EXPECT_GT(psnr, psnr_thres) << log_msg << " PSNR " << psnr;
  }
}

class EncodeDecodeTest : public ::testing::TestWithParam<const char*> {};

TEST_P(EncodeDecodeTest, Generic) {
  const std::string test_file = GetParam();
  if (absl::EndsWith(test_file, ".png")) {
    const char* const have_png = std::getenv("WEBP_HAVE_PNG");
    if (have_png != nullptr && std::string(have_png) == "0") {
      GTEST_SKIP() << "PNG support disabled.";
    }
  }
  for (int near_lossless : {100, 80, 60, 40, 20}) {
    DoEncodeDecodeTestFile(test_file, 75, 4, near_lossless);
  }
}

TEST_P(EncodeDecodeTest, Cruncher) {
  const std::string test_file = GetParam();
  if (absl::EndsWith(test_file, ".png")) {
    const char* const have_png = std::getenv("WEBP_HAVE_PNG");
    if (have_png != nullptr && std::string(have_png) == "0") {
      GTEST_SKIP() << "PNG support disabled.";
    }
  }
  DoEncodeDecodeTestFile(test_file, 100, 6, 40);
}

INSTANTIATE_TEST_SUITE_P(NearLossless, EncodeDecodeTest,
                         ::testing::Values("grid.pam", "peak.pam",
                                           "circle-trns-before-plte.png",
                                           "test_exif_xmp.png"));

TEST(NearLossless, EncodeDecodeWeirdSizes) {
  // Test that the input buffer is not overwritten for narrow images.
  RGBAImage rgba_in;
  LoadRGBA("peak.pam", &rgba_in);
  // For images smaller than 64 by 64, near lossless is not used.
  EXPECT_GT(rgba_in.width, 64);

  for (int i : {1, 2, 3}) {
    RGBAImage slice;
    slice.width = rgba_in.width;
    slice.height = i;
    const size_t row_bytes = static_cast<size_t>(rgba_in.width) * 4;
    const uint8_t* const start = rgba_in.pixels.data() + 20 * row_bytes;
    slice.pixels.assign(start, start + i * row_bytes);
    std::string enc_str;
    CheckEncode(slice, "", 75, 4, 40, &enc_str);
  }
}

}  // namespace
