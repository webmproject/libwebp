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

}  // namespace
