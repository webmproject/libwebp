// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
//  unittest for WebP Lossless limiting the memory allocation.

#include <cstdint>
#include <iterator>
#include <vector>

#include "gtest/gtest.h"
#include "src/webp/decode.h"

namespace {

// Verifies that decoding a valid 16383x16383 lossless image succeeds under the
// 53 MiB WEBP_MAX_ALLOCABLE_MEMORY limit thanks to the internal sliding window
// buffer (which needs ~26 MiB instead of the full 1.07 GiB image buffer).
TEST(WebPLossless, SlidingWindowMalloc) {
  static constexpr uint8_t kLossless16383x16383[] = {
      0x52, 0x49, 0x46, 0x46, 0x1a, 0x00, 0x00, 0x00, 0x57, 0x45, 0x42, 0x50,
      0x56, 0x50, 0x38, 0x4c, 0x0e, 0x00, 0x00, 0x00, 0x2f, 0xfe, 0xbf, 0xff,
      0x0f, 0x28, 0x40, 0x01, 0x0a, 0xd0, 0xff, 0x02, 0x00, 0x00};

  WebPDecoderConfig config;
  ASSERT_EQ(WebPInitDecoderConfig(&config), 1);
  config.options.use_cropping = 1;
  config.options.crop_left = 0;
  config.options.crop_top = 16000;
  config.options.crop_width = 16;
  config.options.crop_height = 16;
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));
  const VP8StatusCode status =
      WebPDecode(kLossless16383x16383, sizeof(kLossless16383x16383), &config);
  WebPFreeDecBuffer(&config.output);
  EXPECT_EQ(status, VP8_STATUS_OK);
}

// Verifies that decoding a valid 16383x16383 lossy+alpha image succeeds under
// the 53 MiB WEBP_MAX_ALLOCABLE_MEMORY limit thanks to the alpha sliding window
// buffer (which needs ~1.4 MiB instead of the full 268.4 MiB alpha plane).
TEST(WebPLossless, AlphaSlidingWindowMalloc) {
  static constexpr uint8_t kLossyAlpha16383x16383[564] = {
      0x52, 0x49, 0x46, 0x46, 0x2c, 0x02, 0x00, 0x00, 0x57, 0x45, 0x42, 0x50,
      0x56, 0x50, 0x38, 0x58, 0x0a, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00,
      0xfe, 0x3f, 0x00, 0xfe, 0x3f, 0x00, 0x41, 0x4c, 0x50, 0x48, 0x09, 0x00,
      0x00, 0x00, 0x01, 0xe8, 0x7f, 0x01, 0x0a, 0x50, 0x80, 0x02, 0x00, 0x00,
      0x56, 0x50, 0x38, 0x20, 0xfc, 0x01, 0x00, 0x00, 0x50, 0x3a, 0x00, 0x9d,
      0x01, 0x2a, 0xff, 0x3f, 0xff, 0x3f, 0x3f, 0xfd, 0xfe, 0xff, 0x7f, 0xbf,
      0xbb, 0x36, 0xb2, 0x20, 0x08, 0x03, 0xf0, 0x3f, 0x89, 0x69, 0x6e, 0xe1,
      0x77, 0x61, 0x1b, 0x40, 0x09, 0xec, 0x03, 0xdf, 0x6c, 0x9c, 0x87, 0xbe,
      0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6,
      0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6,
      0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2,
      0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93,
      0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c,
      0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4,
      0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21,
      0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f,
      0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b,
      0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf,
      0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb,
      0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb,
      0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9,
      0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9,
      0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e,
      0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72,
      0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90,
      0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87,
      0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d,
      0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef,
      0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d,
      0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed,
      0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c,
      0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64,
      0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27,
      0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39,
      0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8,
      0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43,
      0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e,
      0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7,
      0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe,
      0xd9, 0x39, 0x0f, 0x7d, 0xb2, 0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6,
      0xc9, 0xc8, 0x7b, 0xed, 0x93, 0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6,
      0x4e, 0x43, 0xdf, 0x6c, 0x9c, 0x87, 0xbe, 0xd9, 0x39, 0x0f, 0x7d, 0xb2,
      0x72, 0x1e, 0xfb, 0x64, 0xe4, 0x3d, 0xf6, 0xc9, 0xc8, 0x7b, 0xed, 0x93,
      0x90, 0xf7, 0xdb, 0x27, 0x21, 0xef, 0xb6, 0x4e, 0x43, 0xdf, 0x6c, 0x9c,
      0x87, 0xac, 0x00, 0x00, 0xfe, 0xff, 0x8a, 0x18, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

  WebPDecoderConfig config;
  ASSERT_EQ(WebPInitDecoderConfig(&config), 1);
  config.options.use_cropping = 1;
  config.options.crop_left = 0;
  config.options.crop_top = 16000;
  config.options.crop_width = 16;
  config.options.crop_height = 16;
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));
  const VP8StatusCode status = WebPDecode(
      kLossyAlpha16383x16383, sizeof(kLossyAlpha16383x16383), &config);
  WebPFreeDecBuffer(&config.output);
  ASSERT_NE(status, VP8_STATUS_OUT_OF_MEMORY);
}

// Verifies that non-incremental sliding-window decoding flushes evicted pixels
// into the color cache before shifting the window buffer.
// Image is 16384x200 (num_window_rows = 168 < 200) with a 3-bit color cache:
// pixel (0, 0) is RGBA(0x11, 0x22, 0x33, 0xff) (slot 4), rows 0..179 are filled
// with RGBA(0x44, 0x55, 0x66, 0xff) (slot 5) via LZ77 copies without querying
// the color cache, and pixel (180, 0) queries color-cache slot 4 after rows
// 0..95 have been shifted out of the window.
TEST(WebPLossless, SlidingWindowColorCache) {
  static constexpr uint8_t kPrefix[] = {
      0x52, 0x49, 0x46, 0x46, 0xd8, 0x04, 0x00, 0x00, 0x57, 0x45, 0x42,
      0x50, 0x56, 0x50, 0x38, 0x4c, 0xcb, 0x04, 0x00, 0x00, 0x2f, 0xff,
      0xff, 0x31, 0x00, 0x0e, 0x21, 0x09, 0xf2, 0xc5, 0x4f, 0xfe, 0x9f,
      0x65, 0x31, 0x3c, 0x82, 0xe8, 0x33, 0x66, 0xfd, 0x4f, 0xf0};
  static constexpr uint8_t kMid[] = {0xfc, 0x2f, 0x96, 0x64,
                                     0x49, 0x96, 0x64, 0x39};
  static constexpr uint8_t kSuffix[] = {0xff, 0x93, 0x20, 0x09, 0x92,
                                        0x20, 0x09, 0x00, 0x00};
  std::vector<uint8_t> webp(std::begin(kPrefix), std::end(kPrefix));
  for (int i = 0; i < 358; ++i) {
    webp.insert(webp.end(), {0xfc, 0xcf, 0xff});
  }
  webp.insert(webp.end(), std::begin(kMid), std::end(kMid));
  for (int i = 0; i < 38; ++i) {
    webp.insert(webp.end(), {0xff, 0xf3, 0x3f});
  }
  webp.insert(webp.end(), std::begin(kSuffix), std::end(kSuffix));

  WebPDecoderConfig config;
  ASSERT_EQ(WebPInitDecoderConfig(&config), 1);
  config.output.colorspace = MODE_RGBA;
  config.options.use_cropping = 1;
  config.options.crop_left = 0;
  config.options.crop_top = 179;
  config.options.crop_width = 16;
  config.options.crop_height = 8;
  ASSERT_TRUE(WebPValidateDecoderConfig(&config));
  const VP8StatusCode status = WebPDecode(webp.data(), webp.size(), &config);
  EXPECT_EQ(status, VP8_STATUS_OK);
  if (status == VP8_STATUS_OK) {
    const uint8_t* const row179 = config.output.u.RGBA.rgba;
    const uint8_t* const row180 = row179 + config.output.u.RGBA.stride;
    EXPECT_EQ(row179[0], 0x44);
    EXPECT_EQ(row179[1], 0x55);
    EXPECT_EQ(row179[2], 0x66);
    EXPECT_EQ(row179[3], 0xff);
    EXPECT_EQ(row180[0], 0x11);
    EXPECT_EQ(row180[1], 0x22);
    EXPECT_EQ(row180[2], 0x33);
    EXPECT_EQ(row180[3], 0xff);
  }
  WebPFreeDecBuffer(&config.output);
}

class Vp8lBitWriter {
 public:
  void Put(uint32_t value, int num_bits) {
    for (int i = 0; i < num_bits; ++i) {
      if (num_bits_ % 8 == 0) bytes_.push_back(0);
      if ((value >> i) & 1) {
        bytes_.back() |= static_cast<uint8_t>(1 << (num_bits_ % 8));
      }
      ++num_bits_;
    }
  }
  void PutSimple1Bit(int symbol) {
    Put(1, 1);
    Put(0, 1);
    Put(0, 1);
    Put(symbol, 1);
  }
  void PutSimple8Bit(int symbol) {
    Put(1, 1);
    Put(0, 1);
    Put(1, 1);
    Put(symbol, 8);
  }
  void PutSimple2Code(int symbol0, int symbol1) {
    Put(1, 1);
    Put(1, 1);
    Put(1, 1);
    Put(symbol0, 8);
    Put(symbol1, 8);
  }
  // Writes a flat 8-bit Huffman code covering all 256 literal symbols [0, 255].
  void PutFlat8BitLiteralCode() {
    Put(0, 1);  // simple_code = 0
    Put(8, 4);  // num_codes = 12 (up to symbol 8 in kCodeLengthCodeOrder)
    for (int i = 0; i < 11; ++i) Put(0, 3);
    Put(1, 3);    // code-length symbol 8 has length 1 (single-symbol CL tree)
    Put(1, 1);    // use_length = 1
    Put(3, 3);    // length_nbits = 8
    Put(254, 8);  // max_symbol = 256 (0 bits consumed per symbol)
  }
  // Writes a 2-symbol normal code with symbols 'sym0' and 'sym1' (sym0 < sym1),
  // both with code length 1 (allowing symbols >= 256 such as LZ77 length
  // codes).
  void PutNormal2Code(int sym0, int sym1) {
    // kCodeLengthCodeOrder[0..3] = {17, 18, 0, 1}. Give 0, 1, 17, 18 length 2.
    Put(0, 1);  // simple_code = 0
    Put(0, 4);  // num_codes = 4: {17, 18, 0, 1}
    Put(2, 3);  // 17 -> len 2 (code 2 -> rev 1)
    Put(2, 3);  // 18 -> len 2 (code 3 -> rev 3)
    Put(2, 3);  // 0  -> len 2 (code 0 -> rev 0)
    Put(2, 3);  // 1  -> len 2 (code 1 -> rev 2)
    // Count exact number of code-length tokens for max_symbol.
    const auto count_zero_tokens = [](int count) {
      int n = 0;
      while (count >= 11) {
        count -= count > 138 ? 138 : count;
        ++n;
      }
      if (count >= 3) {
        count = 0;
        ++n;
      }
      return n + count;
    };
    const int num_tokens =
        count_zero_tokens(sym0) + 1 + count_zero_tokens(sym1 - sym0 - 1) + 1;
    Put(1, 1);               // use_length = 1
    Put(3, 3);               // length_nbits = 8
    Put(num_tokens - 2, 8);  // max_symbol = exact token count
    const auto emit_zeros = [&](int count) {
      while (count >= 11) {
        const int run = count > 138 ? 138 : count;
        Put(3, 2);  // code 18
        Put(run - 11, 7);
        count -= run;
      }
      if (count >= 3) {
        Put(1, 2);  // code 17
        Put(count - 3, 3);
        count = 0;
      }
      while (count-- > 0) Put(0, 2);  // code 0
    };
    emit_zeros(sym0);
    Put(2, 2);  // code 1 (length 1 for sym0)
    emit_zeros(sym1 - sym0 - 1);
    Put(2, 2);  // code 1 (length 1 for sym1)
  }
  // Writes a 10-symbol normal code with lengths 1..8, 9, 9 on symbols 0..9
  // (exercises 2nd-level Huffman lookup in compact mode).
  void Put9BitNormalCode() {
    // Assign lengths {3,3,3,3,3,3,3,4,4} to CL symbols {1..9}.
    Put(0, 1);  // simple_code = 0
    Put(9, 4);  // num_codes = 13: indices 0..12 cover symbol 9
    Put(0, 3);  // 17
    Put(0, 3);  // 18
    Put(0, 3);  // 0
    Put(3, 3);  // 1 -> len 3
    Put(3, 3);  // 2 -> len 3
    Put(3, 3);  // 3 -> len 3
    Put(3, 3);  // 4 -> len 3
    Put(3, 3);  // 5 -> len 3
    Put(0, 3);  // 16
    Put(3, 3);  // 6 -> len 3
    Put(3, 3);  // 7 -> len 3
    Put(4, 3);  // 8 -> len 4
    Put(4, 3);  // 9 -> len 4
    Put(1, 1);  // use_length = 1
    Put(1, 3);  // length_nbits = 4
    Put(8, 4);  // max_symbol = 10
    static constexpr uint8_t kCl3[7] = {0, 4, 2, 6, 1, 5, 3};
    for (int i = 0; i < 7; ++i) Put(kCl3[i], 3);
    Put(7, 4);
    Put(15, 4);
    Put(15, 4);
  }
  const std::vector<uint8_t>& Bytes() const { return bytes_; }

 private:
  std::vector<uint8_t> bytes_;
  int num_bits_ = 0;
};

uint8_t ReverseBits8(uint8_t v) {
  v = static_cast<uint8_t>(((v & 0xf0) >> 4) | ((v & 0x0f) << 4));
  v = static_cast<uint8_t>(((v & 0xcc) >> 2) | ((v & 0x33) << 2));
  return static_cast<uint8_t>(((v & 0xaa) >> 1) | ((v & 0x55) << 1));
}

std::vector<uint8_t> WrapRiffVp8l(const std::vector<uint8_t>& vp8l) {
  std::vector<uint8_t> out;
  const uint32_t vp8l_size = static_cast<uint32_t>(vp8l.size());
  const uint32_t pad = vp8l_size & 1u;
  const uint32_t riff_size = 12u + vp8l_size + pad;
  out.reserve(20u + vp8l_size + pad);
  const auto push_fourcc = [&out](const char s[4]) {
    out.insert(out.end(), s, s + 4);
  };
  const auto push_le32 = [&out](uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
  };
  push_fourcc("RIFF");
  push_le32(riff_size);
  push_fourcc("WEBP");
  push_fourcc("VP8L");
  push_le32(vp8l_size);
  out.insert(out.end(), vp8l.begin(), vp8l.end());
  if (pad) out.push_back(0);
  return out;
}

// Exercises compact root tables (1-bit, 2-symbol, and 9-bit 2nd-level trees),
// LZ77 compact DIST lookup, and non-trivial literal decoding with >200 active
// groups.
TEST(WebPLossless, MetaHuffmanCompactNonTrivialDecoding) {
  // 1024x16 image with 4x4 tiles -> 256x4 = 1024 all-used groups (> 200).
  Vp8lBitWriter bw;
  bw.Put(0x2f, 8);
  bw.Put(1023, 14);  // width = 1024
  bw.Put(15, 14);    // height = 16
  bw.Put(1, 1);      // has_alpha = 1
  bw.Put(0, 3);      // version = 0
  bw.Put(0, 1);      // no transforms
  bw.Put(0, 1);      // no color cache
  bw.Put(1, 1);      // meta-Huffman
  bw.Put(0, 3);      // 4x4 tiles -> 256x4 = 1024 groups

  bw.Put(0, 1);                 // meta-image: no color cache
  bw.PutFlat8BitLiteralCode();  // GREEN = tx (0..255)
  bw.PutFlat8BitLiteralCode();  // RED = ty (0..3)
  bw.PutSimple1Bit(0);          // BLUE = 0
  bw.PutSimple8Bit(255);        // ALPHA = 255
  bw.PutSimple1Bit(0);          // DIST = 0
  for (int ty = 0; ty < 4; ++ty) {
    const uint8_t ry = ReverseBits8(static_cast<uint8_t>(ty));
    for (int tx = 0; tx < 256; ++tx) {
      bw.Put(ReverseBits8(static_cast<uint8_t>(tx)), 8);
      bw.Put(ry, 8);
    }
  }

  for (int g = 0; g < 1024; ++g) {
    if (g == 0) {
      bw.Put9BitNormalCode();       // GREEN: 9-bit deep tree (mask 255)
      bw.PutSimple2Code(10, 20);    // RED: 1-bit compact tree (mask 1)
      bw.PutSimple2Code(30, 40);    // BLUE: 1-bit compact tree (mask 1)
      bw.PutSimple2Code(200, 250);  // ALPHA: 1-bit compact tree (mask 1)
      bw.PutSimple1Bit(0);          // DIST
    } else if (g == 1) {
      // Non-trivial G + trivial R/B/A (is_trivial_literal path) + 9-bit GREEN
      // so packed_table is skipped and is_trivial_literal loop runs.
      bw.Put9BitNormalCode();
      bw.PutSimple8Bit(77);
      bw.PutSimple8Bit(88);
      bw.PutSimple8Bit(255);
      bw.PutSimple2Code(0, 1);
    } else if (g == 2) {
      // Compact 2-symbol GREEN {2, 256 (LZ77 length 1)} and compact 2-symbol
      // DIST {0, 1} (symbol 1 -> dist_code 2 -> kCodeToPlane[1] = 0x07 ->
      // 1 pixel left) to exercise backward references with compact masks.
      bw.PutNormal2Code(2, 256);
      bw.PutSimple8Bit(3);
      bw.PutSimple8Bit(6);
      bw.PutSimple8Bit(255);
      bw.PutSimple2Code(0, 1);
    } else {
      // Packed-table-eligible 2-symbol trees (max_bits = 4 < 6).
      bw.PutSimple2Code(g & 0xff, (g + 1) & 0xff);
      bw.PutSimple2Code((g >> 2) & 0xff, ((g >> 2) + 3) & 0xff);
      bw.PutSimple2Code(5, 6);
      bw.PutSimple8Bit(255);
      bw.PutSimple1Bit(0);
    }
  }

  for (int y = 0; y < 16; ++y) {
    const int ty = y >> 2;
    for (int x = 0; x < 1024; ++x) {
      const int tx = x >> 2;
      const int g = ty * 256 + tx;
      if (g == 0) {
        bw.Put(0x1ff, 9);  // GREEN = 9
        bw.Put(1, 1);      // RED = 20
        bw.Put(0, 1);      // BLUE = 30
        bw.Put(1, 1);      // ALPHA = 250
      } else if (g == 1) {
        bw.Put(0x0ff, 9);  // GREEN = 8
      } else if (g == 2) {
        if ((x & 3) == 0) {
          bw.Put(0, 1);  // GREEN literal = 2 (pixel RGBA(3, 2, 6, 255))
        } else {
          bw.Put(1, 1);  // GREEN = 256 (LZ77 copy length 1)
          bw.Put(1, 1);  // DIST = 1 -> dist_code = 2 -> dist = 1
        }
      } else {
        bw.Put(0, 1);
        bw.Put(1, 1);
        bw.Put(1, 1);
      }
    }
  }
  const std::vector<uint8_t> webp = WrapRiffVp8l(bw.Bytes());

  WebPDecoderConfig config;
  ASSERT_EQ(WebPInitDecoderConfig(&config), 1);
  config.output.colorspace = MODE_RGBA;
  ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &config), VP8_STATUS_OK);

  const uint8_t* const p0 = config.output.u.RGBA.rgba;
  EXPECT_EQ(p0[0], 20);
  EXPECT_EQ(p0[1], 9);
  EXPECT_EQ(p0[2], 30);
  EXPECT_EQ(p0[3], 250);

  const uint8_t* const p1 = config.output.u.RGBA.rgba + 4 * 4;
  EXPECT_EQ(p1[0], 77);
  EXPECT_EQ(p1[1], 8);
  EXPECT_EQ(p1[2], 88);
  EXPECT_EQ(p1[3], 255);

  const uint8_t* const p2 = config.output.u.RGBA.rgba + 8 * 4;
  EXPECT_EQ(p2[0], 3);
  EXPECT_EQ(p2[1], 2);
  EXPECT_EQ(p2[2], 6);
  EXPECT_EQ(p2[3], 255);
  EXPECT_EQ(p2[4], 3);
  EXPECT_EQ(p2[5], 2);
  EXPECT_EQ(p2[6], 6);
  EXPECT_EQ(p2[7], 255);

  WebPFreeDecBuffer(&config.output);
}

}  // namespace
