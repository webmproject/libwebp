// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <memory>

#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/demux.h"
#include "src/webp/encode.h"
#include "src/webp/mux.h"
#include "src/webp/mux_types.h"
#include "tests/file_utils.h"

using testing::LoadPicture;

namespace {

void ModifyPixels(WebPPicture* const p, int x, int y, int width, int height,
                  int value_offset) {
  for (int j = 0; j < height; ++j) {
    for (int i = 0; i < width; ++i) {
      // uint32_t ARGB is BGRA in little endian uint8_t.
      uint8_t* const bgra = reinterpret_cast<uint8_t*>(
          &p->argb[(y + j) * p->argb_stride + (x + i)]);
      ASSERT_EQ(bgra[3], 255)
          << "Expected opaque pixel at " << x + i << ", " << y + j;
      bgra[2] = (bgra[2] + value_offset) % 256;
      bgra[1] = (bgra[1] + value_offset) % 256;
      bgra[0] = (bgra[0] + value_offset) % 256;
    }
  }
}

// Regression test for cumulative sub-frame error carryover across frames.
TEST(AnimCarryoverTest, Simple) {
  WebPAnimEncoderOptions anim_config;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&anim_config));
  anim_config.minimize_size = 1;  // No keyframe past the first frame.

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 0;
  config.quality = 75;
  const int kMaxToleratedDiff = 4;  // QualityToMaxDiff(75) is 5.
  // Fade an area in the middle of the animated image by 200 over time.
  const int kNumFrames = 200 / kMaxToleratedDiff;
  const int kDurationMs = 25;

  WebPPicture p;
  ASSERT_TRUE(LoadPicture("lossy_extreme_probabilities.webp", &p));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> p_releaser(
      &p, WebPPictureFree);
  ASSERT_TRUE(WebPPictureCrop(&p, 0, 0, 280, 400));

  std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(p.width, p.height, &anim_config),
      WebPAnimEncoderDelete);
  ASSERT_TRUE(enc != nullptr);

  const int kX = 80, kY = 240, kWidth = 30, kHeight = 40;

  for (int i = 0; i < kNumFrames; ++i) {
    if (i > 0) {
      // Strongly modify some pixels to ensure they are not missed by
      // FlattenSimilarBlocks(). Leave some untouched room around the sub frame
      // to make sure a keyframe is not the best candidate.
      ModifyPixels(&p, 70, 100, 5, 5, kMaxToleratedDiff * 10);
      ModifyPixels(&p, 210, 300, 5, 5, kMaxToleratedDiff * 10);

      // Slightly darken an area in the center over time.
      ModifyPixels(&p, kX, kY, kWidth, kHeight, 256 - kMaxToleratedDiff);
    }

    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &p, i * kDurationMs, &config));
  }
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, kNumFrames * kDurationMs,
                                 nullptr));

  WebPData webp_data;
  WebPDataInit(&webp_data);
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &webp_data));
  std::unique_ptr<WebPData, decltype(&WebPDataClear)> webp_data_releaser(
      &webp_data, WebPDataClear);

  // Decode and check.
  WebPAnimDecoderOptions dec_options;
  ASSERT_TRUE(WebPAnimDecoderOptionsInit(&dec_options));
  dec_options.color_mode = MODE_BGRA;  // ARGB in little endian.
  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, &dec_options), WebPAnimDecoderDelete);
  ASSERT_TRUE(dec != nullptr);

  WebPAnimInfo anim_info;
  ASSERT_TRUE(WebPAnimDecoderGetInfo(dec.get(), &anim_info));
  EXPECT_EQ(anim_info.frame_count, kNumFrames);
  EXPECT_EQ(anim_info.canvas_width, p.width);
  EXPECT_EQ(anim_info.canvas_height, p.height);

  uint8_t* canvas = nullptr;
  for (int i = 0; i < kNumFrames; ++i) {
    int timestamp;
    ASSERT_TRUE(WebPAnimDecoderGetNext(dec.get(), &canvas, &timestamp));
    EXPECT_EQ(timestamp, (i + 1) * kDurationMs);
  }
  EXPECT_FALSE(WebPAnimDecoderHasMoreFrames(dec.get()));

  // Compare one pixel in the middle of the fading area in the last frame.
  const uint8_t* const p_bgra = reinterpret_cast<uint8_t*>(
      p.argb + ((kY + kHeight / 2) * p.argb_stride + kX + kWidth / 2));
  const uint8_t* const canvas_bgra =
      canvas +
      ((kY + kHeight / 2) * anim_info.canvas_width + kX + kWidth / 2) * 4;
  // Alpha should be fully opaque everywhere.
  ASSERT_EQ(canvas_bgra[3], p_bgra[3]);
  // RGB should not be completely off compared to the original image despite
  // the lossy compression.
  EXPECT_NEAR(canvas_bgra[2], p_bgra[2], kMaxToleratedDiff * 20);
  EXPECT_NEAR(canvas_bgra[1], p_bgra[1], kMaxToleratedDiff * 20);
  EXPECT_NEAR(canvas_bgra[0], p_bgra[0], kMaxToleratedDiff * 20);
}

// Make sure the canvas carryover mechanism does not keep consecutive identical
// frames to be merged into one.
TEST(AnimCarryoverTest, CarryoverDoesNotTriggerForTinyBackAndForthChanges) {
  WebPAnimEncoderOptions anim_config;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&anim_config));
  anim_config.minimize_size = 1;  // No keyframe past the first frame.

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 0;
  config.quality = 75;
  const int kMaxToleratedDiff = 4;  // QualityToMaxDiff(75) is 5.
  const int kNumFrames = 200 / kMaxToleratedDiff;
  const int kDurationMs = 25;

  WebPPicture p;
  ASSERT_TRUE(LoadPicture("lossy_extreme_probabilities.webp", &p));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> p_releaser(
      &p, WebPPictureFree);
  ASSERT_TRUE(WebPPictureCrop(&p, 0, 0, 280, 400));

  std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(p.width, p.height, &anim_config),
      WebPAnimEncoderDelete);
  ASSERT_TRUE(enc != nullptr);

  for (int i = 0; i < kNumFrames; ++i) {
    // Change back and forth within the tolerated pixel value difference.
    ModifyPixels(&p, 70, 100, 5, 5,
                 i % 2 ? kMaxToleratedDiff / 2 : (256 - kMaxToleratedDiff / 2));
    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &p, i * kDurationMs, &config));
  }
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, kNumFrames * kDurationMs,
                                 nullptr));

  WebPData webp_data;
  WebPDataInit(&webp_data);
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &webp_data));
  std::unique_ptr<WebPData, decltype(&WebPDataClear)> webp_data_releaser(
      &webp_data, WebPDataClear);

  // Decode and check.
  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), WebPAnimDecoderDelete);
  ASSERT_TRUE(dec != nullptr);

  WebPAnimInfo anim_info;
  ASSERT_TRUE(WebPAnimDecoderGetInfo(dec.get(), &anim_info));
  EXPECT_EQ(anim_info.canvas_width, p.width);
  EXPECT_EQ(anim_info.canvas_height, p.height);
  // All frames should be merged into one.
  EXPECT_EQ(anim_info.frame_count, 1);
}

}  // namespace
