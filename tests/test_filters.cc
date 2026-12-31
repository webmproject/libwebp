// Copyright 2011 Google Inc.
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
//  Test filters.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "absl/strings/str_format.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "gtest/gtest.h"
#include "src/dsp/cpu.h"
#include "src/dsp/dsp.h"
#include "src/utils/quant_levels_dec_utils.h"
#include "src/utils/quant_levels_utils.h"
#include "tests/test_utils.h"

ABSL_FLAG(int, iter_count, 200, "Number of times reconstruction is tested.");
ABSL_FLAG(int, max_rows_per_unfilter, 21,
          "Maximum number of rows to reconstruct in each unfilter() call."
          "All values from 1 to FLAGS_max_num_rows will be tested.");
ABSL_FLAG(bool, check_output, true,
          "If false, don't verify output (for timing).");

namespace {

class FiltersTest : public ::testing::TestWithParam<VP8CPUInfo> {
  void SetUp() override {
    VP8GetCPUInfo = GetParam();
    VP8FiltersInit();
  }
};

const uint8_t* ApplyUnfilter(WebPUnfilterFunc unfilter, int width, int height,
                             int stride, int row, int num_rows, uint8_t* data,
                             const uint8_t* prev) {
  data += row * stride;
  for (int y = 0; y < num_rows; ++y) {
    unfilter(prev, data, data, width);
    prev = data;
    data += stride;
  }
  return prev;
}

void DoFilterTest(WebPFilterFunc Filter, WebPUnfilterFunc Unfilter) {
  absl::BitGen rnd;

  const int width = 101;
  const int height = 203;
  const int stride = (width + 15) & ~15;  // Multiple of 16.
  const int size = stride * height;
  std::unique_ptr<uint8_t[]> orig(new uint8_t[size]);
  for (int iter = 0; iter < absl::GetFlag(FLAGS_iter_count); ++iter) {
    // Original data (generate randomly).
    if (iter == 0) {
      for (int h = 0; h < height; ++h) {
        for (int w = 0; w < width; ++w) {
          orig[h * stride + w] = absl::Uniform<int32_t>(rnd, 0, 256);
        }
      }
    }

    for (int rows_per_unfilter = 1;
         rows_per_unfilter <= absl::GetFlag(FLAGS_max_rows_per_unfilter);
         ++rows_per_unfilter) {
      // Filter data.
      std::unique_ptr<uint8_t[]> recon(new uint8_t[size]);
      Filter(orig.get(), width, height, stride, recon.get());

      // Reconstruct data (rows_per_unfilter at a time).
      const uint8_t* prev = NULL;
      for (int row = 0; row < height;) {
        const int num_rows = (row + rows_per_unfilter < height)
                                 ? rows_per_unfilter
                                 : height - row;
        prev = ApplyUnfilter(Unfilter, width, height, stride, row, num_rows,
                             recon.get(), prev);
        row += num_rows;
      }

      // Verify reconstruction.
      if (absl::GetFlag(FLAGS_check_output)) {
        for (int h = 0; h < height; ++h) {
          EXPECT_EQ(0, memcmp(orig.get() + h * stride, recon.get() + h * stride,
                              width))
              << "Error at row: " << h;
        }
      }
    }
  }
}

int64_t DoLargeFilterTest(WebPFilterFunc Filter, WebPUnfilterFunc Unfilter,
                          int max_count) {
  int64_t total_elapsed = 0;
  absl::BitGen rnd;
  const int base_width = 263;
  const int base_height = 303;
  const int max_extra_size = 64;
  const int extra_stride = 3;
  const int max_width = base_width + max_extra_size;
  const int max_height = base_height + max_extra_size;

  const int max_size = (max_width + extra_stride) * max_height;
  std::unique_ptr<uint8_t[]> buf(new uint8_t[max_size]);
  std::unique_ptr<uint8_t[]> buf_copy(new uint8_t[max_size]);
  for (int i = 0; i < max_size; ++i) {
    buf[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  memcpy(buf_copy.get(), buf.get(), max_size * sizeof(buf_copy[0]));

  const std::string orig_crc = GetCRC32C(buf, max_size);

  for (int extra_size = 0; extra_size < max_extra_size; ++extra_size) {
    const int width = base_width + extra_size;
    const int height = base_height + extra_size;
    const int stride = width + extra_stride;
    const int64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int iter = 0; iter < max_count; ++iter) {
      // Filter/Unfilter data.
      Filter(buf_copy.get(), width, height, stride, buf.get());
      ApplyUnfilter(Unfilter, width, height, stride, 0, height, buf.get(),
                    NULL);
    }
    total_elapsed += absl::ToUnixMillis(absl::Now()) - start_time;
  }
  const std::string final_crc = GetCRC32C(buf, max_size);

  CHECK_EQ(orig_crc, final_crc);
  return total_elapsed;
}

}  //  namespace

TEST(Filters, TestReconstruction) {
  for (int i = WEBP_FILTER_NONE; i < WEBP_FILTER_LAST; ++i) {
    if (WebPFilters[i] == NULL) continue;
    CHECK(WebPUnfilters[i] != NULL);
    const int64_t start_time = absl::ToUnixMillis(absl::Now());
    fprintf(stderr, "Testing filter = %d, %d times each...\n", i,
            absl::GetFlag(FLAGS_iter_count));
    DoFilterTest(WebPFilters[i], WebPUnfilters[i]);
    const int64_t end_time = absl::ToUnixMillis(absl::Now());
    absl::FPrintF(stderr, "Finished testing filter = %d. Time taken = %d ms\n",
                  i, end_time - start_time);
  }
}

TEST_P(FiltersTest, TestLargeReconstruction) {
  const int max_count = absl::GetFlag(FLAGS_iter_count) / 2;
  for (int i = WEBP_FILTER_NONE; i < WEBP_FILTER_LAST; ++i) {
    if (WebPFilters[i] == NULL) continue;
    CHECK(WebPUnfilters[i] != NULL);
    const int64_t total_elapsed =
        DoLargeFilterTest(WebPFilters[i], WebPUnfilters[i], max_count);
    absl::FPrintF(stderr, "filter = %d. Elapsed time: %d ms\n", i,
                  total_elapsed);
  }
}

INSTANTIATE_TEST_SUITE_P(Tests, FiltersTest, ::testing::ValuesIn(kCPUInfos));

TEST(Filters, QuantizeAndDequantizeLevelsBounds) {
  uint8_t data[64] = {0, 128, 255};
  // Invalid WebPDequantizeLevels parameters.
  EXPECT_EQ(0, WebPDequantizeLevels(NULL, 4, 4, 4, 50));
  EXPECT_EQ(0, WebPDequantizeLevels(data, 0, 4, 4, 50));
  EXPECT_EQ(0, WebPDequantizeLevels(data, 4, 0, 4, 50));
  EXPECT_EQ(0, WebPDequantizeLevels(data, 4, 4, 3, 50));  // stride < width
  EXPECT_EQ(0, WebPDequantizeLevels(data, 4, 4, -4, 50));
  EXPECT_EQ(0, WebPDequantizeLevels(data, 4, 4, 4, -1));
  EXPECT_EQ(0, WebPDequantizeLevels(data, 4, 4, 4, 101));

  // Valid dequantization with <= 2 levels and > 2 levels.
  memset(data, 128, sizeof(data));
  EXPECT_EQ(1, WebPDequantizeLevels(data, 4, 4, 4, 50));
  for (int i = 0; i < 16; ++i) data[i] = (i % 3) * 100;
  EXPECT_EQ(1, WebPDequantizeLevels(data, 4, 4, 4, 50));

  // The last row only needs 'width' bytes: with a stride of 9, a 5x4 area ends
  // after 3 * 9 + 5 bytes.
  std::vector<uint8_t> area(3 * 9 + 5);
  for (size_t i = 0; i < area.size(); ++i) area[i] = (i % 3) * 100;
  EXPECT_EQ(1, WebPDequantizeLevels(area.data(), 5, 4, 9, 100));

  // QuantizeLevels bounds checks (including negative width/height).
  EXPECT_EQ(0, QuantizeLevels(NULL, 4, 4, 4, NULL));
  EXPECT_EQ(0, QuantizeLevels(data, 0, 4, 4, NULL));
  EXPECT_EQ(0, QuantizeLevels(data, 4, 0, 4, NULL));
  EXPECT_EQ(0, QuantizeLevels(data, -4, 4, 4, NULL));
  EXPECT_EQ(0, QuantizeLevels(data, 4, -4, 4, NULL));
  EXPECT_EQ(0, QuantizeLevels(data, 4, 4, 1, NULL));
  EXPECT_EQ(0, QuantizeLevels(data, 4, 4, 257, NULL));
  EXPECT_EQ(1, QuantizeLevels(data, 4, 4, 4, NULL));
}
