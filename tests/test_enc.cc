// Copyright 2011 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: skal@google.com (Pascal Massimino)
//
//  Basis tests for SimpleWebP

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "imageio/image_enc.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

using testing::ReadTestFileToStringOrDie;
using testing::SavePicture;

ABSL_FLAG(bool, dump, false, "If true, dump intermediate file as 'tmp.webp'.");

//-----------------------------------------------------------------------------

namespace {

// convert the lower digits of 'n' in radix 'levels' to [0..255] range
int RadixConvert(int n, int levels) {
  return ((n % levels) * 255 + levels / 2) / (levels - 1);
}

TEST(TestEncode, TestConversionToYUVA) {
  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  const int kWidth = 5;   // must be odd
  const int kHeight = 7;  // ditto
  uint8_t rgb[3 * kWidth * kHeight];
  pic.width = kWidth;
  pic.height = kHeight;
  const int kLevels = 9;  // test 9 values for each R,G,B channels
  const int kLevels2 = kLevels * kLevels;
  for (int n = 0; n < kLevels2 * kLevels; ++n) {
    rgb[0] = RadixConvert(n / 1, kLevels);
    rgb[1] = RadixConvert(n / kLevels, kLevels);
    rgb[2] = RadixConvert(n / kLevels2, kLevels);
    // prepare a uniform picture with the selected r/g/b values
    for (int k = 3; k < 3 * kWidth * kHeight; ++k) {
      rgb[k] = rgb[k - 3];
    }
    // convert to y/u/v
    CHECK(WebPPictureImportRGB(&pic, rgb, 3 * kWidth));
    CHECK_EQ(pic.use_argb, 0);
    // verify uniformity in y/u/v space too
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        CHECK_EQ(pic.y[x + y * pic.y_stride], pic.y[0])
            << "Y-plane error at " << x << ", " << y << ".";
        CHECK_EQ(pic.u[(x >> 1) + (y >> 1) * pic.uv_stride], pic.u[0])
            << "U-plane error at " << x << ", " << y << ".";
        CHECK_EQ(pic.v[(x >> 1) + (y >> 1) * pic.uv_stride], pic.v[0])
            << "V-plane error at " << x << ", " << y << ".";
      }
    }
  }
  WebPPictureFree(&pic);
}

void DoTestLightWeight(absl::string_view input_file) {
  WebPPicture pic;  // ONLY RGB
  CHECK(testing::LoadPicture(input_file, &pic, /*keep_alpha=*/false,
                             /*use_argb=*/false))
      << "Failed to load " << input_file;

  const int min_quality = 0;
  const int max_quality = 100;
  WebPConfig config;
  CHECK(WebPConfigInit(&config));
  config.show_compressed = false;
  for (int filter_type = 0; filter_type <= 2; ++filter_type) {
    LOG(INFO) << "filter_type: " << filter_type;
    config.filter_type = (filter_type == 0);  // strong/simple filter
    config.filter_strength = (filter_type < 2) ? 20 : 0 /* turn off */;
    for (int method = 0; method <= 6; ++method) {
      int cnt = 0;
      LOG(INFO) << " method: " << method;
      config.method = method;
      for (int quality = min_quality; quality <= max_quality; quality += 5) {
        config.quality = quality;
        CHECK(WebPValidateConfig(&config));

        std::string webp;
        WebPPicture src;
        CHECK(WebPPictureCopy(&pic, &src));

        // The following call is just to exercise the API:
        CHECK(WebPPictureCrop(&src, 0, 0, src.width, src.height));
        src.writer = WebPStringWrite;
        src.custom_ptr = &webp;
        CHECK(WebPEncode(&config, &src));
        if (absl::GetFlag(FLAGS_dump)) {
          testing::WriteStringToFileOrDie(webp,
                                          absl::StrFormat("tmp%03d.webp", cnt));
          ++cnt;
        }
        const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
        const int data_size = webp.size();
        int w, h;
        uint8_t* const rgb = WebPDecodeRGB(data, data_size, &w, &h);
        CHECK(rgb);
        CHECK_EQ(src.width, w);
        CHECK_EQ(src.height, h);
        free(rgb);
        WebPPictureFree(&src);
      }
    }
  }
  WebPPictureFree(&pic);
}

void DoConversionTest(absl::string_view input_webp) {
  WebPPicture pic_yuva;
  CHECK(WebPPictureInit(&pic_yuva));
  std::string webp_bytes;
  ReadTestFileToStringOrDie(input_webp, &webp_bytes);
  int width = 0, height = 0;
  uint8_t* const bgra =
      WebPDecodeBGRA(reinterpret_cast<const uint8_t*>(webp_bytes.data()),
                     webp_bytes.size(), &width, &height);
  CHECK(bgra != nullptr);
  const int bgra_stride = 4 * width;

  // Import to ARGB.
  pic_yuva.width = width;
  pic_yuva.height = height;
  pic_yuva.use_argb = 1;
  CHECK(WebPPictureImportBGRA(&pic_yuva, bgra, bgra_stride));

  // Make a copy for later comparison.
  WebPPicture pic_save;
  CHECK(WebPPictureInit(&pic_save));
  CHECK(WebPPictureCopy(&pic_yuva, &pic_save));
  // Convert to YUVA and then back to ARGB.
  CHECK(WebPPictureARGBToYUVA(&pic_yuva, WEBP_YUV420));
  CHECK_EQ(pic_yuva.use_argb, 0);
  CHECK(WebPPictureYUVAToARGB(&pic_yuva));
  CHECK_EQ(pic_yuva.use_argb, 1);
  if (absl::GetFlag(FLAGS_dump)) {
    CHECK(SavePicture(pic_yuva, PAM, "pic_yuva_tmp.pam"));
  }
  // Check that ARGB matches.
  float psnr[5];
  CHECK(WebPPictureDistortion(&pic_yuva, &pic_save, 0, psnr));
  EXPECT_GT(psnr[0], 30.);
  EXPECT_GT(psnr[1], 39.);
  EXPECT_GT(psnr[2], 31.);
  EXPECT_EQ(psnr[3], 99.);  // alpha is lossless
  EXPECT_GT(psnr[4], 33.);

  if (absl::GetFlag(FLAGS_dump)) {
    CHECK(SavePicture(pic_yuva, PAM, "pic_yuva1.pam"));
    CHECK(SavePicture(pic_save, PAM, "pic_save1.pam"));
  }

  // Re-import to ARGB.
  pic_save.use_argb = 1;
  CHECK(WebPPictureImportBGRA(&pic_save, bgra, bgra_stride));
  if (absl::GetFlag(FLAGS_dump)) {
    CHECK(SavePicture(pic_save, PAM, "pic_save2.pam"));
    CHECK(SavePicture(pic_yuva, PAM, "pic_yuva2.pam"));
  }
  // Compare ARGB plane.
  double sum_sq = 0.;
  for (int y = 0; y < height; ++y) {
    const uint8_t* const row1 = reinterpret_cast<const uint8_t*>(
        pic_save.argb + y * pic_save.argb_stride);
    const uint8_t* const row2 = reinterpret_cast<const uint8_t*>(
        pic_yuva.argb + y * pic_yuva.argb_stride);
    for (int x = 0; x < 4 * width; ++x) {
      const double diff = static_cast<double>(row1[x]) - row2[x];
      sum_sq += diff * diff;
    }
  }
  const double error = std::sqrt(sum_sq) / (4. * width * height);
  CHECK_LE(error, 0.02) << "Error is: " << error;

  WebPFree(bgra);
  WebPPictureFree(&pic_yuva);
  WebPPictureFree(&pic_save);
}

TEST(TestEncode, TestLightWeight) {
  DoTestLightWeight("peak.pam");
  DoTestLightWeight("grid.pam");
}

TEST(TestEncode, TestConversion) {
  DoConversionTest("lossy_alpha1.webp");
  // Doesn't have alpha, on purpose.
  DoConversionTest("lossy_extreme_probabilities.webp");
}

//-----------------------------------------------------------------------------

TEST(TestEncode, DoTransparencyCheck) {
  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  CHECK(!WebPPictureHasTransparency(&pic));
  pic.use_argb = 1;
  CHECK(!WebPPictureHasTransparency(&pic));

  std::string webp_bytes;
  int w = 0, h = 0;
  ReadTestFileToStringOrDie("lossy_alpha1.webp", &webp_bytes);
  uint8_t* bgra =
      WebPDecodeBGRA(reinterpret_cast<const uint8_t*>(webp_bytes.data()),
                     webp_bytes.size(), &w, &h);
  CHECK(bgra != nullptr);
  pic.width = w;
  pic.height = h;
  pic.use_argb = 0;
  CHECK(WebPPictureImportBGRA(&pic, bgra, 4 * w));
  CHECK(WebPPictureHasTransparency(&pic));
  pic.use_argb = 1;
  CHECK(WebPPictureImportBGRA(&pic, bgra, 4 * w));
  CHECK(WebPPictureHasTransparency(&pic));
  WebPFree(bgra);

  ReadTestFileToStringOrDie("lossy_extreme_probabilities.webp", &webp_bytes);
  bgra = WebPDecodeBGRA(reinterpret_cast<const uint8_t*>(webp_bytes.data()),
                        webp_bytes.size(), &w, &h);
  CHECK(bgra != nullptr);
  pic.width = w;
  pic.height = h;
  pic.use_argb = 0;
  CHECK(WebPPictureImportBGRA(&pic, bgra, 4 * w));
  CHECK(!WebPPictureHasTransparency(&pic));
  pic.use_argb = 1;
  CHECK(WebPPictureImportBGRA(&pic, bgra, 4 * w));
  CHECK(!WebPPictureHasTransparency(&pic));
  WebPFree(bgra);

  WebPPictureFree(&pic);
}

}  // namespace
