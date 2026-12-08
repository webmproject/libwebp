// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
//  Decoding API tests.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/types.h"

//-----------------------------------------------------------------------------

namespace {

#define CHECK_BAD_CROPPING_CONFIG(field, value)    \
  EXPECT_TRUE(WebPInitDecoderConfig(&config));     \
  config.options.use_cropping = 1;                 \
  config.field = value;                            \
  EXPECT_FALSE(WebPValidateDecoderConfig(&config)) \
      << "Failed to set bad value " #value " for field " #field ".";

#define CHECK_BAD_SCALING(field, value)            \
  EXPECT_TRUE(WebPInitDecoderConfig(&config));     \
  config.options.use_scaling = 1;                  \
  config.field = value;                            \
  EXPECT_FALSE(WebPValidateDecoderConfig(&config)) \
      << "Failed to set bad value " #value " for field " #field ".";

#define CHECK_BAD_CONFIG(field, value)             \
  EXPECT_TRUE(WebPInitDecoderConfig(&config));     \
  config.field = value;                            \
  EXPECT_FALSE(WebPValidateDecoderConfig(&config)) \
      << "Failed to set bad value " #value " for field " #field ".";

TEST(WebPDec, TestConfigAPI) {
  EXPECT_FALSE(WebPInitDecoderConfig(nullptr));
  EXPECT_FALSE(WebPValidateDecoderConfig(nullptr));

  WebPDecoderConfig config;
  EXPECT_TRUE(WebPInitDecoderConfig(&config));
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));

  CHECK_BAD_CROPPING_CONFIG(options.crop_left, -1);
  CHECK_BAD_CROPPING_CONFIG(options.crop_top, -1);
  CHECK_BAD_CROPPING_CONFIG(options.crop_width, -1);
  CHECK_BAD_CROPPING_CONFIG(options.crop_width, 0);
  CHECK_BAD_CROPPING_CONFIG(options.crop_height, -1);
  CHECK_BAD_CROPPING_CONFIG(options.crop_height, 0);
  CHECK_BAD_SCALING(options.scaled_width, -1);
  CHECK_BAD_SCALING(options.scaled_height, -1);
  CHECK_BAD_CONFIG(options.dithering_strength, -1);
  CHECK_BAD_CONFIG(options.dithering_strength, 101);
  CHECK_BAD_CONFIG(options.alpha_dithering_strength, -1);
  CHECK_BAD_CONFIG(options.alpha_dithering_strength, 101);
  CHECK_BAD_CONFIG(output.colorspace, MODE_LAST);
}

TEST(SimpleApi, Buganizer498966511) {
  const std::string data_in(
      "ALPH\004\000\000\000A\377\377\377\377LP\010\000\000\000\000"
      "\000\000\311H\006\000\000\000\"E\356PW\"ALPH\000\000\000\000"
      "ALpH\004\000\000\000\004\010\000\200VP8 "
      "T\000\000\000\266\003\000\235\001*"
      "\001\000\002\000y\336n\366\001O\363\374\243\000\003LPS\"\002"
      "iF\000FjRsa\232vP\"EO\"K\217OM;rOect\275n\"Wsection_JUNQ="
      "\"JUNQ\"\250YO,_I\362\021\"ANIM\"",
      150);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(data_in.data());
  int w, h;
  if (WebPGetInfo(data, data_in.size(), &w, &h)) {
    WebPFree(WebPDecodeRGBA(data, data_in.size(), &w, &h));
  }
}

// More than 200 prefix code groups are remapped to a dense numbering by the
// decoder. Group ids are numbered in order of first use, which differs from the
// numeric order of the ids here, so the codes read from the bitstream must be
// stored through the mapping.
TEST(SimpleApi, ManyHuffmanGroupsUsedOutOfOrder) {
  constexpr int kSize = 64;  // 16x16 blocks of 4x4 pixels.
  constexpr int kBlocksPerRow = 16;
  constexpr int kNumGroups = 201;

  std::vector<uint8_t> bits;  // LSB-first bit packing, as in VP8L.
  size_t num_bits = 0;
  auto put = [&](uint32_t value, int num) {
    for (int i = 0; i < num; ++i, ++num_bits) {
      if (num_bits % 8 == 0) bits.push_back(0);
      bits.back() |= ((value >> i) & 1) << (num_bits % 8);
    }
  };
  // Prefix code with a single symbol: its pixels cost no bit.
  auto single_symbol_code = [&](uint32_t symbol, bool is_8_bits) {
    put(1, 1);  // simple code
    put(0, 1);  // one symbol
    put(is_8_bits, 1);
    put(symbol, is_8_bits ? 8 : 1);
  };
  auto color = [](int group) {  // RGBA
    return std::array<uint8_t, 4>{static_cast<uint8_t>(group),
                                  static_cast<uint8_t>(255 - group),
                                  static_cast<uint8_t>(group * 7), 255};
  };

  // Meta image: groups 1 and 0 are used first, then 2, 3, ..., 200.
  std::vector<int> meta(kBlocksPerRow * kBlocksPerRow, 0);
  meta[0] = 1;
  meta[1] = 0;
  for (int g = 2; g < kNumGroups; ++g) meta[g] = g;

  put(0x2f, 8);  // VP8L signature
  put(kSize - 1, 14);
  put(kSize - 1, 14);
  put(1, 1);  // alpha is used
  put(0, 3);  // version
  put(0, 1);  // no transform
  put(0, 1);  // no color cache
  put(1, 1);  // meta prefix codes
  put(0, 3);  // 4x4 blocks
  // Entropy-coded meta image.
  put(0, 1);  // no color cache
  // Green: 256 literals, all with a code length of 8.
  put(0, 1);
  put(12 - 4, 4);
  for (int i = 0; i < 12; ++i) put(i == 11 ? 1 : 0, 3);  // only length 8 used
  put(1, 1);
  put(3, 3);
  put(254, 8);  // 256 code lengths follow (all 8, in zero bits).
  for (int i = 0; i < 4; ++i) single_symbol_code(0, false);  // R, B, A, dist
  for (const int group : meta) {
    uint32_t reversed = 0;  // Codes are stored bit-reversed.
    for (int i = 0; i < 8; ++i) reversed |= ((group >> i) & 1) << (7 - i);
    put(reversed, 8);
  }
  // One constant color per group.
  for (int g = 0; g < kNumGroups; ++g) {
    const std::array<uint8_t, 4> c = color(g);
    single_symbol_code(c[1], true);  // green
    single_symbol_code(c[0], true);  // red
    single_symbol_code(c[2], true);  // blue
    single_symbol_code(c[3], true);  // alpha
    single_symbol_code(0, false);    // distance
  }
  bits.resize(bits.size() + 8, 0);
  if (bits.size() & 1) bits.push_back(0);

  std::vector<uint8_t> webp = {'R', 'I', 'F', 'F', 0,   0,   0,   0,
                               'W', 'E', 'B', 'P', 'V', 'P', '8', 'L'};
  auto put_le32 = [&webp](size_t pos, uint32_t v) {
    for (int i = 0; i < 4; ++i) webp[pos + i] = (v >> (8 * i)) & 0xff;
  };
  webp.resize(webp.size() + 4);
  put_le32(16, static_cast<uint32_t>(bits.size()));
  webp.insert(webp.end(), bits.begin(), bits.end());
  put_le32(4, static_cast<uint32_t>(webp.size() - 8));

  int width, height;
  const std::unique_ptr<uint8_t, decltype(&WebPFree)> rgba(
      WebPDecodeRGBA(webp.data(), webp.size(), &width, &height), WebPFree);
  ASSERT_NE(rgba.get(), nullptr);
  ASSERT_EQ(width, kSize);
  ASSERT_EQ(height, kSize);
  int num_wrong_pixels = 0;
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      const std::array<uint8_t, 4> expected =
          color(meta[(y / 4) * kBlocksPerRow + (x / 4)]);
      const uint8_t* const pixel = rgba.get() + 4 * (y * kSize + x);
      if (!std::equal(expected.begin(), expected.end(), pixel)) {
        ++num_wrong_pixels;
      }
    }
  }
  EXPECT_EQ(num_wrong_pixels, 0);
}

}  // namespace
