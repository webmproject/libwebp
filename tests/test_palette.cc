// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for palette utilities.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "gtest/gtest.h"
#include "src/webp/encode.h"
#include "src/webp/format_constants.h"
#include "src/webp/types.h"

extern "C" {
#include "src/utils/palette.h"
}

namespace {

constexpr uint32_t ColorForIndex(int index) {
  return 0xff000000u | static_cast<uint32_t>(index);
}

void FillSolidRows(std::vector<uint32_t>& argb, int width, int& y, int num_rows,
                   uint32_t color) {
  std::fill_n(argb.data() + static_cast<size_t>(y) * width,
              static_cast<size_t>(num_rows) * width, color);
  y += num_rows;
}

void FillCheckerboardRows(std::vector<uint32_t>& argb, int width, int& y,
                          int num_rows, uint32_t color0, uint32_t color1) {
  for (int r = 0; r < num_rows; ++r, ++y) {
    uint32_t* const row = argb.data() + static_cast<size_t>(y) * width;
    for (int x = 0; x < width; ++x) {
      row[x] = ((x + y) & 1) ? color1 : color0;
    }
  }
}

// Exercises MinLABestSlot() / MinLACutProfile() / PaletteMinLARefine() across
// the 32-bit overflow boundary for position-weighted cost terms.
//
// Constructs a 256-color image (within WEBP_MAX_DIMENSION) whose 4-connected
// co-occurrence graph is a single path:
//   0 --(550)-- 1 --(17.03M)-- 2 --(550)-- 3 -- ... -- 255
// The sorted input palette [0, 1, ..., 255] is monotonic, so
// PaletteSortMinimizeDeltas() leaves it unchanged and PaletteMinLARefine()
// starts at the global optimum. When evaluating candidate slot j = 255 for
// color 1, j * (2 * left_w - total_w) ~= 255 * 17.03M ~= 4.34B > UINT32_MAX,
// so any accidental 32-bit signed or unsigned multiplication wraps and kicks
// color 1 away from color 2.
TEST(PaletteTest, MinLABestSlotNo32BitOverflow) {
  constexpr int kWidth = 550;
  constexpr int kBigRows = 15500;
  // 1 row of color 0, 1 row of color 1, kBigRows checkerboard of (1, 2),
  // 1 row of color 2, and 253 rows of colors 3..255.
  constexpr int kHeight = 1 + 1 + kBigRows + 1 + 253;
  static_assert(kWidth <= WEBP_MAX_DIMENSION);
  static_assert(kHeight <= WEBP_MAX_DIMENSION);

  std::vector<uint32_t> argb(static_cast<size_t>(kWidth) * kHeight);
  int y = 0;
  FillSolidRows(argb, kWidth, y, 1, ColorForIndex(0));
  FillSolidRows(argb, kWidth, y, 1, ColorForIndex(1));
  FillCheckerboardRows(argb, kWidth, y, kBigRows, ColorForIndex(1),
                       ColorForIndex(2));
  FillSolidRows(argb, kWidth, y, 1, ColorForIndex(2));
  for (int c = 3; c < MAX_PALETTE_SIZE; ++c) {
    FillSolidRows(argb, kWidth, y, 1, ColorForIndex(c));
  }
  ASSERT_EQ(y, kHeight);

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  pic.argb = argb.data();
  pic.argb_stride = kWidth;

  std::array<uint32_t, MAX_PALETTE_SIZE> palette_sorted;
  for (int i = 0; i < MAX_PALETTE_SIZE; ++i) {
    palette_sorted[i] = ColorForIndex(i);
  }

  std::array<uint32_t, MAX_PALETTE_SIZE> palette = {};
  ASSERT_EQ(PaletteSort(kMinLAFromDelta, &pic, palette_sorted.data(),
                        MAX_PALETTE_SIZE, palette.data()),
            1);
  EXPECT_EQ(palette, palette_sorted);
}

}  // namespace
