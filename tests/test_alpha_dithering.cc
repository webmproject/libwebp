// Copyright 2018 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Test for alpha dithering with greater radius than width
// heap-buffer-overflow in ApplyFilter, quant_levels_dec_utils.c (asan)
// Found by https://bugs.chromium.org/p/oss-fuzz/issues/detail?id=9105

#include <cstdint>

#include "absl/cleanup/cleanup.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"

//-----------------------------------------------------------------------------

namespace {

constexpr uint8_t kBugOssFuzz9105[] = {
    0x41, 0x4c, 0x50, 0x48, 0x09, 0x00, 0x00, 0x00, 0x10, 0x20,
    0x20, 0x20, 0xff, 0xff, 0x20, 0x00, 0xff, 0x20, 0x56, 0x50,
    0x38, 0x20, 0xd6, 0xff, 0xff, 0xff, 0x74, 0x01, 0x00, 0x9d,
    0x01, 0x2a, 0x02, 0x00, 0x04, 0x00, 0x04, 0x00, 0xff, 0x20,
    0x00, 0x20, 0xff, 0x00, 0x20, 0x20, 0xff, 0x00, 0xff, 0xff,
};

TEST(TestAlphaDithering, TestHeapBufferOverflow) {
  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  const auto config_cleaner =
      absl::MakeCleanup([&config]() { WebPFreeDecBuffer(&config.output); });

  config.input.width = 2;
  config.input.height = 4;
  config.input.has_alpha = 1;
  config.input.format = 1;

  config.options.dithering_strength = 0;
  config.options.alpha_dithering_strength = 57;

  EXPECT_TRUE(WebPValidateDecoderConfig(&config));

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);

  ASSERT_EQ(WebPIAppend(idec, kBugOssFuzz9105, sizeof(kBugOssFuzz9105)),
            VP8_STATUS_OK);

  WebPIDelete(idec);
}

// The filtered area starts at 'crop_left' in the alpha plane: its last row ends
// before a full stride.
TEST(TestAlphaDithering, TestCropLeft) {
  constexpr int kSize = 40;
  WebPConfig enc_config;
  ASSERT_TRUE(WebPConfigInit(&enc_config));
  enc_config.exact = 1;
  // Alpha dithering only applies to files with reduced alpha levels.
  enc_config.alpha_quality = 50;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  WebPMemoryWriter writer;
  WebPMemoryWriterInit(&writer);
  const auto enc_cleaner = absl::MakeCleanup([&pic, &writer]() {
    WebPPictureFree(&pic);
    WebPMemoryWriterClear(&writer);
  });
  pic.use_argb = 1;
  pic.width = kSize;
  pic.height = kSize;
  pic.writer = WebPMemoryWrite;
  pic.custom_ptr = &writer;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      const uint32_t alpha = ((x + y) / 8) * 20;
      pic.argb[y * pic.argb_stride + x] = (alpha << 24) | 0x406080u;
    }
  }
  ASSERT_TRUE(WebPEncode(&enc_config, &pic));

  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  config.options.alpha_dithering_strength = 100;
  config.options.use_cropping = 1;
  config.options.crop_left = 18;
  config.options.crop_top = 6;
  config.options.crop_width = 22;
  config.options.crop_height = kSize - 6;
  EXPECT_EQ(WebPDecode(writer.mem, writer.size, &config), VP8_STATUS_OK);
  WebPFreeDecBuffer(&config.output);
}

}  // namespace
