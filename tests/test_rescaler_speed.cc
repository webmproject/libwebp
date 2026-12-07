// Copyright 2012 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: urvang@google.com (Urvang Joshi)
//
//  rescaler-speed-test: rescale random buffers N times. For profiling only.
//
// example: test_rescaler_speed -num_buffers 30 -num_tests 20

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "src/utils/rescaler_utils.h"
#include "src/utils/utils.h"
#include "tests/test_utils.h"

ABSL_FLAG(int, num_buffers, 40, "number of random buffers to generate.");
ABSL_FLAG(int, num_tests, 30, "number of rescaling loops to perform.");
ABSL_FLAG(int, num_channels, 1, "number of channels to use.");
ABSL_FLAG(bool, check, false, "If true, report checksum of the result.");
ABSL_FLAG(bool, use_bw, false, "If true, use only 0xff / 0x00 input values.");

static const int kMaxDim = 1024;

int main(int argc, char* argv[]) {
  absl::ParseCommandLine(argc, argv);
  absl::BitGen rnd;
  std::string crc;
  const int num_channels = absl::GetFlag(FLAGS_num_channels);

  uint64_t total_time = 0;
  for (int count = 0; count < absl::GetFlag(FLAGS_num_buffers); ++count) {
    // Generate a random buffer of random size.
    const int src_width = absl::Uniform<int32_t>(rnd, 0, kMaxDim) + 1;
    const int src_height = absl::Uniform<int32_t>(rnd, 0, kMaxDim) + 1;
    const int src_data_size = src_width * src_height * num_channels;
    std::unique_ptr<uint8_t[]> src_data(new uint8_t[src_data_size]);
    for (int i = 0; i < src_data_size; ++i) {
      src_data[i] = absl::GetFlag(FLAGS_use_bw)
                        ? absl::Uniform<int32_t>(rnd, 0, 2) * 0xff
                        : absl::Uniform<int32_t>(rnd, 0, 256);
    }

    const int dst_width = absl::Uniform<int32_t>(rnd, 0, kMaxDim) + 1;
    const int dst_height = absl::Uniform<int32_t>(rnd, 0, kMaxDim) + 1;
    const int dst_stride = dst_width * num_channels;
    const int dst_data_size = dst_stride * dst_height;
    std::unique_ptr<uint8_t[]> dst_data(new uint8_t[dst_data_size]);

    const uint64_t work_size = WebPRescalerWorkSize(
        src_width, src_height, dst_width, dst_height, num_channels);
    CHECK(CheckSizeOverflow(work_size));
    const auto scratch =
        std::make_unique<uint8_t[]>(static_cast<size_t>(work_size));

    // Rescale buffer multiple times.
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (int n = 0; n < absl::GetFlag(FLAGS_num_tests); ++n) {
      WebPRescaler wrk;
      WebPRescalerInit(&wrk, src_width, src_height, dst_data.get(), dst_width,
                       dst_height, dst_stride, num_channels,
                       reinterpret_cast<rescaler_t*>(scratch.get()));
      int num_in_lines = 0;
      int num_out_lines = 0;
      int lines_left = src_height;
      const uint8_t* src = src_data.get();
      while (lines_left > 0) {
        const int new_lines =
            WebPRescalerImport(&wrk, lines_left, src, src_width);
        num_in_lines += new_lines;
        src += new_lines * src_width;
        lines_left -= new_lines;
        num_out_lines += WebPRescalerExport(&wrk);
      }
      CHECK(num_in_lines == src_height);
      CHECK(num_out_lines == dst_height);
      CHECK(wrk.dst == dst_data.get() + dst_data_size);
    }
    total_time += absl::ToUnixMillis(absl::Now()) - start;
    if (absl::GetFlag(FLAGS_check)) {
      crc = GetCRC32C(dst_data, dst_data_size);
    }
  }

  // Print stats.
  if (absl::GetFlag(FLAGS_num_buffers) > 0) {
    const double scale =
        1. / absl::GetFlag(FLAGS_num_buffers) / absl::GetFlag(FLAGS_num_tests);
    printf("%3d buffers, %3d loops => %3.1lfs  (%.3lf ms/buffer/iterations)\n",
           absl::GetFlag(FLAGS_num_buffers), absl::GetFlag(FLAGS_num_tests),
           total_time / 1000.f, scale * total_time);
    if (absl::GetFlag(FLAGS_check)) {
      printf("checksum: [%s]\n", crc.c_str());
    }
  }
  return 0;
}
