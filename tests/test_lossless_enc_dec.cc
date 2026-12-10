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
//  Verify that encoding a PNG to WebP lossless and decoding it back
//  reproduces exactly the same image (pixel-by-pixel).

#include <cstddef>
#include <cstdint>
#include <ios>
#include <string>

#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

TEST(Lossless, EncodeDecodeTestRandQuality) {
  WebPPicture pic;
  ASSERT_TRUE(testing::LoadPicture("grid.pam", &pic));

  absl::BitGen rnd;
  const int quality = absl::Uniform<int32_t>(rnd, 0, 100);
  const int method = absl::Uniform<int32_t>(rnd, 0, 7);

  std::string enc_str;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &enc_str;

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.exact = 1;
  config.quality = quality;
  config.method = method;
  ASSERT_TRUE(WebPValidateConfig(&config));
  ASSERT_EQ(1, WebPEncode(&config, &pic));

  WebPDecoderConfig dec_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
  static const union {
    uint32_t argb;
    uint8_t bytes[4];
  } kTestEndian = {0xff000000u};
  dec_config.output.colorspace =
      (kTestEndian.bytes[3] == 255) ? MODE_BGRA : MODE_ARGB;
  ASSERT_EQ(VP8_STATUS_OK,
            WebPDecode(reinterpret_cast<const uint8_t*>(enc_str.data()),
                       enc_str.size(), &dec_config));
  ASSERT_EQ(pic.width, dec_config.output.width);
  ASSERT_EQ(pic.height, dec_config.output.height);
  EXPECT_TRUE(CompareARGBPlane(
      pic.argb,
      reinterpret_cast<const uint32_t*>(dec_config.output.u.RGBA.rgba),
      pic.argb_stride, dec_config.output.u.RGBA.stride >> 2, pic.width,
      pic.height, /*exact=*/true));

  WebPPictureFree(&pic);
  WebPFreeDecBuffer(&dec_config.output);
}

TEST(Lossless, DecodeYUVANonOpaqueRightColumns) {
  // 8x3 image where the first width / 4 = 2 columns are opaque white
  // (0xffffffff, i.e., 8 contiguous 0xff bytes at the start of each row) and
  // the remaining 6 columns have alpha = 0x80. Ensures CheckNonOpaque in
  // EmitRowsYUVA steps by 4 bytes per pixel (WebPHasAlpha32b) rather than 1
  // byte (WebPHasAlpha8b) on both even row pairs and the odd last line.
  constexpr int kWidth = 8;
  constexpr int kHeight = 3;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      pic.argb[y * pic.argb_stride + x] =
          (x < kWidth / 4) ? 0xffffffffu : 0x80ffffffu;
    }
  }

  std::string enc_str;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &enc_str;
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.exact = 1;
  ASSERT_TRUE(WebPEncode(&config, &pic));
  WebPPictureFree(&pic);

  WebPDecoderConfig dec_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
  dec_config.output.colorspace = MODE_YUVA;
  ASSERT_EQ(VP8_STATUS_OK,
            WebPDecode(reinterpret_cast<const uint8_t*>(enc_str.data()),
                       enc_str.size(), &dec_config));
  const WebPYUVABuffer& yuva = dec_config.output.u.YUVA;
  ASSERT_NE(yuva.a, nullptr);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const uint8_t expected_a = (x < kWidth / 4) ? 0xff : 0x80;
      EXPECT_EQ(yuva.a[y * yuva.a_stride + x], expected_a)
          << "x=" << x << " y=" << y;
    }
  }
  WebPFreeDecBuffer(&dec_config.output);
}

TEST(Lossless, SingleColorFastPath) {
  constexpr int kWidth = 37;
  constexpr int kHeight = 29;
  const struct {
    uint32_t argb;
    size_t expected_size;
  } kColors[] = {
      {0x00000000u, 28},  // kDirect: all channels <= 1
      {0xff010101u, 30},  // kDirect: gray with G <= 1, A > 1
      {0xff808080u, 30},  // kSubGreen: gray with G > 1
      {0xff123456u, 32},  // kDirect: all channels > 1
  };
  const struct {
    int method;
    int quality;
    int near_lossless;
  } kConfigs[] = {
      {0, 75, 100},
      {6, 100, 100},
      {4, 75, 60},
  };

  static const union {
    uint32_t argb;
    uint8_t bytes[4];
  } kTestEndian = {0xff000000u};
  const WEBP_CSP_MODE csp =
      (kTestEndian.bytes[3] == 255) ? MODE_BGRA : MODE_ARGB;

  for (const auto& color : kColors) {
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.width = kWidth;
    pic.height = kHeight;
    pic.use_argb = 1;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        pic.argb[y * pic.argb_stride + x] = color.argb;
      }
    }

    for (const auto& cfg : kConfigs) {
      std::string enc_str;
      pic.writer = WebPStringWrite;
      pic.custom_ptr = &enc_str;

      WebPConfig config;
      ASSERT_TRUE(WebPConfigInit(&config));
      config.lossless = 1;
      config.exact = 1;
      config.method = cfg.method;
      config.quality = cfg.quality;
      config.near_lossless = cfg.near_lossless;
      ASSERT_TRUE(WebPValidateConfig(&config));
      ASSERT_EQ(1, WebPEncode(&config, &pic));
      EXPECT_EQ(enc_str.size(), color.expected_size)
          << "argb=0x" << std::hex << color.argb << std::dec
          << " method=" << cfg.method;

      WebPDecoderConfig dec_config;
      ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
      dec_config.output.colorspace = csp;
      ASSERT_EQ(VP8_STATUS_OK,
                WebPDecode(reinterpret_cast<const uint8_t*>(enc_str.data()),
                           enc_str.size(), &dec_config));
      ASSERT_EQ(pic.width, dec_config.output.width);
      ASSERT_EQ(pic.height, dec_config.output.height);
      EXPECT_TRUE(CompareARGBPlane(
          pic.argb,
          reinterpret_cast<const uint32_t*>(dec_config.output.u.RGBA.rgba),
          pic.argb_stride, dec_config.output.u.RGBA.stride >> 2, pic.width,
          pic.height, /*exact=*/true));
      WebPFreeDecBuffer(&dec_config.output);
    }
    WebPPictureFree(&pic);
  }
}
