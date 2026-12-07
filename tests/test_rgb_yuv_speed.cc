// Copyright 2014 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: skal@google.com (Pascal Massimino)
//
//  Test various RGBA <-> YUVA conversion functions
//
// example: test_rgb_yuv_speed -num_tests 24 -num_loops 5

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "absl/crc/crc32c.h"
#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "absl/strings/str_cat.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "imageio/image_dec.h"
#include "src/webp/encode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

ABSL_FLAG(int, num_tests, 24, "number of random pictures to generate.");
ABSL_FLAG(int, num_loops, 5, "number of conversion loops to perform.");
ABSL_FLAG(bool, check, false, "If true, print checksum of the result.");
ABSL_FLAG(bool, noasm, false, "If true, disable assembly optimizations.");

static const int kMaxDim = 1024;

int main(int argc, char* argv[]) {
  const std::vector<char*> args = absl::ParseCommandLine(argc, argv);
  absl::BitGen rnd;
  absl::crc32c_t crc{0};
  const int kMaxTest = 3;  // #0 = WebPPictureSmartARGBToYUVA
                           // #1 = WebPPictureARGBToYUVADithered
                           // #2 = WebPPictureARGBToYUVA non-dithered
  uint64_t total_time[kMaxTest] = {0};

  if (absl::GetFlag(FLAGS_noasm)) VP8GetCPUInfo = nullptr;

  // Load a real picture.
  WebPPicture real_pic;
  {
    std::string data;
    if (args.size() > 1) {
      testing::ReadFileToStringOrDie(args[1], &data);
    } else {
      testing::ReadTestFileToStringOrDie("lossy_alpha1.webp", &data);
    }
    CHECK(WebPReadImage(reinterpret_cast<const uint8_t*>(data.data()),
                        data.size(), &real_pic, /*keep_alpha=*/1,
                        /*use_argb=*/1, nullptr));
  }

  for (int count = 0; count < absl::GetFlag(FLAGS_num_tests); ++count) {
    // Generate pictures with random dimension.
    const int width = absl::Uniform<int32_t>(rnd, 0, kMaxDim) + 100;
    const int height = absl::Uniform<int32_t>(rnd, 0, kMaxDim) + 100;
    WebPPicture pic;
    CHECK(WebPPictureInit(&pic));

    // alternate between random pic and real picture (rescaled)
    if ((count & 3) == 0) {
      pic.width = width;
      pic.height = height;
      pic.use_argb = 1;
      FillRandom(&pic, count * 17 + 23);
    } else {
      CHECK(WebPPictureCopy(&real_pic, &pic));
      CHECK(WebPPictureRescale(&pic, width, height));
    }

    for (int test_type = 0; test_type <= 2; ++test_type) {
      const uint64_t start = absl::ToUnixMillis(absl::Now());
      if (test_type == 0) {
        for (int n = 0; n < absl::GetFlag(FLAGS_num_loops); ++n) {
          CHECK(WebPPictureSmartARGBToYUVA(&pic));
        }
      } else if (test_type == 1) {
        const float dither =
            absl::Uniform<float>(absl::IntervalOpen, rnd, 0, 1);
        for (int n = 0; n < absl::GetFlag(FLAGS_num_loops); ++n) {
          CHECK(WebPPictureARGBToYUVADithered(&pic, WEBP_YUV420, dither));
        }
      } else {
        for (int n = 0; n < absl::GetFlag(FLAGS_num_loops); ++n) {
          CHECK(WebPPictureARGBToYUVA(&pic, WEBP_YUV420));
        }
      }
      total_time[test_type] += absl::ToUnixMillis(absl::Now()) - start;
      if (absl::GetFlag(FLAGS_check)) {
        for (int y = 0; y < height; ++y) {
          crc = ExtendCRC32C(crc, pic.y + y * pic.y_stride, width);
          if (pic.a != NULL) {
            crc = ExtendCRC32C(crc, pic.a + y * pic.a_stride, width);
          }
        }
        for (int y = 0; y < (height + 1) >> 1; ++y) {
          crc = ExtendCRC32C(crc, pic.u + y * pic.uv_stride, (width + 1) >> 1);
          crc = ExtendCRC32C(crc, pic.v + y * pic.uv_stride, (width + 1) >> 1);
        }
      }
    }
    WebPPictureFree(&pic);
  }
  WebPPictureFree(&real_pic);

  // Print stats.
  if (absl::GetFlag(FLAGS_num_tests) > 0) {
    const double scale =
        1. / absl::GetFlag(FLAGS_num_tests) / absl::GetFlag(FLAGS_num_loops);
    printf(
        "WebPPictureSmartARGBToYUVA:     "
        "%3d pictures, %3d loops => %3.1lfs  (%.3lf ms/buffer/iterations)\n",
        absl::GetFlag(FLAGS_num_tests), absl::GetFlag(FLAGS_num_loops),
        total_time[0] / 1000.f, scale * total_time[0]);
    printf(
        "WebPPictureARGBToYUVADithered:  "
        "%3d pictures, %3d loops => %3.1lfs  (%.3lf ms/buffer/iterations)\n",
        absl::GetFlag(FLAGS_num_tests), absl::GetFlag(FLAGS_num_loops),
        total_time[1] / 1000.f, scale * total_time[1]);
    printf(
        "WebPPictureARGBToYUVA:          "
        "%3d pictures, %3d loops => %3.1lfs  (%.3lf ms/buffer/iterations)\n",
        absl::GetFlag(FLAGS_num_tests), absl::GetFlag(FLAGS_num_loops),
        total_time[2] / 1000.f, scale * total_time[2]);
    if (absl::GetFlag(FLAGS_check)) {
      printf("checksum: [%s]\n", absl::StrCat(crc).c_str());
    }
  }
  return 0;
}
