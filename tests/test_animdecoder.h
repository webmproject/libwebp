// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for WebPAnimDecoder API unit tests.

#ifndef WEBP_TESTS_TEST_ANIMDECODER_H_
#define WEBP_TESTS_TEST_ANIMDECODER_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "examples/anim_util.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/demux.h"
#include "src/webp/mux_types.h"
#include "tests/test_utils.h"

inline void DoDecodeInLoop(
    WebPAnimDecoder* const dec, WebPAnimInfo* const info_ptr,
    std::vector<std::vector<uint8_t>>* const frame_buffers_ptr,
    uint32_t loop_count) {
  CHECK_GE(loop_count, 1u);
  *info_ptr = {};
  WebPAnimInfo info;
  ASSERT_EQ(1, WebPAnimDecoderGetInfo(dec, &info));
  const size_t frame_bytesize =
      static_cast<size_t>(info.canvas_width) * 4 * info.canvas_height;

  *info_ptr = info;
  frame_buffers_ptr->resize(info.frame_count);

  std::vector<std::string> frame_crcs;
  frame_crcs.reserve(info.frame_count);
  std::vector<int> frame_timestamps;
  frame_timestamps.reserve(info.frame_count);

  for (uint32_t loop_num = 0; loop_num < loop_count; ++loop_num) {
    uint32_t frame_num = 0;
    while (WebPAnimDecoderHasMoreFrames(dec)) {
      uint8_t* buf = nullptr;
      int timestamp = 0;
      ASSERT_EQ(1, WebPAnimDecoderGetNext(dec, &buf, &timestamp));
      const std::string this_crc = GetCRC32C(buf, frame_bytesize);
      if (loop_num == 0) {  // store info
        std::vector<uint8_t>* frame_buffer = &frame_buffers_ptr->at(frame_num);
        frame_buffer->resize(frame_bytesize);
        memcpy(&frame_buffer->at(0), buf, frame_bytesize);
        frame_crcs.push_back(this_crc);
        frame_timestamps.push_back(timestamp);
      } else {  // Compare with stored info
        EXPECT_EQ(frame_crcs.at(frame_num), this_crc);
        EXPECT_EQ(frame_timestamps.at(frame_num), timestamp);
      }
      ++frame_num;
    }
    WebPAnimDecoderReset(dec);
  }
}

inline void ConvertToPremultipliedRGBA(
    std::vector<std::vector<uint8_t>>* const buffers, uint32_t width,
    uint32_t height, WEBP_CSP_MODE mode) {
  if (mode == MODE_rgbA) return;
  const auto premultiply = [](uint8_t x, uint32_t mult) -> uint8_t {
    return static_cast<uint8_t>((x * mult) >> 23);
  };
  for (size_t i = 0; i < buffers->size(); ++i) {
    uint8_t* buf = &buffers->at(i).at(0);
    const int stride = width * 4;

    for (uint32_t y = 0; y < height; ++y) {
      for (uint32_t x = 0; x < width; ++x) {
        const uint8_t a = buf[4 * x + 3];
        const uint32_t mult = a * 32897U;
        uint8_t r = 0, g = 0, b = 0;
        switch (mode) {
          case MODE_RGBA:
            r = buf[4 * x + 0];
            g = buf[4 * x + 1];
            b = buf[4 * x + 2];
            if (a != 255) {
              r = premultiply(r, mult);
              g = premultiply(g, mult);
              b = premultiply(b, mult);
            }
            break;
          case MODE_BGRA:
            b = buf[4 * x + 0];
            g = buf[4 * x + 1];
            r = buf[4 * x + 2];
            if (a != 255) {
              b = premultiply(b, mult);
              g = premultiply(g, mult);
              r = premultiply(r, mult);
            }
            break;
          case MODE_bgrA:
            b = buf[4 * x + 0];
            g = buf[4 * x + 1];
            r = buf[4 * x + 2];
            break;
          default:
            LOG(FATAL) << "Unexpected mode " << mode;
            break;
        }
        buf[4 * x + 0] = r;
        buf[4 * x + 1] = g;
        buf[4 * x + 2] = b;
        buf[4 * x + 3] = a;  // for safety
      }
      buf += stride;
    }
  }
}

inline void ComparePixels(const std::vector<std::vector<uint8_t>>& ref,
                          const std::vector<std::vector<uint8_t>>& test,
                          uint32_t width, uint32_t height, WEBP_CSP_MODE mode) {
  ASSERT_EQ(ref.size(), test.size());
  for (size_t i = 0; i < ref.size(); ++i) {
    const uint8_t* const ref_rgba = &ref.at(i).at(0);
    const uint8_t* const test_rgba = &test.at(i).at(0);
    // Due to rounding errors in pre-multiplication and blending, max difference
    // of 2 is possible.
    const int expected_max_diff = (mode == MODE_RGBA) ? 0 : 2;
    int max_diff;
    double psnr;
    GetDiffAndPSNR(ref_rgba, test_rgba, width, height, false, &max_diff, &psnr);
    EXPECT_GE(expected_max_diff, max_diff)
        << "Mismatch in mode = " << mode << ", frame# " << i;
  }
}

using DumpFramesFn = void (*)(const std::vector<std::vector<uint8_t>>& buffers,
                              uint32_t width, uint32_t height,
                              absl::string_view dump_file_prefix);

inline void DoDecodeAndCompareTest(const std::string& filename,
                                   DumpFramesFn dump_frames = nullptr) {
  const WEBP_CSP_MODE modes[] = {MODE_RGBA, MODE_BGRA, MODE_rgbA, MODE_bgrA};
  const size_t num_modes = std::size(modes);
  WebPData webp_data;
  ReadData(filename, &webp_data);
  const std::unique_ptr<const uint8_t[]> webp_bytes(webp_data.bytes);

  // Decode and store reference output buffer (using nullptr options).
  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> ref_dec(
      WebPAnimDecoderNew(&webp_data, nullptr), &WebPAnimDecoderDelete);
  CHECK(ref_dec != nullptr);
  WebPAnimInfo ref_info;
  std::vector<std::vector<uint8_t>> ref_frame_buffers;
  ASSERT_NO_FATAL_FAILURE(
      DoDecodeInLoop(ref_dec.get(), &ref_info, &ref_frame_buffers, 5));
  ref_dec.reset();
  const uint32_t width = ref_info.canvas_width;
  const uint32_t height = ref_info.canvas_height;
  ConvertToPremultipliedRGBA(&ref_frame_buffers, width, height, MODE_RGBA);
  if (dump_frames != nullptr) {
    dump_frames(ref_frame_buffers, width, height, filename + "_ref");
  }

  // For all color modes: decode with/without threads, transform to rgbA
  // colorspace and compare.
  WebPAnimDecoderOptions options;
  CHECK(WebPAnimDecoderOptionsInit(&options));

  for (size_t i = 0; i < num_modes; ++i) {
    options.color_mode = modes[i];
    for (int use_threads = 0; use_threads <= 1; ++use_threads) {
      options.use_threads = use_threads;
      std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> dec(
          WebPAnimDecoderNew(&webp_data, &options), &WebPAnimDecoderDelete);
      CHECK(dec != nullptr);
      WebPAnimInfo info;
      std::vector<std::vector<uint8_t>> frame_buffers;
      ASSERT_NO_FATAL_FAILURE(
          DoDecodeInLoop(dec.get(), &info, &frame_buffers, 5));
      dec.reset();
      EXPECT_EQ(0, memcmp(&ref_info, &info, sizeof(ref_info)));
      ConvertToPremultipliedRGBA(&frame_buffers, width, height, modes[i]);
      if (dump_frames != nullptr) {
        const std::string dump_file_prefix =
            absl::StrFormat("%s_mode_%d", filename, modes[i]);
        dump_frames(frame_buffers, width, height, dump_file_prefix);
      }
      ComparePixels(ref_frame_buffers, frame_buffers, width, height, modes[i]);
    }
  }
}

class DecodeInLoop : public ::testing::TestWithParam<const char*> {};

#endif  // WEBP_TESTS_TEST_ANIMDECODER_H_
