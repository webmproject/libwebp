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

#include "gtest/gtest.h"
#include "src/webp/decode.h"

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

}  // namespace
