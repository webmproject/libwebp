// Copyright 2026 Google LLC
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
//  Tests for extras API.

//------------------------------------------------------------------------------

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "absl/container/flat_hash_set.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "extras/extras.h"
#include "gtest/gtest.h"
#include "sharpyuv/sharpyuv.h"
#include "sharpyuv/sharpyuv_csp.h"
#include "src/utils/utils.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "tests/test_utils.h"

namespace {

using std::vector;

TEST(TestExtraAPI, TestColorMappedImporter) {
  WebPPicture pic;
  vector<uint8_t> indexed;
  vector<uint32_t> palette;
  int indexed_stride;
  int palette_size;
  absl::BitGen rnd;

  // Check improper indexed data.
  palette_size = 100;
  palette.resize(palette_size);
  CHECK(WebPPictureInit(&pic));
  pic.width = 5;
  pic.height = 10;
  CHECK(!WebPImportColorMappedARGB(indexed.data(), indexed_stride = 10,
                                   palette.data(), palette_size, &pic));
  indexed.resize(10);
  CHECK(!WebPImportColorMappedARGB(indexed.data(), indexed_stride = 2,
                                   palette.data(), palette_size, &pic));
  // Check uninitialized pic.
  CHECK(!WebPImportColorMappedARGB(indexed.data(), indexed_stride = 10,
                                   palette.data(), palette_size, NULL));
  // Check improper palette.
  CHECK(!WebPImportColorMappedARGB(indexed.data(), indexed_stride,
                                   palette.data(), palette_size = 0, &pic));
  CHECK(!WebPImportColorMappedARGB(indexed.data(), indexed_stride, nullptr,
                                   palette_size = 30, &pic));
  // Check a proper input.
  indexed_stride = pic.width;
  indexed.resize(indexed_stride * pic.height);
  palette_size = 100;
  for (auto& i : indexed) i = absl::Uniform<int32_t>(rnd, 0, palette_size);
  palette.resize(palette_size);
  for (auto& c : palette) {
    c = absl::Uniform<int32_t>(rnd, 0, 256) << 24 |
        absl::Uniform<int32_t>(rnd, 0, 256) << 16 |
        absl::Uniform<int32_t>(rnd, 0, 256) << 8 |
        absl::Uniform<int32_t>(rnd, 0, 256);
  }
  CHECK(WebPImportColorMappedARGB(indexed.data(), indexed_stride,
                                  palette.data(), palette_size, &pic));
  // Verify the number of colors.
  CHECK_EQ(
      WebPGetColorPalette(&pic, NULL),
      absl::flat_hash_set<uint32_t>(indexed.begin(), indexed.end()).size());
  CHECK_LE(
      WebPGetColorPalette(&pic, NULL),
      absl::flat_hash_set<uint32_t>(palette.begin(), palette.end()).size());
  // Check out of bound index value.
  indexed[0] = palette_size;
  CHECK(!WebPImportColorMappedARGB(indexed.data(), indexed_stride,
                                   palette.data(), palette_size, &pic));
}

//-----------------------------------------------------------------------------

TEST(TestExtraAPI, TestGrayImport) {
  printf("Version: 0x%.8x\n", WebPGetExtrasVersion());  // for coverage!

  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));

  WebPPicture pic2;
  CHECK(WebPPictureInit(&pic2));
  pic2.width = 15;
  pic2.height = 15;
  CHECK(WebPPictureAlloc(&pic2));
  CHECK(FillRandom(&pic2, 543164));

  uint8_t gray[15 * 15];
  for (int y = 0; y < 15; ++y) {
    memcpy(gray + y * 15, pic2.y + y * pic2.y_stride, 15 * sizeof(gray[0]));
  }
  for (int y = 0; y < 8; ++y) {
    memset(pic2.u + y * pic2.uv_stride, 128, 8 * sizeof(pic2.u[0]));
    memset(pic2.v + y * pic2.uv_stride, 128, 8 * sizeof(pic2.u[0]));
  }
  EXPECT_EQ(WebPImportGray(NULL, &pic2), 0);
  EXPECT_EQ(WebPImportGray(gray, NULL), 0);
  EXPECT_EQ(WebPImportGray(gray, &pic), 0);  // zero-dimension pic

  pic.width = 15;
  pic.height = 15;
  pic.use_argb = 1;  // Verify WebPImportGray resets use_argb = 0.
  EXPECT_EQ(WebPImportGray(gray, &pic), 1);
  EXPECT_EQ(pic.use_argb, 0);
  float result[5];
  EXPECT_TRUE(WebPPictureDistortion(&pic, &pic2, 0, result));
  CHECK_EQ(result[4], 99.f);

  WebPPictureFree(&pic);
  WebPPictureFree(&pic2);
}

TEST(TestExtraAPI, TestRGBImport) {
  const int W = 15, H = 15;
  uint8_t input[W * H * 2];
  absl::BitGen rnd;
  for (auto& v : input) v = absl::Uniform<int32_t>(rnd, 0, 256);

  WebPPicture pic2;
  CHECK(WebPPictureInit(&pic2));
  // check zero-dimension pic calls are failing
  EXPECT_EQ(WebPImportRGB565(input, &pic2), 0);
  EXPECT_EQ(WebPImportRGB4444(input, &pic2), 0);

  // allocate picture for good now
  pic2.width = W;
  pic2.height = H;
  pic2.use_argb = 1;
  CHECK(WebPPictureAlloc(&pic2));

  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  pic.width = W;
  pic.height = H;
  CHECK(WebPPictureAlloc(&pic));

  WebPConfig config;
  CHECK(WebPConfigInit(&config));
  config.lossless = 1;
  config.method = 0;

  std::string out;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = reinterpret_cast<void*>(&out);

  WebPDecoderConfig dec_config;
  CHECK(WebPInitDecoderConfig(&dec_config));

  for (const auto mode : {MODE_RGB_565, MODE_RGBA_4444}) {
    const auto import =
        (mode == MODE_RGB_565) ? WebPImportRGB565 : WebPImportRGB4444;
    // test some bad calls
    EXPECT_EQ(import(NULL, &pic2), 0);
    EXPECT_EQ(import(input, NULL), 0);

    // test some valid calls
    EXPECT_EQ(1, import(input, &pic));
    EXPECT_NE(WebPEncode(&config, &pic), 0);

    dec_config.output.colorspace = mode;
    EXPECT_EQ(WebPDecode(reinterpret_cast<const uint8_t*>(out.data()),
                         out.size(), &dec_config),
              VP8_STATUS_OK);

    out.clear();
    float psnr_limit;
    if (mode == MODE_RGB_565) {
      RGB565ToARGB(dec_config.output, &pic2);
      psnr_limit = 45.f;
    } else {
      RGBA4444ToARGB(dec_config.output, &pic2);
      psnr_limit = 36.f;
    }
    float result[5];
    EXPECT_TRUE(WebPPictureDistortion(&pic, &pic2, 0, result));
    EXPECT_GT(result[4], psnr_limit);

    WebPFreeDecBuffer(&dec_config.output);
  }

  WebPPictureFree(&pic);
  WebPPictureFree(&pic2);
}

TEST(TestExtraAPI, TestRGB565Import) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 1;
  pic.height = 1;

  // Input RGB565 pixel (5 bits R, 6 bits G, 5 bits B):
  //   5-bit R = 0b00100, 6-bit G = 0b010101, 5-bit B = 0b10000
  //   packed as {0b00100'010, 0b101'10000} = {0x22, 0xb0}.
  // Expected 32-bit ARGB output (0xAARRGGBB) after expanding each channel to
  // 8 bits by replicating the most significant bits into the low bits:
  //   A = 0xff
  //   R = 0b00100'001 = 0x21
  //   G = 0b010101'01 = 0x55
  //   B = 0b10000'100 = 0x84
  //   -> 0xff215584.
#if defined(WEBP_SWAP_16BIT_CSP) && (WEBP_SWAP_16BIT_CSP == 1)
  const uint8_t rgb565_pixel[2] = {0xb0, 0x22};
#else
  const uint8_t rgb565_pixel[2] = {0x22, 0xb0};
#endif
  ASSERT_EQ(WebPImportRGB565(rgb565_pixel, &pic), 1);
  EXPECT_EQ(pic.argb[0], 0xff215584u);
  WebPPictureFree(&pic);
}

TEST(TestExtraAPI, TestRGB4444Import) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 1;
  pic.height = 1;

  // Input RGB4444 pixel (4 bits each of R, G, B, A):
  //   {0x12, 0x3c} -> 4-bit R = 0x1, G = 0x2, B = 0x3, A = 0xc.
  // Expected 32-bit ARGB output (0xAARRGGBB) after expanding each 4-bit nibble
  // to 8 bits:
  //   A = 0xcc, R = 0x11, G = 0x22, B = 0x33 -> 0xcc112233.
#if defined(WEBP_SWAP_16BIT_CSP) && (WEBP_SWAP_16BIT_CSP == 1)
  const uint8_t rgb4444_pixel[2] = {0x3c, 0x12};
#else
  const uint8_t rgb4444_pixel[2] = {0x12, 0x3c};
#endif
  ASSERT_EQ(WebPImportRGB4444(rgb4444_pixel, &pic), 1);
  EXPECT_EQ(pic.argb[0], 0xcc112233u);
  WebPPictureFree(&pic);
}

TEST(TestExtraAPI, TestColorMappedImport) {
  const int W = 15, H = 17, kPaletteSize = 23;

  uint8_t map[W * H];
  for (int i = 0; i < W * H; ++i) map[i] = i % kPaletteSize;

  uint32_t palette[kPaletteSize];
  absl::BitGen rnd;
  for (auto& v : palette) {
    v = (absl::Uniform<int32_t>(rnd, 0, 65536) << 16) |
        absl::Uniform<int32_t>(rnd, 0, 65536);
  }

  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));

  // test bad calls
  CHECK(WebPPictureInit(&pic));
  EXPECT_EQ(WebPImportColorMappedARGB(map, W, palette, kPaletteSize, &pic), 0);
  EXPECT_EQ(WebPImportColorMappedARGB(NULL, W, palette, kPaletteSize, &pic), 0);
  EXPECT_EQ(WebPImportColorMappedARGB(map, W, NULL, kPaletteSize, &pic), 0);
  EXPECT_EQ(WebPImportColorMappedARGB(map, W, palette, kPaletteSize, NULL), 0);
  EXPECT_EQ(WebPImportColorMappedARGB(map, W, palette, 32000, &pic), 0);
  EXPECT_EQ(WebPImportColorMappedARGB(map, 2, palette, kPaletteSize, &pic), 0);
  WebPPictureFree(&pic);

  // test a proper call
  CHECK(WebPPictureInit(&pic));
  pic.width = W;
  pic.height = H;
  EXPECT_EQ(WebPImportColorMappedARGB(map, W, palette, kPaletteSize, &pic), 1);
  for (int y = 0; y < pic.height; ++y) {
    for (int x = 0; x < pic.width; ++x) {
      CHECK_EQ(palette[map[x + y * W]], pic.argb[x + y * pic.argb_stride]);
    }
  }
  WebPPictureFree(&pic);

  // check out-of-bound index
  CHECK(WebPPictureInit(&pic));
  pic.width = W;
  pic.height = H;
  map[W * H / 2] = 255;  // use invalid index
  EXPECT_EQ(WebPImportColorMappedARGB(map, W, palette, kPaletteSize, &pic), 0);

  WebPPictureFree(&pic);
}

//------------------------------------------------------------------------------
// SharpYuvEstimate420Risk

struct ImageRGB {
  ImageRGB(int w, int h) : width(w), height(h), pixels(w * h * 3, 0) {}
  uint8_t* Row(int y) { return &pixels[static_cast<size_t>(y) * width * 3]; }
  const uint8_t* Row(int y) const {
    return &pixels[static_cast<size_t>(y) * width * 3];
  }
  int width = 0;
  int height = 0;
  std::vector<uint8_t> pixels;
};

float ComputeRiskiness(const ImageRGB& image) {
  SharpYuvOptions options;
  SharpYuvOptionsInit(SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full),
                      &options);

  const uint8_t* const rgb = image.Row(0);
  float riskiness;
  CHECK(SharpYuvEstimate420Risk(
      /*r_ptr=*/rgb, /*g_ptr=*/rgb + 1, /*b_ptr=*/rgb + 2, /*rgb_step=*/3,
      /*rgb_stride=*/image.width * 3, /*rgb_bit_depth=*/8, image.width,
      image.height, &options, &riskiness));
  return riskiness;
}

TEST(SharpYuvEstimate420Risk, MonochromeImage) {
  ImageRGB image(100, 50);
  for (int y = 0; y < image.height; ++y) {
    uint8_t* const row = image.Row(y);
    for (int x = 0; x < image.width; ++x) {
      row[3 * x + 0] = 23;
      row[3 * x + 1] = 46;
      row[3 * x + 2] = 96;
    }
  }

  const float riskiness = ComputeRiskiness(image);

  EXPECT_EQ(riskiness, 0.0f);
}

TEST(SharpYuvEstimate420Risk, TestAllValues) {
  const int kSize = 4;
  ImageRGB image(kSize * 256, kSize * 256);
  for (int red = 0; red <= 255; red += 4) {
    // set up all r/g/b colors on patches of size kSize * kSize
    for (int j = 0; j < 256 * kSize; ++j) {
      for (int i = 0; i < 256 * kSize; ++i) {
        const int green = i / kSize;
        const int blue = j / kSize;
        image.Row(j)[3 * i + 0] = red;
        image.Row(j)[3 * i + 1] = green;
        image.Row(j)[3 * i + 2] = blue;
      }
    }
    const float riskiness = ComputeRiskiness(image);
    // color values are too close to be risky
    ASSERT_EQ(riskiness, .0) << "red " << red;
  }
}

// This test is just to check the bit-exactness of any faster alternative
// compared to the C.
TEST(SharpYuvEstimate420Risk, TestSpecificValues) {
  ImageRGB image(6001, 8009);
  // These are totally deterministic (nonsensical) values.
  uint32_t seed = 43;
  uint8_t rgb[3] = {37, 23, 53};
  const int kNumTests = 10;
  const float kResults[kNumTests] = {
      71.268264770, 71.342453002, 72.028869629, 71.706626892, 72.037475586,
      72.195495605, 71.010826110, 71.319458007, 71.230476379, 71.873237609};
  for (int n = 0; n < kNumTests; ++n) {
    for (int j = 0; j < image.height; ++j) {
      for (int i = 0; i < image.width; ++i) {
        for (int k = 0; k < 3; ++k) {
          image.Row(j)[3 * i + k] = rgb[k];
          if (j > 0) {
            rgb[k] = (rgb[k] + 3 * image.Row(j - 1)[3 * i + k] + 2) >> 2;
          }
        }
        rgb[0] += seed & 3;
        rgb[1] -= seed & 1;
        rgb[2] += seed & 2;
        seed = seed * 37 + 12;
      }
    }
    const float riskiness = ComputeRiskiness(image);
    EXPECT_NEAR(riskiness, kResults[n], 1.e-9) << "n=" << n;
  }
}

TEST(SharpYuvEstimate420Risk, NegativeStride) {
  const int w = 16;
  const int h = 16;
  const int stride = w * 3;
  std::vector<uint8_t> rgb_pos(stride * h);
  std::vector<uint8_t> rgb_neg(stride * h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < stride; ++x) {
      const uint8_t val = static_cast<uint8_t>((x * 19 + y * 37) & 0xff);
      rgb_pos[y * stride + x] = val;
      rgb_neg[(h - 1 - y) * stride + x] = val;
    }
  }
  SharpYuvOptions options;
  SharpYuvOptionsInit(SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full),
                      &options);
  float score_pos = -1.f;
  float score_neg = -1.f;
  ASSERT_EQ(SharpYuvEstimate420Risk(rgb_pos.data(), rgb_pos.data() + 1,
                                    rgb_pos.data() + 2, 3, stride, 8, w, h,
                                    &options, &score_pos),
            1);
  const uint8_t* const last_row = rgb_neg.data() + (h - 1) * stride;
  ASSERT_EQ(SharpYuvEstimate420Risk(last_row, last_row + 1, last_row + 2, 3,
                                    -stride, 8, w, h, &options, &score_neg),
            1);
  EXPECT_FLOAT_EQ(score_pos, score_neg);
}

TEST(SharpYuvEstimate420Risk, NullAndInvalidOptions) {
  uint8_t rgb[12] = {0};
  uint8_t y[4] = {0};
  uint8_t u[1] = {0};
  uint8_t v[1] = {0};
  float score = 0.0f;

  // Null options in SharpYuvConvertWithOptions.
  EXPECT_EQ(SharpYuvConvertWithOptions(rgb, rgb + 1, rgb + 2, 3, 6, 8, y, 2, u,
                                       1, v, 1, 8, 2, 2, nullptr),
            0);

  // Null yuv_matrix in SharpYuvOptions.
  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full), &options));
  options.yuv_matrix = nullptr;
  EXPECT_EQ(SharpYuvConvertWithOptions(rgb, rgb + 1, rgb + 2, 3, 6, 8, y, 2, u,
                                       1, v, 1, 8, 2, 2, &options),
            0);
  EXPECT_EQ(SharpYuvEstimate420Risk(rgb, rgb + 1, rgb + 2, 3, 6, 8, 2, 2,
                                    &options, &score),
            0);

  // Out-of-bounds transfer_type in SharpYuvOptions.
  options.yuv_matrix = SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full);
  options.transfer_type = kSharpYuvTransferFunctionNum;
  EXPECT_EQ(SharpYuvConvertWithOptions(rgb, rgb + 1, rgb + 2, 3, 6, 8, y, 2, u,
                                       1, v, 1, 8, 2, 2, &options),
            0);
}

TEST(SharpYuvEstimate420Risk, InvalidStepAndStride) {
  const int w = 16, h = 16, stride = w * 3;
  std::vector<uint8_t> rgb(stride * h, 128);
  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full), &options));
  float score = -1.f;
  // Same contract as SharpYuvConvertWithOptions: non-zero step and a
  // stride covering a full row, for both entry points.
  for (const auto estimate :
       {SharpYuvEstimate420Risk, SharpYuvEstimate420RiskFull}) {
    EXPECT_EQ(estimate(rgb.data(), rgb.data() + 1, rgb.data() + 2,
                       /*rgb_step=*/0, stride, 8, w, h, &options, &score),
              0);
    EXPECT_EQ(
        estimate(rgb.data(), rgb.data() + 1, rgb.data() + 2,
                 /*rgb_step=*/3, /*rgb_stride=*/4, 8, w, h, &options, &score),
        0);
    EXPECT_EQ(estimate(rgb.data(), rgb.data() + 1, rgb.data() + 2,
                       /*rgb_step=*/INT_MAX, stride, 8, w, h, &options, &score),
              0);
    EXPECT_EQ(estimate(rgb.data(), rgb.data() + 1, rgb.data() + 2,
                       /*rgb_step=*/INT_MIN, stride, 8, w, h, &options, &score),
              0);
    // Valid calls, including a negative (flipped) step, still succeed.
    EXPECT_EQ(estimate(rgb.data(), rgb.data() + 1, rgb.data() + 2,
                       /*rgb_step=*/3, stride, 8, w, h, &options, &score),
              1);
    const uint8_t* const last_pixel = rgb.data() + (w - 1) * 3;
    EXPECT_EQ(estimate(last_pixel, last_pixel + 1, last_pixel + 2,
                       /*rgb_step=*/-3, stride, 8, w, h, &options, &score),
              1);
  }
}

TEST(SharpYuvEstimate420Risk, ExtremeMatrix) {
  const int w = 16, h = 16, stride = w * 3;
  std::vector<uint8_t> rgb(stride * h, 128);
  // Caller-supplied coefficients at the int extremes must not overflow
  // the fixed-point index computation (UBSan).
  const SharpYuvConversionMatrix matrix = {
      {INT_MAX, INT_MAX, INT_MAX, INT_MAX},
      {INT_MIN, INT_MIN, INT_MIN, INT_MIN},
      {INT_MAX, INT_MIN, INT_MAX, INT_MIN}};
  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(&matrix, &options));
  float score = -1.f;
  EXPECT_EQ(
      SharpYuvEstimate420RiskFull(rgb.data(), rgb.data() + 1, rgb.data() + 2, 3,
                                  stride, 8, w, h, &options, &score),
      1);
  EXPECT_GE(score, 0.f);
  EXPECT_LE(score, 100.f);
}

TEST(TestExtraAPI, ImportersLeavePictureUntouchedOnBadDimensions) {
  uint8_t input[64] = {0};
  uint32_t palette[4] = {0};
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 0;
  pic.height = 16;
  pic.use_argb = 1;
  pic.colorspace = WEBP_YUV420A;
  EXPECT_EQ(WebPImportGray(input, &pic), 0);
  EXPECT_EQ(pic.use_argb, 1);
  EXPECT_EQ(pic.colorspace, WEBP_YUV420A);
  EXPECT_EQ(WebPImportRGB565(input, &pic), 0);
  EXPECT_EQ(pic.colorspace, WEBP_YUV420A);
  EXPECT_EQ(WebPImportRGB4444(input, &pic), 0);
  EXPECT_EQ(pic.colorspace, WEBP_YUV420A);
  EXPECT_EQ(WebPImportColorMappedARGB(input, 16, palette, 4, &pic), 0);
  EXPECT_EQ(pic.colorspace, WEBP_YUV420A);
  WebPPictureFree(&pic);
}

TEST(TestExtraAPI, UnmultiplyRejectsBadStride) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 16;
  pic.height = 16;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  std::memset(
      pic.argb, 0x80,
      static_cast<size_t>(pic.argb_stride) * pic.height * sizeof(*pic.argb));
  EXPECT_EQ(WebPUnmultiplyARGB(&pic), 1);
  pic.argb_stride = 1;  // rows would overlap / walk out of the buffer
  EXPECT_EQ(WebPUnmultiplyARGB(&pic), 0);
  pic.argb_stride = 0;
  EXPECT_EQ(WebPUnmultiplyARGB(&pic), 0);
  WebPPictureFree(&pic);
}

}  // namespace
