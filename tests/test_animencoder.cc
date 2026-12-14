// Copyright 2014 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: urvang@google.com (Urvang Joshi)

#include <climits>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#include "absl/log/check.h"
#include "absl/random/random.h"
#include "absl/strings/str_format.h"
#include "gtest/gtest.h"
#include "src/mux/animi.h"
#include "src/webp/demux.h"
#include "src/webp/encode.h"
#include "src/webp/format_constants.h"
#include "src/webp/mux.h"
#include "src/webp/mux_types.h"
#include "tests/fuzzer/img_alpha.h"
#include "tests/test_utils.h"

namespace {

// We'll report an error at some predefined frame during anim creation
static const int kStopFrame = 2;
static int AbortHook(int percent, const WebPPicture* const picture) {
  const int frame_num = *static_cast<const int*>(picture->user_data);
  return (percent > 50 && frame_num == kStopFrame) ? 0 : 1;
}

static int AbortOnSecondCandidateHook(int percent,
                                      const WebPPicture* const picture) {
  int* const candidate_calls = static_cast<int*>(picture->user_data);
  if (percent == 100) ++(*candidate_calls);
  // Let the first candidate (lossless) finish, then abort during the second
  // candidate (lossy) within the same SetFrame() call.
  return (*candidate_calls >= 1 && percent < 100) ? 0 : 1;
}

uint32_t MakeARGB(uint8_t alpha, uint8_t red, uint8_t green, uint8_t blue) {
  return (static_cast<uint32_t>(alpha) << 24) |
         (static_cast<uint32_t>(red) << 16) |
         (static_cast<uint32_t>(green) << 8) | blue;
}

void FillRectARGB(WebPPicture* const pic, int x_offset, int y_offset, int width,
                  int height, uint32_t argb) {
  for (int y = y_offset; y < y_offset + height; ++y) {
    for (int x = x_offset; x < x_offset + width; ++x) {
      pic->argb[y * pic->argb_stride + x] = argb;
    }
  }
}

}  // namespace

TEST(AnimEncoderAPITest, TestAbortHook) {
  const int kWidth = 30;
  const int kHeight = 20;
  const int kNumFrames = 4;
  absl::BitGen rnd;

  WebPAnimEncoder* const enc = WebPAnimEncoderNew(kWidth, kHeight, NULL);
  ASSERT_TRUE(enc != NULL);

  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));

  int num_frames_ok = 0;
  for (int n = 0; n < kNumFrames; ++n) {
    for (int k = 0; k < kWidth * kHeight; ++k) {
      pic.argb[k] = absl::Uniform<uint64_t>(rnd) & 0xffffffffu;
    }
    pic.progress_hook = AbortHook;
    pic.user_data = &n;
    if (!WebPAnimEncoderAdd(enc, &pic, n * 10, &config)) {
      CHECK_EQ(pic.error_code, VP8_ENC_ERROR_USER_ABORT);
      CHECK_EQ(n, kStopFrame);
    } else {
      CHECK_EQ(pic.error_code, VP8_ENC_OK);
      ++num_frames_ok;
    }
  }
  CHECK_EQ(num_frames_ok, kNumFrames - 1);
  WebPData assembled_data;
  WebPDataInit(&assembled_data);
  EXPECT_EQ(WebPAnimEncoderAssemble(enc, &assembled_data), 1);
  WebPDataClear(&assembled_data);
  WebPAnimEncoderDelete(enc);

  // Also test aborting on the second candidate within SetFrame() when both
  // lossless and lossy candidates are evaluated (regression test for
  // double-free of best_candidate->mem on error).
  WebPAnimEncoderOptions enc_options;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&enc_options));
  enc_options.allow_mixed = 1;
  enc_options.minimize_size = 1;
  WebPAnimEncoder* const enc_mixed =
      WebPAnimEncoderNew(kWidth, kHeight, &enc_options);
  ASSERT_TRUE(enc_mixed != NULL);
  int candidate_calls = 0;
  pic.progress_hook = AbortOnSecondCandidateHook;
  pic.user_data = &candidate_calls;
  EXPECT_EQ(WebPAnimEncoderAdd(enc_mixed, &pic, 0, &config), 0);
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_USER_ABORT);
  // Recover and add the frame without aborting, then assemble.
  pic.progress_hook = NULL;
  EXPECT_EQ(WebPAnimEncoderAdd(enc_mixed, &pic, 0, &config), 1);
  EXPECT_EQ(WebPAnimEncoderAssemble(enc_mixed, &assembled_data), 1);
  WebPDataClear(&assembled_data);
  WebPAnimEncoderDelete(enc_mixed);

  WebPPictureFree(&pic);
}

TEST(AnimEncoderAPITest, CustomChunk) {
  const int kWidth = 30;
  const int kHeight = 20;

  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  memset(pic.argb, 0, kWidth * kHeight * sizeof(pic.argb[0]));

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));

  for (int copy_data = 0; copy_data <= 1; ++copy_data) {
    WebPAnimEncoder* const enc = WebPAnimEncoderNew(kWidth, kHeight, NULL);
    ASSERT_NE(enc, nullptr);
    EXPECT_EQ(WebPAnimEncoderAdd(enc, &pic, 0, &config), 1);

    uint8_t chunk_data[] = {'d', 'a', 't', 'a'};
    const WebPData test_chunk = {chunk_data, sizeof(chunk_data)};
    EXPECT_EQ(WebPAnimEncoderSetChunk(enc, "TEST", &test_chunk, copy_data),
              WEBP_MUX_OK);
    // Make sure the chunk can be updated.
    chunk_data[0] = 'D';
    EXPECT_EQ(WebPAnimEncoderSetChunk(enc, "TEST", &test_chunk, copy_data),
              WEBP_MUX_OK);
    WebPData webp_data;
    EXPECT_EQ(WebPAnimEncoderGetChunk(enc, "TEST", &webp_data), WEBP_MUX_OK);
    EXPECT_EQ(webp_data.size, test_chunk.size);
    EXPECT_EQ(memcmp(webp_data.bytes, test_chunk.bytes, test_chunk.size), 0);
    EXPECT_EQ(WebPAnimEncoderDeleteChunk(enc, "TEST"), WEBP_MUX_OK);
    EXPECT_EQ(WebPAnimEncoderDeleteChunk(enc, "TEST"), WEBP_MUX_NOT_FOUND);

    EXPECT_EQ(WebPAnimEncoderSetChunk(enc, "TEST", &test_chunk, copy_data),
              WEBP_MUX_OK);

    EXPECT_EQ(WebPAnimEncoderAssemble(enc, &webp_data), 1);

    WebPDemuxer* demux = WebPDemux(&webp_data);
    ASSERT_NE(demux, nullptr);
    WebPChunkIterator chunk_iter;
    EXPECT_EQ(WebPDemuxGetChunk(demux, "TEST", 1, &chunk_iter), 1);
    EXPECT_EQ(chunk_iter.num_chunks, 1);
    EXPECT_EQ(chunk_iter.chunk.size, test_chunk.size);
    EXPECT_EQ(memcmp(chunk_iter.chunk.bytes, test_chunk.bytes, test_chunk.size),
              0);
    WebPDemuxReleaseChunkIterator(&chunk_iter);
    WebPDemuxDelete(demux);

    WebPDataClear(&webp_data);
    WebPAnimEncoderDelete(enc);
  }

  WebPPictureFree(&pic);
}

TEST(AnimEncoderAPITest, InvalidParams) {
  const int width = 49;
  const int height = 99;
  const int timestamp = 71;

  // Initialize some valid objects.
  WebPAnimEncoderOptions enc_options;
  WebPPicture frame;
  CHECK(WebPPictureInit(&frame));
  frame.width = width;
  frame.height = height;
  frame.use_argb = 1;
  FillRandom(&frame, 0);

  {
    WebPAnimEncoder* const enc = WebPAnimEncoderNew(width, height, NULL);
    CHECK(enc != nullptr);
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc));

    // Test NULL and invalid parameters.
    EXPECT_EQ(0, WebPAnimEncoderOptionsInitInternal(&enc_options, 0x0001));
    EXPECT_EQ(0, WebPAnimEncoderOptionsInit(NULL));
    EXPECT_EQ(NULL, WebPAnimEncoderNewInternal(width, height, NULL, 0x0001));
    EXPECT_EQ(NULL, WebPAnimEncoderNew(0, height, NULL));
    EXPECT_EQ(NULL, WebPAnimEncoderNew(width, -1, NULL));
    EXPECT_EQ(NULL, WebPAnimEncoderNew(1 << 16, 1 << 16, NULL));

    EXPECT_EQ(0, WebPAnimEncoderAdd(NULL, &frame, timestamp, NULL));

    EXPECT_EQ(NULL, WebPAnimEncoderGetError(NULL));

    {
      // Frame with wrong dimensions different from the one specified in New().
      WebPPicture wrong_sized_frame;
      CHECK(WebPPictureInit(&wrong_sized_frame));
      wrong_sized_frame.width = width - 1;
      wrong_sized_frame.height = height;
      wrong_sized_frame.use_argb = 1;
      CHECK(WebPPictureAlloc(
          &wrong_sized_frame));  // don't initialize to anything!
      EXPECT_EQ(0,
                WebPAnimEncoderAdd(enc, &wrong_sized_frame, timestamp, NULL));
      EXPECT_STREQ("ERROR adding frame: Invalid frame dimensions.",
                   WebPAnimEncoderGetError(enc));
      WebPPictureFree(&wrong_sized_frame);
    }

    WebPData webp_data = {NULL, 0};
    EXPECT_EQ(0, WebPAnimEncoderAssemble(NULL, &webp_data));
    EXPECT_EQ(0, WebPAnimEncoderAssemble(enc, NULL));
    EXPECT_STREQ("ERROR assembling: NULL input.", WebPAnimEncoderGetError(enc));

    EXPECT_NO_FATAL_FAILURE(WebPAnimEncoderDelete(NULL));

    for (int copy_data = 0; copy_data <= 1; ++copy_data) {
      SCOPED_TRACE(absl::StrFormat("copy_data: %d", copy_data));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(NULL, NULL, NULL, copy_data));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(enc, NULL, NULL, copy_data));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(enc, "TEST", NULL, copy_data));
      webp_data = {NULL, 0};
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(enc, "TEST", &webp_data, copy_data));
      webp_data = {NULL, 4};
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(enc, "TEST", &webp_data, copy_data));
      uint8_t data[] = {'d', 'a', 't', 'a'};
      webp_data = {data, 4};
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(NULL, "TEST", &webp_data, copy_data));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderSetChunk(enc, NULL, &webp_data, copy_data));

      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderGetChunk(NULL, NULL, NULL));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderGetChunk(NULL, "TEST", NULL));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderGetChunk(enc, "TEST", NULL));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderGetChunk(enc, NULL, &webp_data));

      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderDeleteChunk(NULL, NULL));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderDeleteChunk(enc, NULL));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPAnimEncoderDeleteChunk(NULL, "TEST"));
    }

    WebPAnimEncoderDelete(enc);
  }

  {
    // Decreasing timestamps not allowed.
    WebPAnimEncoder* const enc2 = WebPAnimEncoderNew(width, height, NULL);
    CHECK(enc2 != nullptr);
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc2));
    EXPECT_EQ(1, WebPAnimEncoderAdd(enc2, &frame, timestamp, NULL));
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc2));
    EXPECT_EQ(0, WebPAnimEncoderAdd(enc2, &frame, timestamp - 10, NULL));
    EXPECT_STREQ("ERROR adding frame: timestamps must be non-decreasing.",
                 WebPAnimEncoderGetError(enc2));
    WebPAnimEncoderDelete(enc2);
  }
  {
    // Subsequent timestamps that differ by more than MAX_DURATION not allowed.
    WebPAnimEncoder* const enc3 = WebPAnimEncoderNew(width, height, NULL);
    CHECK(enc3 != nullptr);
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc3));
    EXPECT_EQ(1, WebPAnimEncoderAdd(enc3, &frame, 0, NULL));
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc3));
    EXPECT_EQ(0, WebPAnimEncoderAdd(enc3, &frame, MAX_DURATION, NULL));
    EXPECT_STREQ("ERROR adding frame: timestamps must be non-decreasing.",
                 WebPAnimEncoderGetError(enc3));
    WebPAnimEncoderDelete(enc3);
  }
  {
    // Duplicate timestamps (implying duration = 0) are allowed.
    WebPAnimEncoder* const enc4 = WebPAnimEncoderNew(width, height, NULL);
    CHECK(enc4 != nullptr);
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc4));
    EXPECT_EQ(1, WebPAnimEncoderAdd(enc4, &frame, timestamp, NULL));
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc4));
    EXPECT_EQ(1, WebPAnimEncoderAdd(enc4, &frame, timestamp, NULL));
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc4));
    WebPAnimEncoderDelete(enc4);
  }

  {
    // Bad encoding config.
    WebPAnimEncoder* const enc5 = WebPAnimEncoderNew(width, height, NULL);
    CHECK(enc5 != nullptr);
    EXPECT_STREQ("", WebPAnimEncoderGetError(enc5));
    WebPConfig config;
    CHECK(WebPConfigInit(&config));
    config.quality = 200;
    EXPECT_EQ(0, WebPAnimEncoderAdd(enc5, &frame, timestamp, &config));
    EXPECT_STREQ("ERROR adding frame: Invalid WebPConfig.",
                 WebPAnimEncoderGetError(enc5));
    WebPAnimEncoderDelete(enc5);
  }

  WebPPictureFree(&frame);
}

TEST(AnimEncoderAPITest, AssembleWithoutAdd) {
  const int width = 49;
  const int height = 99;
  WebPData webp_data;

  WebPAnimEncoder* const enc = WebPAnimEncoderNew(width, height, NULL);
  CHECK(enc != NULL) << "Could not create WebPAnimEncoder object.\n";
  EXPECT_STREQ("", WebPAnimEncoderGetError(enc));
  EXPECT_EQ(0, WebPAnimEncoderAssemble(enc, &webp_data));
  EXPECT_STREQ("ERROR: No frames to assemble.", WebPAnimEncoderGetError(enc));
  WebPAnimEncoderDelete(enc);
}

TEST(AnimEncoderAPITest, RefineRectInvalidParams) {
  constexpr int kWidth = 32;
  constexpr int kHeight = 32;
  WebPPicture prev, curr;
  ASSERT_TRUE(WebPPictureInit(&prev));
  ASSERT_TRUE(WebPPictureInit(&curr));
  prev.width = kWidth;
  prev.height = kHeight;
  prev.use_argb = 1;
  curr.width = kWidth;
  curr.height = kHeight;
  curr.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&prev));
  ASSERT_TRUE(WebPPictureAlloc(&curr));
  memset(prev.argb, 0, kWidth * kHeight * sizeof(prev.argb[0]));
  memset(curr.argb, 0xff, kWidth * kHeight * sizeof(curr.argb[0]));

  int x = 0, y = 0, w = kWidth, h = kHeight;
  // Invalid quality (< 0 or > 100) must fail cleanly without leaking.
  EXPECT_EQ(0,
            WebPAnimEncoderRefineRect(&prev, &curr, 0, -1.0f, &x, &y, &w, &h));
  EXPECT_EQ(0,
            WebPAnimEncoderRefineRect(&prev, &curr, 0, 101.0f, &x, &y, &w, &h));

  // Mismatched dimensions must be rejected.
  curr.width = kWidth - 1;
  EXPECT_EQ(0,
            WebPAnimEncoderRefineRect(&prev, &curr, 1, 75.0f, &x, &y, &w, &h));
  curr.width = kWidth;

  // Valid call must succeed.
  EXPECT_EQ(1,
            WebPAnimEncoderRefineRect(&prev, &curr, 1, 75.0f, &x, &y, &w, &h));

  WebPPictureFree(&prev);
  WebPPictureFree(&curr);
}

TEST(AnimEncoderAPITest, IncreaseDurationOverflow) {
  constexpr int kWidth = 16;
  constexpr int kHeight = 16;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  memset(pic.argb, 0x80, kWidth * kHeight * sizeof(pic.argb[0]));

  WebPAnimEncoder* const enc = WebPAnimEncoderNew(kWidth, kHeight, NULL);
  ASSERT_NE(enc, nullptr);

  // Add two identical frames so the second merges into the first.
  EXPECT_EQ(1, WebPAnimEncoderAdd(enc, &pic, 0, NULL));
  EXPECT_EQ(1, WebPAnimEncoderAdd(enc, &pic, MAX_DURATION - 10, NULL));

  // A single timestamp delta >= MAX_DURATION must be rejected.
  EXPECT_EQ(0, WebPAnimEncoderAdd(enc, NULL, (MAX_DURATION - 10) + MAX_DURATION,
                                  NULL));

  // Flushing with a timestamp that pushes total merged duration to MAX_DURATION
  // splits the merged frame into a 1x1 transparent frame and succeeds.
  EXPECT_EQ(1, WebPAnimEncoderAdd(enc, NULL, MAX_DURATION, NULL));
  WebPData webp_data;
  WebPDataInit(&webp_data);
  EXPECT_EQ(1, WebPAnimEncoderAssemble(enc, &webp_data));
  WebPDataClear(&webp_data);

  WebPAnimEncoderDelete(enc);
  WebPPictureFree(&pic);
}

// Unchanged semi-transparent pixels inside a lossy blended subframe must be
// cleared to transparent rather than re-blended over the previous canvas (which
// would compound their alpha every frame).
TEST(AnimEncoderAPITest, LossyBlendingPreservesSemiTransparentPixels) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 64;
  constexpr int kNumFrames = 6;
  constexpr int kDurationMs = 40;
  constexpr uint8_t kShadowAlpha = 128;

  WebPAnimEncoderOptions enc_options;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&enc_options));
  enc_options.minimize_size = 1;  // No keyframe past the first frame.

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 0;
  config.quality = 75;
  config.alpha_quality = 100;

  std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(kWidth, kHeight, &enc_options), WebPAnimEncoderDelete);
  ASSERT_NE(enc, nullptr);

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_releaser(
      &pic, WebPPictureFree);

  for (int frame_idx = 0; frame_idx < kNumFrames; ++frame_idx) {
    FillRectARGB(&pic, 0, 0, kWidth, kHeight,
                 MakeARGB(kShadowAlpha, 40, 80, 120));
    // Strongly change two opaque 4x4 patches at opposite corners so the lossy
    // subframe spans (6, 6)..(58, 58) and uses WEBP_MUX_BLEND.
    const uint8_t red = static_cast<uint8_t>((frame_idx * 45) & 0xff);
    const uint8_t green = static_cast<uint8_t>((255 - frame_idx * 40) & 0xff);
    FillRectARGB(&pic, 6, 6, 4, 4, MakeARGB(255, red, green, 50));
    FillRectARGB(&pic, 54, 54, 4, 4, MakeARGB(255, green, red, 200));
    ASSERT_TRUE(
        WebPAnimEncoderAdd(enc.get(), &pic, frame_idx * kDurationMs, &config));
  }
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, kNumFrames * kDurationMs,
                                 nullptr));

  WebPData webp_data;
  WebPDataInit(&webp_data);
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &webp_data));
  std::unique_ptr<WebPData, decltype(&WebPDataClear)> data_releaser(
      &webp_data, WebPDataClear);

  // Confirm that blending was actually used on the subframes.
  std::unique_ptr<WebPDemuxer, decltype(&WebPDemuxDelete)> demux(
      WebPDemux(&webp_data), WebPDemuxDelete);
  ASSERT_NE(demux, nullptr);
  int blended_frames = 0;
  WebPIterator iter;
  ASSERT_TRUE(WebPDemuxGetFrame(demux.get(), 1, &iter));
  do {
    if (iter.blend_method == WEBP_MUX_BLEND) ++blended_frames;
  } while (WebPDemuxNextFrame(&iter));
  WebPDemuxReleaseIterator(&iter);
  EXPECT_GT(blended_frames, 0);

  // Decode in default MODE_RGBA and verify unchanged semi-transparent pixels
  // keep their alpha across all frames, covering an interior 8x8 block, a
  // partially-changed 8x8 block bordering an opaque patch, and the rect margin
  // skipped by FlattenSimilarBlocks().
  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);
  for (int frame_idx = 0; frame_idx < kNumFrames; ++frame_idx) {
    uint8_t* rgba = nullptr;
    int timestamp = 0;
    ASSERT_TRUE(WebPAnimDecoderGetNext(dec.get(), &rgba, &timestamp))
        << "frame " << frame_idx;
    EXPECT_EQ(rgba[(32 * kWidth + 32) * 4 + 3], kShadowAlpha)
        << "interior pixel at frame " << frame_idx;
    EXPECT_EQ(rgba[(6 * kWidth + 10) * 4 + 3], kShadowAlpha)
        << "mixed 8x8 block pixel at frame " << frame_idx;
    EXPECT_EQ(rgba[(12 * kWidth + 6) * 4 + 3], kShadowAlpha)
        << "rect margin pixel at frame " << frame_idx;
  }
  EXPECT_FALSE(WebPAnimDecoderHasMoreFrames(dec.get()));
}

// Test DISPOSE_BACKGROUND forcing a 1x1 blended subframe onto a persistent
// semi-transparent pixel at (0, 0).
TEST(AnimEncoderAPITest,
     LossyBlendingDisposeBackgroundPreservesSemiTransparentOrigin) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 64;
  constexpr int kNumFrames = 4;
  constexpr int kDurationMs = 40;
  constexpr uint8_t kShadowAlpha = 128;

  WebPAnimEncoderOptions enc_options;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&enc_options));
  enc_options.minimize_size = 1;

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 0;
  config.quality = 75;
  config.alpha_quality = 100;

  std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(kWidth, kHeight, &enc_options), WebPAnimEncoderDelete);
  ASSERT_NE(enc, nullptr);

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_releaser(
      &pic, WebPPictureFree);

  for (int frame_idx = 0; frame_idx < kNumFrames; ++frame_idx) {
    FillRectARGB(&pic, 0, 0, kWidth, kHeight, MakeARGB(0, 0, 0, 0));
    FillRectARGB(&pic, 0, 0, 4, 4, MakeARGB(kShadowAlpha, 100, 150, 200));
    // Add an opaque box on frame 1, remove it on frame 2 (so DISPOSE_BACKGROUND
    // on frame 1 leaves no changed pixels and forces a 1x1 rect at (0, 0)),
    // then re-add on frame 3.
    if (frame_idx == 1) {
      FillRectARGB(&pic, 20, 20, 20, 20, MakeARGB(255, 250, 10, 10));
    } else if (frame_idx == 3) {
      FillRectARGB(&pic, 20, 20, 20, 20, MakeARGB(255, 10, 250, 10));
    }
    ASSERT_TRUE(
        WebPAnimEncoderAdd(enc.get(), &pic, frame_idx * kDurationMs, &config));
  }
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, kNumFrames * kDurationMs,
                                 nullptr));

  WebPData webp_data;
  WebPDataInit(&webp_data);
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &webp_data));
  std::unique_ptr<WebPData, decltype(&WebPDataClear)> data_releaser(
      &webp_data, WebPDataClear);

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);
  for (int frame_idx = 0; frame_idx < kNumFrames; ++frame_idx) {
    uint8_t* rgba = nullptr;
    int timestamp = 0;
    ASSERT_TRUE(WebPAnimDecoderGetNext(dec.get(), &rgba, &timestamp))
        << "frame " << frame_idx;
    EXPECT_EQ(rgba[3], kShadowAlpha) << "origin pixel at frame " << frame_idx;
  }
  EXPECT_FALSE(WebPAnimDecoderHasMoreFrames(dec.get()));
}

// Clearing semi-transparent pixels during lossy blending must also mark them in
// the carryover mask so slow RGB drift still triggers periodic refreshes
// without compounding alpha.
TEST(AnimEncoderAPITest, LossyBlendingCarriesOverSemiTransparentRgbDrift) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 64;
  constexpr int kNumFrames = 40;
  constexpr int kDurationMs = 40;
  constexpr uint8_t kShadowAlpha = 128;

  WebPAnimEncoderOptions enc_options;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&enc_options));
  enc_options.minimize_size = 1;

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 0;
  config.quality = 75;
  config.alpha_quality = 100;

  std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(kWidth, kHeight, &enc_options), WebPAnimEncoderDelete);
  ASSERT_NE(enc, nullptr);

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_releaser(
      &pic, WebPPictureFree);

  for (int frame_idx = 0; frame_idx < kNumFrames; ++frame_idx) {
    FillRectARGB(&pic, 0, 0, kWidth, kHeight, MakeARGB(0, 0, 0, 0));
    // Increment red by 5 per frame: weighted by alpha 128/255 (~2.5) this is
    // below QualityToMaxDiff(75) = 5 between adjacent frames, so blending runs
    // until accumulated carryover drift forces a non-blended refresh.
    const uint8_t semi_red = static_cast<uint8_t>(20 + frame_idx * 5);
    FillRectARGB(&pic, 16, 16, 32, 32,
                 MakeARGB(kShadowAlpha, semi_red, 100, 100));
    FillRectARGB(
        &pic, 2, 2, 4, 4,
        MakeARGB(255, static_cast<uint8_t>((frame_idx * 47) & 0xff), 0, 255));
    FillRectARGB(
        &pic, 58, 58, 4, 4,
        MakeARGB(255, 0, static_cast<uint8_t>((frame_idx * 61) & 0xff), 128));
    ASSERT_TRUE(
        WebPAnimEncoderAdd(enc.get(), &pic, frame_idx * kDurationMs, &config));
  }
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, kNumFrames * kDurationMs,
                                 nullptr));

  WebPData webp_data;
  WebPDataInit(&webp_data);
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &webp_data));
  std::unique_ptr<WebPData, decltype(&WebPDataClear)> data_releaser(
      &webp_data, WebPDataClear);

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);
  uint8_t* rgba = nullptr;
  for (int frame_idx = 0; frame_idx < kNumFrames; ++frame_idx) {
    int timestamp = 0;
    ASSERT_TRUE(WebPAnimDecoderGetNext(dec.get(), &rgba, &timestamp))
        << "frame " << frame_idx;
    EXPECT_EQ(rgba[(32 * kWidth + 32) * 4 + 3], kShadowAlpha)
        << "frame " << frame_idx;
  }
  EXPECT_FALSE(WebPAnimDecoderHasMoreFrames(dec.get()));
  ASSERT_NE(rgba, nullptr);
  const int final_expected_red = 20 + (kNumFrames - 1) * 5;
  EXPECT_NEAR(rgba[(32 * kWidth + 32) * 4 + 0], final_expected_red, 30);
}

TEST(AnimIndexEncoder, Buganizer498967191) {
  WebPAnimEncoderOptions anim_config;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&anim_config));
  anim_config.minimize_size = false;
  anim_config.kmin = 0;
  anim_config.kmax = 1;
  anim_config.allow_mixed = true;

  WebPPicture pic0;
  ASSERT_TRUE(WebPPictureInit(&pic0));
  pic0.use_argb = 1;
  pic0.width = kImgAlphaWidth;
  pic0.height = kImgAlphaHeight;
  ASSERT_TRUE(WebPPictureImportRGBA(&pic0, kImgAlphaData, kImgAlphaWidth * 4));
  const int cropped_width = pic0.width / 6;
  const int cropped_height = pic0.height / 1;
  const int cropped_left = (pic0.width - cropped_width) / 2;
  const int cropped_top = (pic0.height - cropped_height) / 1;
  ASSERT_TRUE(WebPPictureCrop(&pic0, cropped_left, cropped_top, cropped_width,
                              cropped_height));

  const std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(pic0.width, pic0.height, &anim_config),
      WebPAnimEncoderDelete);
  ASSERT_NE(enc, nullptr);

  WebPConfig config0 = {0,  0.f, 6, static_cast<WebPImageHint>(3),
                        0,  0.f, 4, 0,
                        38, 7,   1, 0,
                        0,  0,   1, 10,
                        1,  1,   1, 10,
                        0,  0,   0, 20,
                        1,  0,   0, 0,
                        100};
  EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), &pic0, 0, &config0));
  const int width = pic0.width;
  const int height = pic0.height;
  WebPPictureFree(&pic0);

  WebPPicture pic1;
  ASSERT_TRUE(WebPPictureInit(&pic1));
  pic1.use_argb = 1;
  pic1.width = kImgAlphaWidth;
  pic1.height = kImgAlphaHeight;
  ASSERT_TRUE(WebPPictureImportRGBA(&pic1, kImgAlphaData, kImgAlphaWidth * 4));
  ASSERT_TRUE(WebPPictureRescale(&pic1, width, height));
  WebPConfig config1 = {1,   0.f, 1, static_cast<WebPImageHint>(3),
                        0,   0.f, 1, 0,
                        100, 0,   1, 0,
                        1,   0,   0, 10,
                        1,   1,   0, 10,
                        0,   1,   0, 0,
                        1,   0,   0, 0,
                        100};
  EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), &pic1, 0, &config1));
  WebPPictureFree(&pic1);

  EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, 7248, nullptr));
  WebPData webp_data;
  WebPDataInit(&webp_data);
  EXPECT_TRUE(WebPAnimEncoderAssemble(enc.get(), &webp_data));
  WebPDataClear(&webp_data);
}

// 'kmax - kmin' used to overflow when kmax == 2 and kmin was close to INT_MIN,
// and WebPAnimEncoderNew() could then fail.
TEST(AnimIndexEncoder, ExtremeNegativeKmin) {
  constexpr int kSize = 16;
  constexpr int kNumFrames = 3;
  for (const int kmin : {INT_MIN, INT_MIN + 1, INT_MIN + 2, -100, 0}) {
    WebPAnimEncoderOptions options;
    ASSERT_TRUE(WebPAnimEncoderOptionsInit(&options));
    options.kmax = 2;
    options.kmin = kmin;
    const std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)>
        enc(WebPAnimEncoderNew(kSize, kSize, &options), WebPAnimEncoderDelete);
    ASSERT_NE(enc.get(), nullptr) << "kmin=" << kmin;
    WebPConfig config;
    ASSERT_TRUE(WebPConfigInit(&config));
    config.lossless = 1;
    config.method = 0;
    for (int i = 0; i < kNumFrames; ++i) {
      WebPPicture pic;
      ASSERT_TRUE(WebPPictureInit(&pic));
      pic.use_argb = 1;
      pic.width = kSize;
      pic.height = kSize;
      ASSERT_TRUE(WebPPictureAlloc(&pic));
      for (int p = 0; p < kSize * kSize; ++p) {
        pic.argb[(p / kSize) * pic.argb_stride + (p % kSize)] =
            0xff000000u | ((p * 2654435761u + i * 40503u) & 0xffffffu);
      }
      EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), &pic, i * 40, &config));
      WebPPictureFree(&pic);
    }
    EXPECT_TRUE(
        WebPAnimEncoderAdd(enc.get(), nullptr, kNumFrames * 40, nullptr));
    WebPData data;
    WebPDataInit(&data);
    EXPECT_TRUE(WebPAnimEncoderAssemble(enc.get(), &data));
    WebPDataClear(&data);
  }
}

// WebPAnimEncoderAssemble() flushes all frames: adding frames afterwards must
// be rejected instead of accessing the (now empty) frame cache.
TEST(AnimIndexEncoder, AddAfterAssemble) {
  constexpr int kSize = 16;
  const std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(kSize, kSize, nullptr), WebPAnimEncoderDelete);
  ASSERT_NE(enc.get(), nullptr);
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.method = 0;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.use_argb = 1;
  pic.width = kSize;
  pic.height = kSize;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  for (int i = 0; i < 2; ++i) {
    for (int p = 0; p < kSize * kSize; ++p) {
      pic.argb[(p / kSize) * pic.argb_stride + (p % kSize)] =
          0xff000000u | ((p * 2654435761u + i * 40503u) & 0xffffffu);
    }
    EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), &pic, i * 40, &config));
  }
  WebPData data;
  WebPDataInit(&data);
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &data));
  const std::vector<uint8_t> assembled(data.bytes, data.bytes + data.size);
  WebPDataClear(&data);

  EXPECT_FALSE(WebPAnimEncoderAdd(enc.get(), &pic, 80, &config));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_INVALID_CONFIGURATION);
  EXPECT_FALSE(WebPAnimEncoderAdd(enc.get(), nullptr, 120, nullptr));
  EXPECT_STRNE(WebPAnimEncoderGetError(enc.get()), "");
  WebPPictureFree(&pic);

  // The already assembled animation is still available.
  ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &data));
  EXPECT_EQ(std::vector<uint8_t>(data.bytes, data.bytes + data.size),
            assembled);
  WebPDataClear(&data);
}

// A frame whose ARGB rows do not fit in 32-bit byte addressing must be
// rejected up front instead of being copied with an overflowing
// '4 * argb_stride' byte stride.
TEST(AnimIndexEncoder, AddRejectsUnboundedArgbStride) {
  constexpr int kSize = 64;
  const std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(kSize, kSize, nullptr), WebPAnimEncoderDelete);
  ASSERT_NE(enc.get(), nullptr);
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.method = 0;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.use_argb = 1;
  pic.width = kSize;
  pic.height = kSize;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  pic.argb_stride = 1 << 30;  // 4 * argb_stride overflows 'int'.
  EXPECT_FALSE(WebPAnimEncoderAdd(enc.get(), &pic, 0, &config));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_BAD_DIMENSION);
  EXPECT_STRNE(WebPAnimEncoderGetError(enc.get()), "");
  WebPPictureFree(&pic);
}

// RefineRect() must reject pictures whose geometry the encoder cannot
// address, before any pixel is touched. The buffers below are a few pixels
// wide on purpose: a case that passed validation would make the rectangle
// search read far past them.
TEST(AnimEncoderRefineRect, RejectsInvalidGeometry) {
  struct Case {
    int width;
    int height;
    int stride;
    bool null_buffer;
  };
  const Case cases[] = {
      {64, 64, (1 << 29) + 16, false},  // 4 * stride overflows 'int'.
      {64, 64, 63, false},              // Rows are closer than the width.
      {INT_MAX / 4 + 1, 1, 1, false},   // 4 * width overflows 'int'.
      {64, 64, 64, true},               // No buffer at all.
  };
  std::vector<uint32_t> pixels(16);
  for (const Case& c : cases) {
    WebPPicture prev, curr;
    ASSERT_TRUE(WebPPictureInit(&prev));
    ASSERT_TRUE(WebPPictureInit(&curr));
    prev.use_argb = curr.use_argb = 1;
    prev.width = curr.width = c.width;
    prev.height = curr.height = c.height;
    prev.argb_stride = curr.argb_stride = c.stride;
    prev.argb = curr.argb = c.null_buffer ? nullptr : pixels.data();
    int x = 0, y = 0, w = c.width, h = c.height;
    EXPECT_EQ(WebPAnimEncoderRefineRect(&prev, &curr, /*is_lossless=*/1, 70.f,
                                        &x, &y, &w, &h),
              0)
        << "width=" << c.width << " height=" << c.height
        << " stride=" << c.stride << " null_buffer=" << c.null_buffer;
  }
}

// Row padding is allowed: identical pixels must produce identical rectangles
// with and without padding.
TEST(AnimEncoderRefineRect, PaddedStride) {
  constexpr int kSize = 64;
  constexpr int kPaddedStride = 96;
  std::vector<uint32_t> prev_tight(kSize * kSize, 0xff102030u);
  std::vector<uint32_t> curr_tight = prev_tight;
  std::vector<uint32_t> prev_padded(kPaddedStride * kSize, 0u);
  std::vector<uint32_t> curr_padded(kPaddedStride * kSize, 0u);
  for (int y = 24; y < 32; ++y) {
    for (int x = 20; x < 28; ++x) {
      curr_tight[y * kSize + x] = 0xff405060u;
    }
  }
  for (int y = 0; y < kSize; ++y) {
    memcpy(&prev_padded[y * kPaddedStride], &prev_tight[y * kSize],
           kSize * sizeof(uint32_t));
    memcpy(&curr_padded[y * kPaddedStride], &curr_tight[y * kSize],
           kSize * sizeof(uint32_t));
  }
  WebPPicture prev_a, curr_a, prev_b, curr_b;
  ASSERT_TRUE(WebPPictureInit(&prev_a));
  ASSERT_TRUE(WebPPictureInit(&curr_a));
  ASSERT_TRUE(WebPPictureInit(&prev_b));
  ASSERT_TRUE(WebPPictureInit(&curr_b));
  prev_a.use_argb = curr_a.use_argb = 1;
  prev_b.use_argb = curr_b.use_argb = 1;
  prev_a.width = curr_a.width = prev_b.width = curr_b.width = kSize;
  prev_a.height = curr_a.height = prev_b.height = curr_b.height = kSize;
  prev_a.argb_stride = curr_a.argb_stride = kSize;
  prev_b.argb_stride = curr_b.argb_stride = kPaddedStride;
  prev_a.argb = prev_tight.data();
  curr_a.argb = curr_tight.data();
  prev_b.argb = prev_padded.data();
  curr_b.argb = curr_padded.data();
  int x_a = 0, y_a = 0, w_a = kSize, h_a = kSize;
  int x_b = 0, y_b = 0, w_b = kSize, h_b = kSize;
  ASSERT_EQ(WebPAnimEncoderRefineRect(&prev_a, &curr_a, /*is_lossless=*/1, 70.f,
                                      &x_a, &y_a, &w_a, &h_a),
            1);
  ASSERT_EQ(WebPAnimEncoderRefineRect(&prev_b, &curr_b, /*is_lossless=*/1, 70.f,
                                      &x_b, &y_b, &w_b, &h_b),
            1);
  EXPECT_EQ(x_a, x_b);
  EXPECT_EQ(y_a, y_b);
  EXPECT_EQ(w_a, w_b);
  EXPECT_EQ(h_a, h_b);
}

namespace {

int AbortProgressHookForSplit(int /*percent*/, const WebPPicture* /*pic*/) {
  return 0;  // Simulate user abort during CacheFrame().
}

void AllocSolidArgbPicture(int width, int height, uint32_t argb,
                           WebPPicture* pic) {
  ASSERT_TRUE(WebPPictureInit(pic));
  pic->use_argb = 1;
  pic->width = width;
  pic->height = height;
  ASSERT_TRUE(WebPPictureAlloc(pic));
  for (int y = 0; y < pic->height; ++y) {
    for (int x = 0; x < pic->width; ++x) {
      pic->argb[y * pic->argb_stride + x] = argb;
    }
  }
}

}  // namespace

TEST(AnimEncoderAPITest, SplitAbortAndLargeAverageDurationNoOOB) {
  // Reproduces heap buffer overflow in IncreasePreviousDuration() when
  // a will_split frame aborts in CacheFrame() leaving delta_time / (n-1)
  // >= MAX_DURATION, followed by WebPAnimEncoderAssemble() and repeated calls.
  for (int lossless : {0, 1}) {
    WebPAnimEncoderOptions opts;
    ASSERT_TRUE(WebPAnimEncoderOptionsInit(&opts));
    std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
        WebPAnimEncoderNew(4, 4, &opts), WebPAnimEncoderDelete);
    ASSERT_NE(enc, nullptr);

    WebPConfig cfg;
    ASSERT_TRUE(WebPConfigInit(&cfg));
    cfg.lossless = lossless;

    WebPPicture p0, p1, p2;
    AllocSolidArgbPicture(4, 4, 0xff112233u, &p0);
    AllocSolidArgbPicture(4, 4, 0xff112233u, &p1);
    AllocSolidArgbPicture(4, 4, 0xff445566u, &p2);
    p2.progress_hook = AbortProgressHookForSplit;

    EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), &p0, 0, &cfg));
    EXPECT_TRUE(WebPAnimEncoderAdd(enc.get(), &p1, 10000000, &cfg));
    // Triggers will_split=1, then aborts inside CacheFrame().
    EXPECT_FALSE(WebPAnimEncoderAdd(enc.get(), &p2, 20000000, &cfg));

    // Repeated Assemble calls must clamp average_duration and never overflow
    // enc->encoded_frames[].
    for (int iter = 0; iter < 3; ++iter) {
      WebPData out;
      WebPDataInit(&out);
      EXPECT_TRUE(WebPAnimEncoderAssemble(enc.get(), &out));
      EXPECT_GT(out.size, 0u);
      WebPDataClear(&out);
    }

    WebPPictureFree(&p0);
    WebPPictureFree(&p1);
    WebPPictureFree(&p2);
  }
}

TEST(AnimEncoderAPITest, RepeatedSplitAbortsExceedingIntMaxDelta) {
  // Drive prev_timestamp - first_timestamp well past INT_MAX via repeated
  // aborted will_split frames so double->int cast in Assemble() is exercised.
  WebPAnimEncoderOptions opts;
  ASSERT_TRUE(WebPAnimEncoderOptionsInit(&opts));
  std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
      WebPAnimEncoderNew(4, 4, &opts), WebPAnimEncoderDelete);
  ASSERT_NE(enc, nullptr);

  WebPConfig cfg;
  ASSERT_TRUE(WebPConfigInit(&cfg));
  cfg.lossless = 1;

  WebPPicture p0, p1, p2;
  AllocSolidArgbPicture(4, 4, 0xff010203u, &p0);
  AllocSolidArgbPicture(4, 4, 0xff010203u, &p1);
  AllocSolidArgbPicture(4, 4, 0xffaabbccu, &p2);
  p2.progress_hook = AbortProgressHookForSplit;

  int ts = std::numeric_limits<int>::min() + 100;
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &p0, ts, &cfg));
  ts += 10000000;
  ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &p1, ts, &cfg));

  // Push delta_time > 2^31 by repeating aborted split additions.
  for (int i = 0; i < 250; ++i) {
    ts += 10000000;
    EXPECT_FALSE(WebPAnimEncoderAdd(enc.get(), &p2, ts, &cfg));
  }

  WebPData out;
  WebPDataInit(&out);
  EXPECT_TRUE(WebPAnimEncoderAssemble(enc.get(), &out));
  EXPECT_GT(out.size, 0u);
  WebPDataClear(&out);

  WebPPictureFree(&p0);
  WebPPictureFree(&p1);
  WebPPictureFree(&p2);
}

TEST(AnimEncoderAPITest, TinyLossyCanvasAndFullCanvasFlatten) {
  // Exercises FlattenSimilarBlocks() on < 8x8 canvases (no OOB pointer
  // formation when no aligned 8x8 blocks exist) and on 16x16 / 24x24 canvases
  // where the block loop runs to the final row and marks carryover_mask_block.
  for (int dim : {1, 3, 7, 8, 16, 24}) {
    WebPAnimEncoderOptions opts;
    ASSERT_TRUE(WebPAnimEncoderOptionsInit(&opts));
    opts.minimize_size = 1;
    opts.allow_mixed = 1;
    std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
        WebPAnimEncoderNew(dim, dim, &opts), WebPAnimEncoderDelete);
    ASSERT_NE(enc, nullptr);

    WebPConfig cfg;
    ASSERT_TRUE(WebPConfigInit(&cfg));
    cfg.lossless = 0;
    cfg.quality = 75.f;

    WebPPicture f0, f1;
    AllocSolidArgbPicture(dim, dim, 0xff204060u, &f0);
    AllocSolidArgbPicture(dim, dim, 0xff204060u, &f1);
    f1.argb[0] = 0xff305070u;
    f1.argb[(dim - 1) * f1.argb_stride + (dim - 1)] = 0xffe0c0a0u;

    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &f0, 0, &cfg));
    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &f1, 100, &cfg));
    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, 200, nullptr));

    WebPData out;
    WebPDataInit(&out);
    ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &out));
    EXPECT_GT(out.size, 0u);
    WebPDataClear(&out);

    WebPPictureFree(&f0);
    WebPPictureFree(&f1);
  }
}

TEST(AnimEncoderAPITest, SingleFrameOffsetSubframeDecodeOntoCanvas) {
  // Single-frame animation with an opaque bottom-right pixel on a transparent
  // canvas produces a single ANMF subframe with non-zero (x_offset, y_offset),
  // exercising OptimizeSingleFrame() -> FrameToFullCanvas() ->
  // DecodeFrameOntoCanvas().
  for (int dim : {3, 4, 7, 8, 15, 16}) {
    WebPAnimEncoderOptions opts;
    ASSERT_TRUE(WebPAnimEncoderOptionsInit(&opts));
    opts.minimize_size = 1;
    std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> enc(
        WebPAnimEncoderNew(dim, dim, &opts), WebPAnimEncoderDelete);
    ASSERT_NE(enc, nullptr);

    WebPConfig cfg;
    ASSERT_TRUE(WebPConfigInit(&cfg));
    cfg.lossless = 1;

    WebPPicture f0;
    AllocSolidArgbPicture(dim, dim, 0x00000000u, &f0);
    f0.argb[(dim - 1) * f0.argb_stride + (dim - 1)] = 0xffe0c0a0u;

    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), &f0, 0, &cfg));
    ASSERT_TRUE(WebPAnimEncoderAdd(enc.get(), nullptr, 100, nullptr));

    WebPData out;
    WebPDataInit(&out);
    ASSERT_TRUE(WebPAnimEncoderAssemble(enc.get(), &out));
    ASSERT_GT(out.size, 0u);

    int w = 0, h = 0;
    std::unique_ptr<uint8_t, decltype(&WebPFree)> rgba(
        WebPDecodeRGBA(out.bytes, out.size, &w, &h), WebPFree);
    ASSERT_NE(rgba, nullptr);
    EXPECT_EQ(w, dim);
    EXPECT_EQ(h, dim);
    const size_t last = (static_cast<size_t>(dim) * dim - 1) * 4;
    EXPECT_EQ(rgba.get()[3], 0x00u);
    EXPECT_EQ(rgba.get()[last + 0], 0xe0u);
    EXPECT_EQ(rgba.get()[last + 1], 0xc0u);
    EXPECT_EQ(rgba.get()[last + 2], 0xa0u);
    EXPECT_EQ(rgba.get()[last + 3], 0xffu);

    WebPDataClear(&out);
    WebPPictureFree(&f0);
  }
}
