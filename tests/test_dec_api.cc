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
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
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

void WriteLE32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v);
  dst[1] = static_cast<uint8_t>(v >> 8);
  dst[2] = static_cast<uint8_t>(v >> 16);
  dst[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t ReadLE32(const uint8_t* src) {
  return static_cast<uint32_t>(src[0]) | (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

void MakeTruncatedSimpleWebP(const uint8_t* raw, size_t sz, size_t cut_bytes,
                             std::vector<uint8_t>* out) {
  ASSERT_GT(sz, 20u + cut_bytes);
  const size_t chunk_sz = (sz - 20) - cut_bytes;
  out->assign(raw, raw + 20 + chunk_sz);
  if (chunk_sz & 1) {
    out->push_back(0);
  }
  WriteLE32(out->data() + 4, static_cast<uint32_t>(out->size() - 8));
  WriteLE32(out->data() + 16, static_cast<uint32_t>(chunk_sz));
}

void MakeTruncatedLossyVP8(int width, int height, size_t cut_bytes,
                           std::vector<uint8_t>* out) {
  std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
  for (size_t i = 0; i < rgb.size(); ++i) {
    rgb[i] = static_cast<uint8_t>((i * 73 + (i / 3) * 19) ^ (i >> 2));
  }
  uint8_t* raw = nullptr;
  const size_t sz =
      WebPEncodeRGB(rgb.data(), width, height, width * 3, 90.f, &raw);
  ASSERT_NE(raw, nullptr);
  MakeTruncatedSimpleWebP(raw, sz, cut_bytes, out);
  WebPFree(raw);
}

void MakeTruncatedLosslessVP8L(int width, int height, size_t cut_bytes,
                               std::vector<uint8_t>* out) {
  std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
  for (size_t i = 0; i < rgba.size(); ++i) {
    rgba[i] = static_cast<uint8_t>((i * 59 + (i / 4) * 31) ^ (i >> 1));
  }
  uint8_t* raw = nullptr;
  const size_t sz =
      WebPEncodeLosslessRGBA(rgba.data(), width, height, width * 4, &raw);
  ASSERT_NE(raw, nullptr);
  MakeTruncatedSimpleWebP(raw, sz, cut_bytes, out);
  WebPFree(raw);
}

// The container specification says that readers must ignore the two reserved
// bits of the ALPH header.
TEST(WebPDec, ReservedAlphaHeaderBitsAreIgnored) {
  constexpr int kWidth = 16, kHeight = 16;
  std::vector<uint8_t> rgba(kWidth * kHeight * 4, 128);
  for (int i = 0; i < kWidth * kHeight; ++i) rgba[4 * i + 3] = i;

  uint8_t* encoded = nullptr;
  const size_t size = WebPEncodeRGBA(rgba.data(), kWidth, kHeight, kWidth * 4,
                                     /*quality_factor=*/75.f, &encoded);
  ASSERT_GT(size, 0u);
  std::vector<uint8_t> webp(encoded, encoded + size);
  WebPFree(encoded);

  const std::string kTag = "ALPH";
  const auto alph =
      std::search(webp.begin(), webp.end(), kTag.begin(), kTag.end());
  ASSERT_GT(webp.end() - alph, 8);
  uint8_t& header = alph[8];
  ASSERT_EQ(header >> 6, 0);

  std::vector<uint8_t> expected(rgba.size()), actual(rgba.size());
  ASSERT_NE(WebPDecodeRGBAInto(webp.data(), webp.size(), expected.data(),
                               expected.size(), kWidth * 4),
            nullptr);
  for (int reserved = 1; reserved <= 3; ++reserved) {
    header = (header & 0x3f) | (reserved << 6);
    std::fill(actual.begin(), actual.end(), 0);
    ASSERT_NE(WebPDecodeRGBAInto(webp.data(), webp.size(), actual.data(),
                                 actual.size(), kWidth * 4),
              nullptr)
        << "reserved bits: " << reserved;
    EXPECT_EQ(actual, expected);
  }
}

TEST(WebPDec, DecodeIntoRestoresExternalFlipBufferOnFailure) {
  // 16x4 truncated lossy VP8 passes VP8GetHeaders() and WebPAllocateDecBuffer()
  // (which flips the external buffer), then fails inside VP8Decode().
  std::vector<uint8_t> bad4;
  ASSERT_NO_FATAL_FAILURE(MakeTruncatedLossyVP8(16, 4, /*cut_bytes=*/4, &bad4));

  std::vector<uint8_t> img8(16 * 8 * 4, 0xbb);
  uint8_t* raw8 = nullptr;
  const size_t sz8 = WebPEncodeLosslessRGBA(img8.data(), 16, 8, 64, &raw8);
  ASSERT_GT(sz8, 0u);
  std::vector<uint8_t> webp8(raw8, raw8 + sz8);
  WebPFree(raw8);

  // Guarded backing storage: 512 canary bytes before base, 512 bytes for image.
  std::vector<uint8_t> backing(1024, 0x55);
  uint8_t* const base = backing.data() + 512;

  WebPDecoderConfig cfg;
  ASSERT_TRUE(WebPInitDecoderConfig(&cfg));
  cfg.output.colorspace = MODE_RGBA;
  cfg.output.is_external_memory = 1;
  cfg.output.u.RGBA.rgba = base;
  cfg.output.u.RGBA.stride = 64;
  cfg.output.u.RGBA.size = 512;
  cfg.options.flip = 1;

  const VP8StatusCode st1 = WebPDecode(bad4.data(), bad4.size(), &cfg);
  ASSERT_NE(st1, VP8_STATUS_OK);
  // External buffer pointer and stride must be restored to caller values.
  EXPECT_EQ(cfg.output.u.RGBA.rgba, base);
  EXPECT_EQ(cfg.output.u.RGBA.stride, 64);

  // Reusing the buffer for a taller image (H2=8 > H1=4) must not underflow.
  cfg.options.flip = 0;
  EXPECT_EQ(WebPDecode(webp8.data(), webp8.size(), &cfg), VP8_STATUS_OK);
  for (size_t i = 0; i < 512; ++i) {
    ASSERT_EQ(backing[i], 0x55) << "Buffer underflow at canary byte " << i;
  }
}

TEST(WebPDec, DecodeIntoRestoresExternalFlipBufferOnLosslessFailure) {
  // Truncated VP8L passes VP8LDecodeHeader() and WebPAllocateDecBuffer()
  // (which flips the external buffer), then fails inside VP8LDecodeImage().
  std::vector<uint8_t> bad_vp8l;
  ASSERT_NO_FATAL_FAILURE(
      MakeTruncatedLosslessVP8L(16, 8, /*cut_bytes=*/16, &bad_vp8l));

  std::vector<uint8_t> out(16 * 8 * 4, 0x55);
  WebPDecoderConfig cfg;
  ASSERT_TRUE(WebPInitDecoderConfig(&cfg));
  cfg.output.colorspace = MODE_RGBA;
  cfg.output.is_external_memory = 1;
  cfg.output.u.RGBA.rgba = out.data();
  cfg.output.u.RGBA.stride = 64;
  cfg.output.u.RGBA.size = out.size();
  cfg.options.flip = 1;

  EXPECT_EQ(WebPDecode(bad_vp8l.data(), bad_vp8l.size(), &cfg),
            VP8_STATUS_BITSTREAM_ERROR);
  EXPECT_EQ(cfg.output.u.RGBA.rgba, out.data());
  EXPECT_EQ(cfg.output.u.RGBA.stride, 64);
}

TEST(WebPDec, DecodeIntoDoesNotFlipExternalBufferWhenAllocateFails) {
  // Undersized external buffer fails inside WebPAllocateDecBuffer() before
  // flipping; DecodeInto() must leave the caller's pointer and stride intact.
  std::vector<uint8_t> rgba(16 * 4 * 4, 0xaa);
  uint8_t* raw_lossy = nullptr;
  const size_t sz_lossy =
      WebPEncodeRGBA(rgba.data(), 16, 4, 64, 80.f, &raw_lossy);
  ASSERT_GT(sz_lossy, 0u);
  uint8_t* raw_lossless = nullptr;
  const size_t sz_lossless =
      WebPEncodeLosslessRGBA(rgba.data(), 16, 4, 64, &raw_lossless);
  ASSERT_GT(sz_lossless, 0u);

  std::vector<uint8_t> small_out(64, 0x33);
  struct EncodedInput {
    const uint8_t* data;
    size_t size;
  };
  const std::array<EncodedInput, 2> inputs = {
      {{raw_lossy, sz_lossy}, {raw_lossless, sz_lossless}}};
  for (const auto& input : inputs) {
    WebPDecoderConfig cfg;
    ASSERT_TRUE(WebPInitDecoderConfig(&cfg));
    cfg.output.colorspace = MODE_RGBA;
    cfg.output.is_external_memory = 1;
    cfg.output.u.RGBA.rgba = small_out.data();
    cfg.output.u.RGBA.stride = 64;
    cfg.output.u.RGBA.size = small_out.size();  // Too small for 16x4 RGBA.
    cfg.options.flip = 1;

    EXPECT_EQ(WebPDecode(input.data, input.size, &cfg),
              VP8_STATUS_INVALID_PARAM);
    EXPECT_EQ(cfg.output.u.RGBA.rgba, small_out.data());
    EXPECT_EQ(cfg.output.u.RGBA.stride, 64);
  }

  WebPFree(raw_lossy);
  WebPFree(raw_lossless);
}

TEST(WebPDec, DecodeIntoRestoresExternalYuvFlipBufferOnFailure) {
  std::vector<uint8_t> bad4;
  ASSERT_NO_FATAL_FAILURE(MakeTruncatedLossyVP8(16, 4, /*cut_bytes=*/4, &bad4));

  std::vector<uint8_t> y_buf(16 * 8, 0x11);
  std::vector<uint8_t> u_buf(8 * 4, 0x22);
  std::vector<uint8_t> v_buf(8 * 4, 0x33);
  std::vector<uint8_t> a_buf(16 * 8, 0x44);

  WebPDecoderConfig cfg;
  ASSERT_TRUE(WebPInitDecoderConfig(&cfg));
  cfg.output.colorspace = MODE_YUVA;
  cfg.output.is_external_memory = 1;
  cfg.output.u.YUVA.y = y_buf.data();
  cfg.output.u.YUVA.u = u_buf.data();
  cfg.output.u.YUVA.v = v_buf.data();
  cfg.output.u.YUVA.a = a_buf.data();
  cfg.output.u.YUVA.y_stride = 16;
  cfg.output.u.YUVA.u_stride = 8;
  cfg.output.u.YUVA.v_stride = 8;
  cfg.output.u.YUVA.a_stride = 16;
  cfg.output.u.YUVA.y_size = y_buf.size();
  cfg.output.u.YUVA.u_size = u_buf.size();
  cfg.output.u.YUVA.v_size = v_buf.size();
  cfg.output.u.YUVA.a_size = a_buf.size();
  cfg.options.flip = 1;

  EXPECT_NE(WebPDecode(bad4.data(), bad4.size(), &cfg), VP8_STATUS_OK);
  EXPECT_EQ(cfg.output.u.YUVA.y, y_buf.data());
  EXPECT_EQ(cfg.output.u.YUVA.u, u_buf.data());
  EXPECT_EQ(cfg.output.u.YUVA.v, v_buf.data());
  EXPECT_EQ(cfg.output.u.YUVA.a, a_buf.data());
  EXPECT_EQ(cfg.output.u.YUVA.y_stride, 16);
  EXPECT_EQ(cfg.output.u.YUVA.u_stride, 8);
  EXPECT_EQ(cfg.output.u.YUVA.v_stride, 8);
  EXPECT_EQ(cfg.output.u.YUVA.a_stride, 16);
}

TEST(WebPDec, ThreadedLossyTruncatedWithAlphaNoRaceOrCrash) {
  // >=512px wide lossy + alpha image exercises mt_method=2 (worker thread
  // running FinishRow + VP8DecompressAlphaRows while main thread hits EOF in
  // ParseFrame).
  const int w = 512;
  const int h = 64;
  std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
  for (size_t i = 0; i < rgba.size(); ++i) {
    rgba[i] = static_cast<uint8_t>((i * 41 + (i / 4) * 17 + 7) & 0xff);
  }
  uint8_t* raw = nullptr;
  const size_t sz = WebPEncodeRGBA(rgba.data(), w, h, w * 4, 70.f, &raw);
  ASSERT_NE(raw, nullptr);
  ASSERT_GT(sz, 128u);

  // Locate the trailing "VP8 " chunk inside the extended WebP container
  // (RIFF + VP8X + ALPH + VP8 ) so we can truncate its payload while keeping
  // the RIFF and VP8 chunk sizes consistent for ParseRIFF().
  size_t vp8_off = 0;
  uint32_t vp8_sz = 0;
  size_t alph_off = 0;
  uint32_t alph_sz = 0;
  for (size_t pos = 12; pos + 8 <= sz;) {
    const uint32_t csz = ReadLE32(raw + pos + 4);
    if (raw[pos] == 'V' && raw[pos + 1] == 'P' && raw[pos + 2] == '8' &&
        raw[pos + 3] == ' ') {
      vp8_off = pos;
      vp8_sz = csz;
      break;
    }
    if (raw[pos] == 'A' && raw[pos + 1] == 'L' && raw[pos + 2] == 'P' &&
        raw[pos + 3] == 'H') {
      alph_off = pos;
      alph_sz = csz;
    }
    pos += 8 + csz + (csz & 1);
  }
  ASSERT_GT(vp8_off, 12u);
  ASSERT_GT(vp8_sz, 64u);
  ASSERT_GT(alph_off, 12u);
  ASSERT_GT(alph_sz, 16u);

  // Truncate near the tail of the VP8 chunk so earlier macroblock rows
  // complete and launch the MT worker thread (mt_method=2) before ParseFrame()
  // hits premature EOF on a subsequent row.
  for (int iter = 0; iter < 8; ++iter) {
    const uint32_t cut = 16u + static_cast<uint32_t>(iter * 32);
    if (cut + 64u >= vp8_sz) break;
    const uint32_t new_vp8_sz = vp8_sz - cut;
    std::vector<uint8_t> bad(raw, raw + vp8_off + 8 + new_vp8_sz);
    if (new_vp8_sz & 1) {
      bad.push_back(0);
    }
    WriteLE32(bad.data() + 4, static_cast<uint32_t>(bad.size() - 8));
    WriteLE32(bad.data() + vp8_off + 4, new_vp8_sz);

    // On odd iterations, also corrupt the tail of the ALPH payload so the
    // worker thread can hit VP8SetError() concurrently with ParseFrame() EOF.
    if ((iter & 1) != 0) {
      bad[alph_off + 8 + alph_sz / 2] ^= 0xff;
    }

    WebPDecoderConfig cfg;
    ASSERT_TRUE(WebPInitDecoderConfig(&cfg));
    cfg.output.colorspace = MODE_RGBA;
    cfg.options.use_threads = 1;
    const VP8StatusCode st = WebPDecode(bad.data(), bad.size(), &cfg);
    if ((iter & 1) == 0) {
      EXPECT_EQ(st, VP8_STATUS_NOT_ENOUGH_DATA);
    } else {
      EXPECT_TRUE(st == VP8_STATUS_NOT_ENOUGH_DATA ||
                  st == VP8_STATUS_BITSTREAM_ERROR ||
                  st == VP8_STATUS_USER_ABORT);
    }
    WebPFreeDecBuffer(&cfg.output);
  }
  WebPFree(raw);
}

TEST(WebPDec, CheckDecBufferRejectsInvalidStridesAndAddressUnderflow) {
  std::vector<uint8_t> img(4 * 4 * 4, 0xcc);
  uint8_t* raw = nullptr;
  const size_t sz = WebPEncodeLosslessRGBA(img.data(), 4, 4, 16, &raw);
  ASSERT_GT(sz, 0u);

  std::vector<uint8_t> out(64);
  // INT_MIN stride must be rejected.
  EXPECT_EQ(WebPDecodeRGBAInto(raw, sz, out.data(), out.size(),
                               std::numeric_limits<int>::min()),
            nullptr);
  // Undersized stride must be rejected.
  EXPECT_EQ(WebPDecodeRGBAInto(raw, sz, out.data(), out.size(), 12), nullptr);
  // Negative-stride address underflow: total_bytes (64) <= buf_size (64),
  // but ptr (16) <= row_span (3 * 16 = 48). Rejected before any write.
  EXPECT_EQ(WebPDecodeRGBAInto(
                raw, sz, reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(16)),
                64, -16),
            nullptr);
  // Positive-stride address wraparound: total_bytes (64) <= buf_size (64),
  // but ptr + total_bytes exceeds addressable space. Rejected before any write.
#if defined(__aarch64__) || defined(_M_ARM64)
  constexpr uintptr_t kAddrMax = (uintptr_t{1} << 56) - 1;
#else
  constexpr uintptr_t kAddrMax = std::numeric_limits<uintptr_t>::max();
#endif
  EXPECT_EQ(WebPDecodeRGBAInto(
                raw, sz, reinterpret_cast<uint8_t*>(kAddrMax - 16), 64, 16),
            nullptr);
  // On 32-bit platforms where PTRDIFF_MAX < SIZE_MAX, verify CheckPlaneBounds()
  // rejects row_span > WEBP_PTRDIFF_MAX even when total_bytes <= buf_size.
  if (sizeof(ptrdiff_t) == 4) {
    std::vector<uint8_t> img3(4 * 3 * 4, 0xdd);
    uint8_t* raw3 = nullptr;
    const size_t sz3 = WebPEncodeLosslessRGBA(img3.data(), 4, 3, 16, &raw3);
    ASSERT_GT(sz3, 0u);
    EXPECT_EQ(WebPDecodeRGBAInto(raw3, sz3, out.data(),
                                 std::numeric_limits<size_t>::max(), 1 << 30),
              nullptr);
    WebPFree(raw3);
  }
  // Valid negative (flipped) stride must still succeed.
  EXPECT_NE(WebPDecodeRGBAInto(raw, sz, out.data() + 3 * 16, out.size(), -16),
            nullptr);

  WebPFree(raw);
}

std::vector<uint8_t> EncodeTestPattern(int width, int height, bool lossless) {
  std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
  for (size_t i = 0; i < rgba.size(); ++i) {
    rgba[i] = static_cast<uint8_t>((i * 7 + (i / 4) * 13) & 0xff);
  }
  uint8_t* raw = nullptr;
  const size_t sz =
      lossless
          ? WebPEncodeLosslessRGBA(rgba.data(), width, height, width * 4, &raw)
          : WebPEncodeRGBA(rgba.data(), width, height, width * 4, 80.f, &raw);
  if (raw == nullptr || sz == 0) return {};
  std::vector<uint8_t> out(raw, raw + sz);
  WebPFree(raw);
  return out;
}

void ExpectDecodedBufferMatches(const WebPDecBuffer& actual,
                                const WebPDecBuffer& expected) {
  ASSERT_EQ(actual.colorspace, expected.colorspace);
  ASSERT_EQ(actual.width, expected.width);
  ASSERT_EQ(actual.height, expected.height);
  if (WebPIsRGBMode(actual.colorspace)) {
    const WebPRGBABuffer& a = actual.u.RGBA;
    const WebPRGBABuffer& e = expected.u.RGBA;
    ASSERT_NE(a.rgba, nullptr);
    ASSERT_EQ(a.stride, e.stride);
    ASSERT_EQ(a.size, e.size);
    EXPECT_TRUE(std::equal(a.rgba, a.rgba + a.size, e.rgba));
  } else {
    const WebPYUVABuffer& a = actual.u.YUVA;
    const WebPYUVABuffer& e = expected.u.YUVA;
    ASSERT_NE(a.y, nullptr);
    ASSERT_NE(a.u, nullptr);
    ASSERT_NE(a.v, nullptr);
    ASSERT_EQ(a.y_stride, e.y_stride);
    ASSERT_EQ(a.u_stride, e.u_stride);
    ASSERT_EQ(a.v_stride, e.v_stride);
    ASSERT_EQ(a.y_size, e.y_size);
    ASSERT_EQ(a.u_size, e.u_size);
    ASSERT_EQ(a.v_size, e.v_size);
    EXPECT_TRUE(std::equal(a.y, a.y + a.y_size, e.y));
    EXPECT_TRUE(std::equal(a.u, a.u + a.u_size, e.u));
    EXPECT_TRUE(std::equal(a.v, a.v + a.v_size, e.v));
    if (actual.colorspace == MODE_YUVA) {
      ASSERT_NE(a.a, nullptr);
      ASSERT_EQ(a.a_stride, e.a_stride);
      ASSERT_EQ(a.a_size, e.a_size);
      EXPECT_TRUE(std::equal(a.a, a.a + a.a_size, e.a));
    } else {
      EXPECT_EQ(a.a, nullptr);
      EXPECT_EQ(a.a_stride, 0);
      EXPECT_EQ(a.a_size, 0u);
    }
  }
}

TEST(WebPDec, ReuseConfigAcrossColorspacesWithoutFree) {
  struct ImageSpec {
    int width;
    int height;
    bool lossless;
  };
  static constexpr std::array<ImageSpec, 4> kImages = {{
      {3, 3, false},
      {3, 3, true},
      {100, 37, false},
      {64, 64, true},
  }};

  for (const ImageSpec& spec : kImages) {
    const std::vector<uint8_t> webp =
        EncodeTestPattern(spec.width, spec.height, spec.lossless);
    ASSERT_FALSE(webp.empty());

    // Precompute fresh reference decodes for every colorspace.
    std::array<WebPDecoderConfig, MODE_LAST> refs;
    for (int csp = MODE_RGB; csp < MODE_LAST; ++csp) {
      ASSERT_TRUE(WebPInitDecoderConfig(&refs[csp]));
      refs[csp].output.colorspace = static_cast<WEBP_CSP_MODE>(csp);
      ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &refs[csp]),
                VP8_STATUS_OK);
    }

    for (int first = MODE_RGB; first < MODE_LAST; ++first) {
      for (int second = MODE_RGB; second < MODE_LAST; ++second) {
        WebPDecoderConfig config;
        ASSERT_TRUE(WebPInitDecoderConfig(&config));
        config.output.colorspace = static_cast<WEBP_CSP_MODE>(first);
        ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &config), VP8_STATUS_OK);

        // Reuse the same config with another colorspace without freeing
        // config.output in between.
        config.output.colorspace = static_cast<WEBP_CSP_MODE>(second);
        ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &config), VP8_STATUS_OK)
            << "first=" << first << " second=" << second
            << " size=" << spec.width << "x" << spec.height
            << " lossless=" << spec.lossless;
        ExpectDecodedBufferMatches(config.output, refs[second].output);
        WebPFreeDecBuffer(&config.output);
      }
    }

    for (WebPDecoderConfig& ref : refs) {
      WebPFreeDecBuffer(&ref.output);
    }
  }
}

TEST(WebPDec, ReuseConfigAcrossDimensionsAndIncrementalDecode) {
  const std::vector<uint8_t> small_webp = EncodeTestPattern(3, 3, false);
  const std::vector<uint8_t> large_webp = EncodeTestPattern(100, 37, true);
  ASSERT_FALSE(small_webp.empty());
  ASSERT_FALSE(large_webp.empty());

  auto decode_ref = [](const std::vector<uint8_t>& data, WEBP_CSP_MODE mode,
                       int flip, WebPDecoderConfig* ref) {
    ASSERT_TRUE(WebPInitDecoderConfig(ref));
    ref->output.colorspace = mode;
    ref->options.flip = flip;
    ASSERT_EQ(WebPDecode(data.data(), data.size(), ref), VP8_STATUS_OK);
  };

  WebPDecoderConfig ref_large_rgba, ref_small_yuv, ref_large_yuva;
  ASSERT_NO_FATAL_FAILURE(
      decode_ref(large_webp, MODE_RGBA, /*flip=*/0, &ref_large_rgba));
  ASSERT_NO_FATAL_FAILURE(
      decode_ref(small_webp, MODE_YUV, /*flip=*/1, &ref_small_yuv));
  ASSERT_NO_FATAL_FAILURE(
      decode_ref(large_webp, MODE_YUVA, /*flip=*/0, &ref_large_yuva));

  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));

  // Start with a small YUVA decode (with flip=1).
  config.output.colorspace = MODE_YUVA;
  config.options.flip = 1;
  ASSERT_EQ(WebPDecode(small_webp.data(), small_webp.size(), &config),
            VP8_STATUS_OK);

  // Switch to a larger RGBA incremental decode (WebPIAppend) without calling
  // WebPFreeDecBuffer().
  config.output.colorspace = MODE_RGBA;
  config.options.flip = 0;
  WebPIDecoder* idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);
  EXPECT_EQ(WebPIAppend(idec, large_webp.data(), large_webp.size()),
            VP8_STATUS_OK);
  WebPIDelete(idec);
  ExpectDecodedBufferMatches(config.output, ref_large_rgba.output);

  // Switch back to a smaller MODE_YUV incremental decode (WebPIUpdate, flip=1)
  // without freeing.
  config.output.colorspace = MODE_YUV;
  config.options.flip = 1;
  idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);
  EXPECT_EQ(WebPIUpdate(idec, small_webp.data(), small_webp.size()),
            VP8_STATUS_OK);
  WebPIDelete(idec);
  ExpectDecodedBufferMatches(config.output, ref_small_yuv.output);

  // Grow back to large MODE_YUVA without freeing.
  config.output.colorspace = MODE_YUVA;
  config.options.flip = 0;
  ASSERT_EQ(WebPDecode(large_webp.data(), large_webp.size(), &config),
            VP8_STATUS_OK);
  ExpectDecodedBufferMatches(config.output, ref_large_yuva.output);

  // An invalid decode in between must not leak or corrupt subsequent reuse.
  config.output.colorspace = MODE_LAST;
  EXPECT_EQ(WebPDecode(small_webp.data(), small_webp.size(), &config),
            VP8_STATUS_INVALID_PARAM);
  config.output.colorspace = MODE_RGBA;
  ASSERT_EQ(WebPDecode(large_webp.data(), large_webp.size(), &config),
            VP8_STATUS_OK);
  ExpectDecodedBufferMatches(config.output, ref_large_rgba.output);

  // Explicitly free after MODE_YUVA, then decode MODE_YUV: stale alpha pointer
  // must be cleared.
  config.output.colorspace = MODE_YUVA;
  ASSERT_EQ(WebPDecode(large_webp.data(), large_webp.size(), &config),
            VP8_STATUS_OK);
  ASSERT_NE(config.output.u.YUVA.a, nullptr);
  WebPFreeDecBuffer(&config.output);
  config.output.colorspace = MODE_YUV;
  config.options.flip = 1;
  ASSERT_EQ(WebPDecode(small_webp.data(), small_webp.size(), &config),
            VP8_STATUS_OK);
  ExpectDecodedBufferMatches(config.output, ref_small_yuv.output);

  WebPFreeDecBuffer(&config.output);
  WebPFreeDecBuffer(&ref_large_rgba.output);
  WebPFreeDecBuffer(&ref_small_yuv.output);
  WebPFreeDecBuffer(&ref_large_yuva.output);
}

}  // namespace
