// Copyright 2015 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include "tests/test_animdecoder.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/strings/string_view.h"
#include "examples/anim_util.h"
#include "gtest/gtest.h"
#include "src/utils/utils.h"
#include "src/webp/decode.h"
#include "src/webp/demux.h"
#include "src/webp/mux_types.h"
#include "tests/test_utils.h"

TEST(AnimDecoderAPITest, InvalidParams) {
  // Prepare some valid data.
  WebPAnimDecoderOptions good_options;
  CHECK(WebPAnimDecoderOptionsInit(&good_options));
  WebPData good_data;
  ReadData("anim_blend_test2.webp", &good_data);
  WebPAnimDecoder* const dec = WebPAnimDecoderNew(&good_data, &good_options);
  CHECK(dec != nullptr);
  {
    // nullptr options is OK.
    WebPAnimDecoder* const dec2 = WebPAnimDecoderNew(&good_data, nullptr);
    CHECK(dec2 != nullptr);
    WebPAnimDecoderDelete(dec2);
  }

  // nullptr Options.
  EXPECT_EQ(0, WebPAnimDecoderOptionsInit(nullptr));

  // nullptr data.
  EXPECT_EQ(nullptr, WebPAnimDecoderNew(nullptr, nullptr));
  EXPECT_EQ(nullptr, WebPAnimDecoderNew(nullptr, &good_options));

  // Empty data.
  WebPData empty_data = {nullptr, 0};
  EXPECT_EQ(nullptr, WebPAnimDecoderNew(&empty_data, nullptr));
  EXPECT_EQ(nullptr, WebPAnimDecoderNew(&empty_data, &good_options));

  // Invalid data.
  WebPData bad_data;
  ReadData("square3loop.GIF", &bad_data);
  EXPECT_EQ(nullptr, WebPAnimDecoderNew(&bad_data, nullptr));
  EXPECT_EQ(nullptr, WebPAnimDecoderNew(&bad_data, &good_options));
  delete[] bad_data.bytes;

  // Invalid options.
  WebPAnimDecoderOptions bad_options = good_options;
  for (int mode = 0; mode < MODE_LAST; ++mode) {
    if (mode == MODE_RGBA || mode == MODE_BGRA || mode == MODE_rgbA ||
        mode == MODE_bgrA) {  // skip valid color modes.
      continue;
    }
    bad_options.color_mode = static_cast<WEBP_CSP_MODE>(mode);
    EXPECT_EQ(nullptr, WebPAnimDecoderNew(&good_data, &bad_options));
  }

  // Version mismatch.
  EXPECT_EQ(nullptr, WebPAnimDecoderNewInternal(&good_data, nullptr, 0x0001));
  EXPECT_EQ(nullptr,
            WebPAnimDecoderNewInternal(&good_data, &good_options, 0x0001));

  // More nullptr parameter tests.
  WebPAnimInfo anim_info;
  EXPECT_EQ(0, WebPAnimDecoderGetInfo(dec, nullptr));
  EXPECT_EQ(0, WebPAnimDecoderGetInfo(nullptr, &anim_info));

  uint8_t* rgba;
  int timestamp;
  EXPECT_EQ(0, WebPAnimDecoderGetNext(dec, &rgba, nullptr));
  EXPECT_EQ(0, WebPAnimDecoderGetNext(dec, nullptr, &timestamp));
  EXPECT_EQ(0, WebPAnimDecoderGetNext(nullptr, &rgba, &timestamp));

  EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(nullptr));
  EXPECT_EQ(nullptr, WebPAnimDecoderGetDemuxer(nullptr));

  EXPECT_NO_FATAL_FAILURE(WebPAnimDecoderReset(nullptr));
  EXPECT_NO_FATAL_FAILURE(WebPAnimDecoderDelete(nullptr));

  EXPECT_NO_FATAL_FAILURE(WebPAnimDecoderDelete(dec));
  delete[] good_data.bytes;
}

TEST_P(DecodeInLoop, Test) { DoDecodeAndCompareTest(GetParam()); }

INSTANTIATE_TEST_SUITE_P(AnimDecoderAPITest, DecodeInLoop,
                         ::testing::Values("examples/test.webp", "test.webp",
                                           "anim_blend_test2.webp",
                                           "anim_blend_test3.webp",
                                           "anim_blend_test4.webp"));

namespace {

void DoGetDemuxerTest(const char* filename, size_t expected_xmp_size) {
  WebPData webp_data;
  ReadData(filename, &webp_data);
  const std::unique_ptr<const uint8_t[]> webp_bytes(webp_data.bytes);

  // Decode and store reference output buffer (using nullptr options).
  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  CHECK(dec != nullptr);
  WebPAnimInfo info;
  std::vector<std::vector<uint8_t>> frame_buffers;
  ASSERT_NO_FATAL_FAILURE(DoDecodeInLoop(dec.get(), &info, &frame_buffers, 1));
  const size_t frame_bytes =
      static_cast<size_t>(info.canvas_width) * 4 * info.canvas_height;

  // Now, get the demuxer object and do some sanity checks.
  const WebPDemuxer* const demux = WebPAnimDecoderGetDemuxer(dec.get());
  CHECK(demux != nullptr);
  EXPECT_EQ(info.canvas_width, WebPDemuxGetI(demux, WEBP_FF_CANVAS_WIDTH));
  EXPECT_EQ(info.canvas_height, WebPDemuxGetI(demux, WEBP_FF_CANVAS_HEIGHT));
  EXPECT_EQ(info.loop_count, WebPDemuxGetI(demux, WEBP_FF_LOOP_COUNT));
  EXPECT_EQ(info.bgcolor, WebPDemuxGetI(demux, WEBP_FF_BACKGROUND_COLOR));
  EXPECT_EQ(info.frame_count, WebPDemuxGetI(demux, WEBP_FF_FRAME_COUNT));

  if (expected_xmp_size > 0) {
    WebPChunkIterator chunk_iter;
    EXPECT_EQ(1, WebPDemuxGetChunk(demux, "XMP ", 1, &chunk_iter));
    EXPECT_EQ(expected_xmp_size, chunk_iter.chunk.size);
    WebPDemuxReleaseChunkIterator(&chunk_iter);
  }

  // Now, decode with intermingled calls to the demux API, and make sure that
  // decoded buffers match the corresponding buffers through normal flow above.
  uint32_t frame_num = 0;
  while (WebPAnimDecoderHasMoreFrames(dec.get())) {
    uint8_t* buf = nullptr;
    int timestamp = 0;
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(0, memcmp(&frame_buffers.at(frame_num).at(0), buf, frame_bytes));

    // Fetch a different frame through demux; this should not change the
    // behavior of subsequent WebPAnimDecoderGetNext() calls.
    WebPIterator frame_iter;
    const int demux_frame_num = info.frame_count - frame_num;
    EXPECT_EQ(1, WebPDemuxGetFrame(demux, demux_frame_num, &frame_iter));
    EXPECT_EQ(demux_frame_num, frame_iter.frame_num);
    EXPECT_EQ(info.frame_count, frame_iter.num_frames);
    WebPDemuxReleaseIterator(&frame_iter);

    ++frame_num;
  }
}

}  // namespace

TEST(AnimDecoderAPITest, GetDemuxer) {
  DoGetDemuxerTest("icc_xmp_ex.webp", /*expected_xmp_size=*/1893);
  DoGetDemuxerTest("anim_blend_test2.webp", /*expected_xmp_size=*/0);
}

TEST(AnimUtilTest, CheckAdditionOverflow) {
  const size_t kMaxSize = static_cast<size_t>(-1);
  size_t result = 12345;

  EXPECT_EQ(1, CheckAdditionOverflow(0, 0, &result));
  EXPECT_EQ(0u, result);

  EXPECT_EQ(1, CheckAdditionOverflow(42, 58, &result));
  EXPECT_EQ(100u, result);

  EXPECT_EQ(1, CheckAdditionOverflow(kMaxSize - 5, 5, &result));
  EXPECT_EQ(kMaxSize, result);

  EXPECT_EQ(1,
            CheckAdditionOverflow(kMaxSize - UINT32_MAX, UINT32_MAX, &result));
  EXPECT_EQ(kMaxSize, result);

  result = 12345;
  EXPECT_EQ(0, CheckAdditionOverflow(kMaxSize - 5, 6, &result));
  EXPECT_EQ(12345u, result);

  EXPECT_EQ(0, CheckAdditionOverflow(kMaxSize, 1, &result));
  EXPECT_EQ(12345u, result);

  EXPECT_EQ(0, CheckAdditionOverflow(kMaxSize, UINT32_MAX, &result));
  EXPECT_EQ(12345u, result);
}

namespace {

// Low-level RIFF/VP8L chunk builders used to synthesize compact animated WebP
// bitstreams (such as a 4096x4096 canvas with 250 sub-frames) directly in
// memory without allocating or encoding full-canvas frame buffers via WebPMux.
void AppendChunk(absl::string_view tag, absl::string_view payload,
                 std::string& out) {
  out.append(tag.data(), tag.size());
  uint8_t size_bytes[4];
  PutLE32(size_bytes, static_cast<uint32_t>(payload.size()));
  out.append(reinterpret_cast<const char*>(size_bytes), sizeof(size_bytes));
  out.append(payload.data(), payload.size());
  if (payload.size() & 1) out.push_back('\0');
}

// Builds a solid-color lossless VP8L chunk payload of size width x height
// using single-symbol Huffman trees (0 bits per pixel regardless of area).
std::string MakeVP8LSolid(uint32_t width, uint32_t height, uint8_t r, uint8_t g,
                          uint8_t b, uint8_t a) {
  uint8_t header[5];
  header[0] = 0x2f;  // VP8L signature.
  const uint32_t dims_and_flags =
      ((width - 1) & 0x3fffU) | (((height - 1) & 0x3fffU) << 14) | (1U << 28);
  PutLE32(header + 1, dims_and_flags);
  std::string vp8l(reinterpret_cast<const char*>(header), sizeof(header));
  const uint64_t syms[5] = {g, r, b, a, 0};
  uint64_t bits = 0;  // No transform, no color cache, no meta Huffman codes.
  int shift = 3;
  for (int i = 0; i < 5; ++i) {
    bits |= ((0x5ULL | (syms[i] << 3)) << shift);
    shift += 11;
  }
  uint8_t bitstream[8];
  PutLE32(bitstream, static_cast<uint32_t>(bits & 0xffffffffULL));
  PutLE32(bitstream + 4, static_cast<uint32_t>(bits >> 32));
  vp8l.append(reinterpret_cast<const char*>(bitstream), sizeof(bitstream));
  return vp8l;
}

void AppendANMFFrame(uint32_t x_offset, uint32_t y_offset, uint32_t width,
                     uint32_t height, uint8_t r, uint8_t g, uint8_t b,
                     uint8_t a, WebPMuxAnimDispose dispose,
                     WebPMuxAnimBlend blend, std::string& out) {
  uint8_t header[16];
  PutLE24(header + 0, x_offset / 2);
  PutLE24(header + 3, y_offset / 2);
  PutLE24(header + 6, width - 1);
  PutLE24(header + 9, height - 1);
  PutLE24(header + 12, 10);  // duration
  header[15] = ((blend == WEBP_MUX_NO_BLEND) ? 2 : 0) |
               ((dispose == WEBP_MUX_DISPOSE_BACKGROUND) ? 1 : 0);
  std::string anmf(reinterpret_cast<const char*>(header), sizeof(header));
  AppendChunk("VP8L", MakeVP8LSolid(width, height, r, g, b, a), anmf);
  AppendChunk("ANMF", anmf, out);
}

std::string MakeAnimHeader(uint32_t canvas_width, uint32_t canvas_height) {
  std::string body("WEBP");
  uint8_t vp8x[10] = {0x12, 0, 0, 0};  // Animation + Alpha flags.
  PutLE24(vp8x + 4, canvas_width - 1);
  PutLE24(vp8x + 7, canvas_height - 1);
  AppendChunk("VP8X",
              absl::string_view(reinterpret_cast<const char*>(vp8x), 10), body);
  AppendChunk("ANIM", absl::string_view("\0\0\0\0\0\0", 6), body);
  return body;
}

}  // namespace

TEST(AnimDecoderAPITest, LargeCanvasSmallFrames) {
  constexpr uint32_t kCanvasWidth = 4096;
  constexpr uint32_t kCanvasHeight = 4096;
  constexpr int kNumFrames = 250;

  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // Frame 0: 1x1 at (0, 0), DISPOSE_BACKGROUND (keyframe disposed on next).
  AppendANMFFrame(0, 0, 1, 1, 10, 20, 30, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);
  // Frame 1: 1x1 at (2, 2), DISPOSE_NONE (stays on canvas).
  AppendANMFFrame(2, 2, 1, 1, 40, 50, 60, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  // Frame 2: 1x1 at (4, 4), DISPOSE_BACKGROUND (non-keyframe disposed on next).
  AppendANMFFrame(4, 4, 1, 1, 70, 80, 90, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);
  // Frames 3..kNumFrames-2: 1x1 at (2, 2) with alpha blending over Frame 1.
  for (int i = 3; i < kNumFrames - 1; ++i) {
    AppendANMFFrame(2, 2, 1, 1, 100, 110, 120, 128, WEBP_MUX_DISPOSE_NONE,
                    WEBP_MUX_BLEND, body);
  }
  // Final frame: 1x1 at (6, 6), DISPOSE_BACKGROUND (tests reset after
  // background-disposed frame and multi-region dirty bounding box clearing).
  AppendANMFFrame(6, 6, 1, 1, 130, 140, 150, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t stride = kCanvasWidth * 4;
  for (int loop = 0; loop < 2; ++loop) {
    int frame_idx = 0;
    while (WebPAnimDecoderHasMoreFrames(dec.get())) {
      uint8_t* buf = nullptr;
      int timestamp = 0;
      ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
      const uint8_t* const pixel_0_0 = buf;
      const uint8_t* const pixel_2_2 = buf + 2 * stride + 2 * 4;
      const uint8_t* const pixel_4_4 = buf + 4 * stride + 4 * 4;
      const uint8_t* const pixel_6_6 = buf + 6 * stride + 6 * 4;
      if (frame_idx == 0) {
        EXPECT_EQ(10, pixel_0_0[0]);
        EXPECT_EQ(255, pixel_0_0[3]);
        EXPECT_EQ(0, pixel_2_2[3]);
        EXPECT_EQ(0, pixel_4_4[3]);
        EXPECT_EQ(0, pixel_6_6[3]);
      } else if (frame_idx == 1) {
        EXPECT_EQ(0, pixel_0_0[3]);
        EXPECT_EQ(40, pixel_2_2[0]);
        EXPECT_EQ(255, pixel_2_2[3]);
        EXPECT_EQ(0, pixel_4_4[3]);
        EXPECT_EQ(0, pixel_6_6[3]);
      } else if (frame_idx == 2) {
        EXPECT_EQ(0, pixel_0_0[3]);
        EXPECT_EQ(40, pixel_2_2[0]);
        EXPECT_EQ(70, pixel_4_4[0]);
        EXPECT_EQ(255, pixel_4_4[3]);
        EXPECT_EQ(0, pixel_6_6[3]);
      } else if (frame_idx < kNumFrames - 1) {
        EXPECT_EQ(0, pixel_0_0[3]);
        EXPECT_GT(pixel_2_2[0], 40);
        EXPECT_EQ(255, pixel_2_2[3]);
        EXPECT_EQ(0, pixel_4_4[3]);
        EXPECT_EQ(0, pixel_6_6[3]);
      } else {
        EXPECT_EQ(0, pixel_0_0[3]);
        EXPECT_GT(pixel_2_2[0], 40);
        EXPECT_EQ(255, pixel_2_2[3]);
        EXPECT_EQ(0, pixel_4_4[3]);
        EXPECT_EQ(130, pixel_6_6[0]);
        EXPECT_EQ(255, pixel_6_6[3]);
      }
      ++frame_idx;
    }
    EXPECT_EQ(kNumFrames, frame_idx);
    WebPAnimDecoderReset(dec.get());
  }
}

TEST(AnimDecoderAPITest, DirtyRectFullFrameTransition) {
  constexpr uint32_t kCanvasWidth = 16;
  constexpr uint32_t kCanvasHeight = 16;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // Frame 0: 12x12 sub-frame at (2, 2), DISPOSE_NONE.
  AppendANMFFrame(2, 2, 12, 12, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  // Frame 1: 4x4 sub-frame at (8, 8), DISPOSE_BACKGROUND (non-keyframe).
  AppendANMFFrame(8, 8, 4, 4, 40, 50, 60, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);
  // Frame 2: 4x4 sub-frame at (10, 10), DISPOSE_NONE, BLEND. Partially overlaps
  // Frame 1's disposed [8..12)x[8..12) region at [10..12)x[10..12) and blends
  // with Frame 0's retained pixels at [12..14)x[12..14).
  AppendANMFFrame(10, 10, 4, 4, 100, 110, 120, 128, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_BLEND, body);
  // Frame 3: full-canvas keyframe (NO_BLEND) with DISPOSE_BACKGROUND.
  AppendANMFFrame(0, 0, kCanvasWidth, kCanvasHeight, 70, 80, 90, 255,
                  WEBP_MUX_DISPOSE_BACKGROUND, WEBP_MUX_NO_BLEND, body);
  // Frame 4: sub-frame keyframe at (6, 6) following full-canvas
  // DISPOSE_BACKGROUND frame; must clear the entire canvas dirty rect.
  AppendANMFFrame(6, 6, 1, 1, 130, 140, 150, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t stride = kCanvasWidth * 4;
  for (int loop = 0; loop < 2; ++loop) {
    uint8_t* buf = nullptr;
    int timestamp = 0;

    // Frame 0.
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[2 * stride + 2 * 4]);
    EXPECT_EQ(10, buf[12 * stride + 12 * 4]);
    EXPECT_EQ(0, buf[15 * stride + 15 * 4 + 3]);

    // Frame 1.
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[2 * stride + 2 * 4]);
    EXPECT_EQ(40, buf[8 * stride + 8 * 4]);
    EXPECT_EQ(10, buf[12 * stride + 12 * 4]);

    // Frame 2 (partially overlaps disposed Frame 1 and retained Frame 0).
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(0, buf[8 * stride + 8 * 4 + 3]);
    EXPECT_EQ(100, buf[10 * stride + 10 * 4]);
    EXPECT_EQ(128, buf[10 * stride + 10 * 4 + 3]);
    EXPECT_GT(buf[12 * stride + 12 * 4], 10);
    EXPECT_LT(buf[12 * stride + 12 * 4], 100);
    EXPECT_EQ(255, buf[12 * stride + 12 * 4 + 3]);

    // Frame 3 (full-frame keyframe).
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(70, buf[0]);
    EXPECT_EQ(70, buf[2 * stride + 2 * 4]);
    EXPECT_EQ(70, buf[12 * stride + 12 * 4]);
    EXPECT_EQ(70, buf[15 * stride + 15 * 4]);

    // Frame 4 (sub-frame after full-frame DISPOSE_BACKGROUND).
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(0, buf[3]);
    EXPECT_EQ(0, buf[2 * stride + 2 * 4 + 3]);
    EXPECT_EQ(0, buf[12 * stride + 12 * 4 + 3]);
    EXPECT_EQ(0, buf[15 * stride + 15 * 4 + 3]);
    EXPECT_EQ(130, buf[6 * stride + 6 * 4]);
    EXPECT_EQ(255, buf[6 * stride + 6 * 4 + 3]);

    EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(dec.get()));
    WebPAnimDecoderReset(dec.get());
  }
}

TEST(AnimDecoderAPITest, BlendBufferResizeAndBottomRightSubframe) {
  constexpr uint32_t kCanvasWidth = 16;
  constexpr uint32_t kCanvasHeight = 16;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // Frame 0: 1x1 keyframe at (0, 0), DISPOSE_NONE.
  AppendANMFFrame(0, 0, 1, 1, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  // Frame 1: 2x2 sub-frame at (2, 2), DISPOSE_BACKGROUND, BLEND (allocates
  // 2x2 blend buffer).
  AppendANMFFrame(2, 2, 2, 2, 40, 50, 60, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_BLEND, body);
  // Frame 2: 8x8 sub-frame at bottom-right (8, 8), DISPOSE_NONE, BLEND
  // (grows blend buffer to 8x8, exercises bottom-right buf->size boundary).
  AppendANMFFrame(8, 8, 8, 8, 100, 110, 120, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_BLEND, body);
  // Frame 3: 4x4 sub-frame at (10, 10), DISPOSE_BACKGROUND, NO_BLEND.
  AppendANMFFrame(10, 10, 4, 4, 20, 30, 40, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);
  // Frame 4: 8x8 sub-frame at (8, 8), DISPOSE_NONE, BLEND (exercises
  // FindBlendRangeAtRow with both left1 and left2 around Frame 3's hole).
  AppendANMFFrame(8, 8, 8, 8, 200, 210, 220, 128, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_BLEND, body);

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t stride = kCanvasWidth * 4;
  uint8_t* buf = nullptr;
  int timestamp = 0;

  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(100, buf[15 * stride + 15 * 4]);
  EXPECT_EQ(255, buf[15 * stride + 15 * 4 + 3]);

  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  // At (8, 8) and (14, 14), Frame 4 blends over Frame 2's opaque (100, 110,
  // 120).
  EXPECT_GT(buf[8 * stride + 8 * 4], 100);
  EXPECT_LT(buf[8 * stride + 8 * 4], 200);
  EXPECT_EQ(255, buf[8 * stride + 8 * 4 + 3]);
  EXPECT_GT(buf[14 * stride + 14 * 4], 100);
  EXPECT_LT(buf[14 * stride + 14 * 4], 200);
  EXPECT_EQ(255, buf[14 * stride + 14 * 4 + 3]);
  // On overlapping row y = 10, (8, 10) exercises left1/src_offset1 and
  // (14, 10) exercises left2/src_offset2 in FindBlendRangeAtRow.
  EXPECT_GT(buf[10 * stride + 8 * 4], 100);
  EXPECT_LT(buf[10 * stride + 8 * 4], 200);
  EXPECT_EQ(255, buf[10 * stride + 8 * 4 + 3]);
  EXPECT_GT(buf[10 * stride + 14 * 4], 100);
  EXPECT_LT(buf[10 * stride + 14 * 4], 200);
  EXPECT_EQ(255, buf[10 * stride + 14 * 4 + 3]);
  // At (10, 10), Frame 3 was disposed to background so Frame 4 blends over 0.
  EXPECT_EQ(200, buf[10 * stride + 10 * 4]);
  EXPECT_EQ(128, buf[10 * stride + 10 * 4 + 3]);
  EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(dec.get()));
}

// Verifies that resetting after sparse frames across canvas corners clears the
// entire canvas back to the clean first-frame state, covering both full-pass
// and mid-stream resets with DISPOSE_NONE and DISPOSE_BACKGROUND frames.
TEST(AnimDecoderAPITest, SparseFramesResetFullCanvasCheck) {
  constexpr uint32_t kCanvasWidth = 16;
  constexpr uint32_t kCanvasHeight = 16;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // Four 2x2 corner frames: total frame area (16) < bounding box area (256),
  // exercising per-frame clearing on reset across both DISPOSE_NONE and
  // DISPOSE_BACKGROUND (including when the last decoded frame uses
  // DISPOSE_BACKGROUND).
  AppendANMFFrame(0, 0, 2, 2, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  AppendANMFFrame(14, 14, 2, 2, 40, 50, 60, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  AppendANMFFrame(14, 0, 2, 2, 70, 80, 90, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);
  AppendANMFFrame(0, 14, 2, 2, 100, 110, 120, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                  WEBP_MUX_NO_BLEND, body);

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t canvas_bytes = kCanvasWidth * kCanvasHeight * 4;
  std::vector<uint8_t> first_frame_ref(canvas_bytes);

  uint8_t* buf = nullptr;
  int timestamp = 0;

  // Full pass, capturing Frame 0 as reference.
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  memcpy(first_frame_ref.data(), buf, canvas_bytes);
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(dec.get()));

  // Reset after full pass: Frame 0 must match the clean first-pass buffer.
  WebPAnimDecoderReset(dec.get());
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(0, memcmp(first_frame_ref.data(), buf, canvas_bytes));

  // Decode up to Frame 2 (DISPOSE_BACKGROUND, not yet disposed) and reset
  // mid-stream: Frame 0 must still clear Frames 1 and 2 completely.
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  WebPAnimDecoderReset(dec.get());
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(0, memcmp(first_frame_ref.data(), buf, canvas_bytes));
}

// Verifies that when many tiny sparse frames push the dirty area plus linear
// demux traversal cost past the bounding-box area, resetting falls back to
// clearing the bounding box and restores the clean first-frame state.
TEST(AnimDecoderAPITest, HighFrameCountSparseResetFallsBackToBbox) {
  constexpr uint32_t kCanvasWidth = 16;
  constexpr uint32_t kCanvasHeight = 16;
  constexpr int kNumFrames = 130;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // 130 1x1 corner frames: dirty_frame_area (130) < bbox_area (225), while
  // dirty_frame_area + num_dirty_frames (130 + 130 = 260) > bbox_area (225).
  AppendANMFFrame(0, 0, 1, 1, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  for (int i = 1; i < kNumFrames; ++i) {
    AppendANMFFrame(kCanvasWidth - 2, kCanvasHeight - 2, 1, 1, 40, 50, 60, 255,
                    WEBP_MUX_DISPOSE_NONE, WEBP_MUX_NO_BLEND, body);
  }

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t canvas_bytes = kCanvasWidth * kCanvasHeight * 4;
  std::vector<uint8_t> first_frame_ref(canvas_bytes);
  uint8_t* buf = nullptr;
  int timestamp = 0;

  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  memcpy(first_frame_ref.data(), buf, canvas_bytes);
  for (int i = 1; i < kNumFrames; ++i) {
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  }
  EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(dec.get()));

  WebPAnimDecoderReset(dec.get());
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(0, memcmp(first_frame_ref.data(), buf, canvas_bytes));
}

// Verifies that repeatedly resetting an animation with sparse corner frames on
// a large canvas clears modified pixels per frame rectangle rather than
// zero-filling the full dirty bounding box on each loop.
TEST(AnimDecoderAPITest, SparseFramesResetLargeCanvas) {
  constexpr uint32_t kCanvasWidth = 4096;
  constexpr uint32_t kCanvasHeight = 4096;
  constexpr int kNumLoops = 100;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // Opposite-corner 1x1 frames expand the dirty bounding box to nearly the
  // entire canvas while touching only 4 pixels.
  AppendANMFFrame(0, 0, 1, 1, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  AppendANMFFrame(kCanvasWidth - 2, kCanvasHeight - 2, 1, 1, 40, 50, 60, 255,
                  WEBP_MUX_DISPOSE_NONE, WEBP_MUX_NO_BLEND, body);
  AppendANMFFrame(kCanvasWidth - 2, 0, 1, 1, 70, 80, 90, 255,
                  WEBP_MUX_DISPOSE_BACKGROUND, WEBP_MUX_NO_BLEND, body);
  AppendANMFFrame(0, kCanvasHeight - 2, 1, 1, 100, 110, 120, 255,
                  WEBP_MUX_DISPOSE_BACKGROUND, WEBP_MUX_NO_BLEND, body);

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t stride = kCanvasWidth * 4;
  const size_t off_tl = 0;
  const size_t off_br = (kCanvasHeight - 2) * stride + (kCanvasWidth - 2) * 4;
  const size_t off_tr = (kCanvasWidth - 2) * 4;
  const size_t off_bl = (kCanvasHeight - 2) * stride;

  for (int loop = 0; loop < kNumLoops; ++loop) {
    uint8_t* buf = nullptr;
    int timestamp = 0;

    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[off_tl]);
    EXPECT_EQ(255, buf[off_tl + 3]);
    EXPECT_EQ(0, buf[off_br + 3]);
    EXPECT_EQ(0, buf[off_tr + 3]);
    EXPECT_EQ(0, buf[off_bl + 3]);

    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[off_tl]);
    EXPECT_EQ(40, buf[off_br]);
    EXPECT_EQ(255, buf[off_br + 3]);
    EXPECT_EQ(0, buf[off_tr + 3]);
    EXPECT_EQ(0, buf[off_bl + 3]);

    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[off_tl]);
    EXPECT_EQ(40, buf[off_br]);
    EXPECT_EQ(70, buf[off_tr]);
    EXPECT_EQ(255, buf[off_tr + 3]);
    EXPECT_EQ(0, buf[off_bl + 3]);

    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[off_tl]);
    EXPECT_EQ(40, buf[off_br]);
    EXPECT_EQ(0, buf[off_tr + 3]);
    EXPECT_EQ(100, buf[off_bl]);
    EXPECT_EQ(255, buf[off_bl + 3]);

    EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(dec.get()));
    WebPAnimDecoderReset(dec.get());
  }
}

// Verifies that many intermediate DISPOSE_BACKGROUND frames do not leave stale
// pixels when resetting either mid-stream (right after a DISPOSE_BACKGROUND
// frame) or after a full pass, even when their cumulative area exceeds the
// dirty bounding box.
TEST(AnimDecoderAPITest, SparseFramesDisposedBackgroundReset) {
  constexpr uint32_t kCanvasWidth = 16;
  constexpr uint32_t kCanvasHeight = 16;
  constexpr int kDisposedFrames = 20;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  // Frame 0: 1x1 at top-left, retained.
  AppendANMFFrame(0, 0, 1, 1, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  // 20 x 4x4 DISPOSE_BACKGROUND frames: total area 320 > bbox_area (225), so
  // only the final undisposed frame should contribute on mid-stream reset.
  for (int i = 0; i < kDisposedFrames; ++i) {
    AppendANMFFrame(4, 4, 4, 4, 40, 50, 60, 255, WEBP_MUX_DISPOSE_BACKGROUND,
                    WEBP_MUX_NO_BLEND, body);
  }
  // Final frame: 1x1 at bottom-right, retained.
  AppendANMFFrame(kCanvasWidth - 2, kCanvasHeight - 2, 1, 1, 70, 80, 90, 255,
                  WEBP_MUX_DISPOSE_NONE, WEBP_MUX_NO_BLEND, body);

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t canvas_bytes = kCanvasWidth * kCanvasHeight * 4;
  std::vector<uint8_t> first_frame_ref(canvas_bytes);
  uint8_t* buf = nullptr;
  int timestamp = 0;

  // Full pass, capturing Frame 0 as reference.
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  memcpy(first_frame_ref.data(), buf, canvas_bytes);
  while (WebPAnimDecoderHasMoreFrames(dec.get())) {
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  }
  WebPAnimDecoderReset(dec.get());
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(0, memcmp(first_frame_ref.data(), buf, canvas_bytes));

  // Mid-stream reset right after a DISPOSE_BACKGROUND frame.
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  WebPAnimDecoderReset(dec.get());
  ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
  EXPECT_EQ(0, memcmp(first_frame_ref.data(), buf, canvas_bytes));
}

// Verifies O(1) demux frame indexing and per-frame sparse reset with enough
// frames that a quadratic demux traversal estimate would exceed bbox_area.
TEST(AnimDecoderAPITest, SparseFramesHighFrameCountReset) {
  constexpr uint32_t kCanvasWidth = 1024;
  constexpr uint32_t kCanvasHeight = 1024;
  constexpr int kNumFrames = 2000;
  std::string body = MakeAnimHeader(kCanvasWidth, kCanvasHeight);

  AppendANMFFrame(0, 0, 1, 1, 10, 20, 30, 255, WEBP_MUX_DISPOSE_NONE,
                  WEBP_MUX_NO_BLEND, body);
  for (int i = 1; i < kNumFrames; ++i) {
    AppendANMFFrame(kCanvasWidth - 2, kCanvasHeight - 2, 1, 1, 40, 50, 60, 255,
                    WEBP_MUX_DISPOSE_NONE, WEBP_MUX_NO_BLEND, body);
  }

  std::string riff;
  AppendChunk("RIFF", body, riff);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(riff.data()),
                              riff.size()};

  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  ASSERT_NE(dec, nullptr);

  const size_t stride = kCanvasWidth * 4;
  const size_t off_br = (kCanvasHeight - 2) * stride + (kCanvasWidth - 2) * 4;
  for (int loop = 0; loop < 2; ++loop) {
    uint8_t* buf = nullptr;
    int timestamp = 0;
    ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    EXPECT_EQ(10, buf[0]);
    EXPECT_EQ(255, buf[3]);
    EXPECT_EQ(0, buf[off_br + 3]);
    for (int i = 1; i < kNumFrames; ++i) {
      ASSERT_EQ(1, WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp));
    }
    EXPECT_EQ(40, buf[off_br]);
    EXPECT_EQ(255, buf[off_br + 3]);
    EXPECT_EQ(0, WebPAnimDecoderHasMoreFrames(dec.get()));
    WebPAnimDecoderReset(dec.get());
  }
}

TEST(AnimDecoder, Buganizer498967090) {
  const std::string blob(
      "ALPH\000\000\000\000\000\000\000\000\003\000\000\000\014EBPVP8 "
      "\030\000\000\0000\001\000\235\001*\002\000\001\000\003\0004%"
      "\244\000\003~\000*\316\373\224\"AFM\"<0\334\"\231J\002`"
      "\256\233\233\233\233\272\000\000",
      72);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(blob.data()),
                              blob.size()};
  WebPAnimDecoder* const dec = WebPAnimDecoderNew(&webp_data, nullptr);
  if (dec == nullptr) return;
  WebPAnimInfo info;
  if (WebPAnimDecoderGetInfo(dec, &info)) {
    while (WebPAnimDecoderHasMoreFrames(dec)) {
      uint8_t* buf;
      int timestamp;
      if (!WebPAnimDecoderGetNext(dec, &buf, &timestamp)) break;
    }
  }
  WebPAnimDecoderDelete(dec);
}

TEST(AnimationApi, Buganizer498965803) {
  const std::string blob(
      "ALPH\000\000\000\000\000\000\000\000\021\000\000\000\t\305"
      "\006d\301\013\177\000\000webp\034\205\000#@VP8 "
      "!\000\000\000v\003\000\235\001*\007\200\"\000\0020("
      "\000\377\377\377\003\000\000\000\311\311\311\311\311\311\311"
      "\311\311\311\311\311\311\311\311\311\311\311\311\311\311\211"
      "\311\311\311\311\311\030\030\030\030\030\030\311\311",
      98);
  const WebPData webp_data = {reinterpret_cast<const uint8_t*>(blob.data()),
                              blob.size()};
  if (WebPDemuxer* const demux = WebPDemux(&webp_data)) {
    WebPDemuxDelete(demux);
  }
  WebPAnimDecoderOptions dec_options;
  ASSERT_TRUE(WebPAnimDecoderOptionsInit(&dec_options));
  dec_options.use_threads = false;
  dec_options.color_mode = static_cast<WEBP_CSP_MODE>(1);
  WebPAnimDecoder* const dec = WebPAnimDecoderNew(&webp_data, &dec_options);
  if (dec == nullptr) return;
  uint8_t* buf;
  int timestamp;
  while (WebPAnimDecoderGetNext(dec, &buf, &timestamp)) {
  }
  WebPAnimDecoderDelete(dec);
}
