// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <vector>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "gtest/gtest.h"
#include "libyuv/convert_argb.h"
#include "libyuv/row.h"
#include "sharpyuv/sharpyuv.h"
#include "sharpyuv/sharpyuv_csp.h"
#include "sharpyuv/sharpyuv_gamma.h"
#include "src/dsp/cpu.h"
#include "tests/test_utils.h"

namespace libsharpyuv {
namespace {

constexpr int kLimitedRangeMinY = 16;
constexpr int kLimitedRangeMaxY = 235;
constexpr int kYTolerance = 3;

constexpr int kW = 4;
constexpr int kH = 4;
constexpr int kHalfW = (kW + 1) / 2;
constexpr int kHalfH = (kH + 1) / 2;

// Creates a fully white and fully black buffer, converts them to YUV using
// SharpYuv and checks the resulting YUV values.
template <typename RgbType, typename YuvType>
void TestSharpYuvConvert(int rgb_bit_depth, int yuv_bit_depth) {
  for (const int color : {0, (1 << rgb_bit_depth) - 1}) {
    SCOPED_TRACE(absl::StrCat("color: ", color));

    const std::vector<RgbType> rgb(kW * kH * 3, color);
    const SharpYuvColorSpace color_space = {0.2990f, .1140f, yuv_bit_depth,
                                            kSharpYuvRangeLimited};
    SharpYuvConversionMatrix matrix;
    SharpYuvComputeConversionMatrix(&color_space, &matrix);

    const int rgb_bytes_per_channel = (rgb_bit_depth > 8) ? 2 : 1;
    const int yuv_bytes_per_channel = (yuv_bit_depth > 8) ? 2 : 1;

    std::vector<YuvType> y420(kW * kH);
    std::vector<YuvType> u420(kHalfW * kHalfH);
    std::vector<YuvType> v420(kHalfW * kHalfH);
    ASSERT_TRUE(SharpYuvConvert(
        /*r_ptr=*/rgb.data(),
        /*g_ptr=*/rgb.data() + 1,
        /*b_ptr=*/rgb.data() + 2,
        /*rgb_step=*/3 * rgb_bytes_per_channel,
        /*rgb_stride=*/kW * 3 * rgb_bytes_per_channel, rgb_bit_depth,
        /*y_ptr=*/&y420[0],
        /*y_stride=*/kW * yuv_bytes_per_channel, /*u_ptr=*/&u420[0],
        /*u_stride=*/kHalfW * yuv_bytes_per_channel,
        /*v_ptr=*/&v420[0],
        /*v_stride=*/kHalfW * yuv_bytes_per_channel, yuv_bit_depth, kW, kH,
        &matrix));

    const int shift = yuv_bit_depth - 8;
    const int expected_y =
        ((color == 0) ? kLimitedRangeMinY : kLimitedRangeMaxY) << shift;
    const int y_tolerance = (yuv_bit_depth == 8) ? 0 : kYTolerance;
    for (YuvType v : y420) {
      EXPECT_NEAR(v, expected_y, y_tolerance);
    }
    for (YuvType v : u420) {
      EXPECT_EQ(v, 128 << shift);
    }
    for (YuvType v : v420) {
      EXPECT_EQ(v, 128 << shift);
    }
  }
}

TEST(SharpYuvTest, BlackWhiteImage8BitRgbTo8BitYuv) {
  TestSharpYuvConvert<uint8_t, uint8_t>(/*rgb_bit_depth=*/8,
                                        /*yuv_bit_depth=*/8);
}

TEST(SharpYuvTest, BlackWhiteImage16BitRgbTo16BitYuv) {
  for (int rgb_bit_depth : {10, 12, 16}) {
    SCOPED_TRACE(absl::StrCat("rgb_bit_depth: ", rgb_bit_depth));

    for (int yuv_bit_depth : {10, 12}) {
      SCOPED_TRACE(absl::StrCat("yuv_bit_depth: ", yuv_bit_depth));

      TestSharpYuvConvert<uint16_t, uint16_t>(rgb_bit_depth, yuv_bit_depth);
    }
  }
}

TEST(SharpYuvTest, BlackWhiteImage8BitRgbTo16BitYuv) {
  for (int yuv_bit_depth : {10, 12}) {
    SCOPED_TRACE(absl::StrCat("yuv_bit_depth: ", yuv_bit_depth));

    TestSharpYuvConvert<uint8_t, uint16_t>(/*rgb_bit_depth=*/8, yuv_bit_depth);
  }
}

TEST(SharpYuvTest, BlackWhiteImage16BitRgbTo8BitYuv) {
  for (int rgb_bit_depth : {10, 12, 16}) {
    SCOPED_TRACE(absl::StrCat("rgb_bit_depth: ", rgb_bit_depth));
    TestSharpYuvConvert<uint16_t, uint8_t>(rgb_bit_depth, /*yuv_bit_depth=*/8);
  }
}

TEST(SharpYuvTest, SmallImage) {
  for (int w = 1; w < 4; ++w) {
    for (int h = 1; h < 4; ++h) {
      const int half_w = (w + 1) / 2;
      const int half_h = (h + 1) / 2;
      std::vector<uint8_t> rgba(w * h * 4, 0);
      std::vector<uint8_t> y420(w * h);
      std::vector<uint8_t> u420(half_w * half_h);
      std::vector<uint8_t> v420(half_w * half_h);
      ASSERT_TRUE(SharpYuvConvert(
          /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
          /*b_ptr=*/rgba.data() + 2,
          /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
          /*y_ptr=*/&y420[0], /*y_stride=*/w, /*u_ptr=*/&u420[0],
          /*u_stride=*/half_w,
          /*v_ptr=*/&v420[0], /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
          SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full)));
      for (uint8_t v : y420) EXPECT_EQ(v, 0);
      for (uint8_t v : u420) EXPECT_EQ(v, 128);
      for (uint8_t v : v420) EXPECT_EQ(v, 128);
    }
  }
}

TEST(SharpYuvTest, BadDimensions) {
  const int kGoodDimension = INT_MAX - 1;
  const std::vector<int> kDimensions = {-3, 0, INT_MAX, kGoodDimension};
  for (int w : kDimensions) {
    for (int h : kDimensions) {
      if (w == kGoodDimension && h == kGoodDimension) continue;
      const int half_w = w / 2;
      // Small vectors of size 3, as we don't expect the data to actually be
      // accessed.
      std::vector<uint8_t> rgba(3), y420(3), u420(3), v420(3);
      // Should return false (error) as the dimensions are invalid.
      ASSERT_FALSE(SharpYuvConvert(
          /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
          /*b_ptr=*/rgba.data() + 2,
          /*rgb_step=*/4, /*rgb_stride=*/w, /*rgb_bit_depth=*/8,
          /*y_ptr=*/&y420[0], /*y_stride=*/w, /*u_ptr=*/&u420[0],
          /*u_stride=*/half_w,
          /*v_ptr=*/&v420[0], /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
          SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full)));
    }
  }
}

TEST(SharpYuvTest, NegativeStrides) {
  const int w = 1, h = 1;
  const int half_w = (w + 1) / 2;
  const int half_h = (h + 1) / 2;
  std::vector<uint8_t> rgba(w * h * 4, 0);
  std::vector<uint8_t> y420(w * h);
  std::vector<uint8_t> u420(half_w * half_h);
  std::vector<uint8_t> v420(half_w * half_h);
  const auto matrix = SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full);

  // Negative strides are not allowed for the destination buffers.
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/-1, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
      matrix));
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/-1,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
      matrix));
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/-1, /*yuv_bit_depth=*/8, w, h,
      matrix));

  // Negative stride is allowed for the source RGB.
  EXPECT_TRUE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/-4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_h, /*yuv_bit_depth=*/8, w, h,
      matrix));
}

TEST(SharpYuvTest, NullMatrix) {
  const int w = 4, h = 4;
  std::vector<uint8_t> rgb(w * h * 4, 0);
  std::vector<uint8_t> y420(w * h);
  std::vector<uint8_t> u420((w / 2) * (h / 2));
  std::vector<uint8_t> v420((w / 2) * (h / 2));
  EXPECT_FALSE(SharpYuvConvert(rgb.data(), rgb.data() + 1, rgb.data() + 2, 4,
                               w * 4, 8, y420.data(), w, u420.data(), w / 2,
                               v420.data(), w / 2, 8, w, h,
                               /*yuv_matrix=*/nullptr));
}

TEST(SharpYuvTest, SmallStrides) {
  const int w = 4, h = 3;
  const int half_w = (w + 1) / 2;
  const int half_h = (h + 1) / 2;
  std::vector<uint8_t> rgba(w * h * 4, 0);
  std::vector<uint8_t> y420(w * h);
  std::vector<uint8_t> u420(half_w * half_h);
  std::vector<uint8_t> v420(half_w * half_h);
  const auto matrix = SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full);

  // y_stride is too small (must be >= w).
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w - 1, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
      matrix));
  // u_stride is too small (must be >= half_w).
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w - 1,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
      matrix));
  // v_stride is too small (must be >= half_w).
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w - 1, /*yuv_bit_depth=*/8, w, h,
      matrix));

  // rgb_step is 0.
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/0, /*rgb_stride=*/w * 4, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
      matrix));

  // rgb_stride is too small.
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
      /*b_ptr=*/rgba.data() + 2,
      /*rgb_step=*/4, /*rgb_stride=*/w * 4 - 1, /*rgb_bit_depth=*/8,
      /*y_ptr=*/y420.data(), /*y_stride=*/w, /*u_ptr=*/u420.data(),
      /*u_stride=*/half_w,
      /*v_ptr=*/v420.data(), /*v_stride=*/half_w, /*yuv_bit_depth=*/8, w, h,
      matrix));

  std::vector<uint16_t> rgba16(w * h * 4, 0);
  std::vector<uint16_t> y420_16(w * h);
  std::vector<uint16_t> u420_16(half_w * half_h);
  std::vector<uint16_t> v420_16(half_w * half_h);
  // y_stride is too small for 10bit (must be >= w * 2).
  EXPECT_FALSE(SharpYuvConvert(
      /*r_ptr=*/rgba16.data(), /*g_ptr=*/rgba16.data() + 1,
      /*b_ptr=*/rgba16.data() + 2,
      /*rgb_step=*/4 * 2, /*rgb_stride=*/w * 4 * 2, /*rgb_bit_depth=*/10,
      /*y_ptr=*/y420_16.data(), /*y_stride=*/w * 2 - 2,
      /*u_ptr=*/u420_16.data(),
      /*u_stride=*/half_w * 2,
      /*v_ptr=*/v420_16.data(), /*v_stride=*/half_w * 2, /*yuv_bit_depth=*/10,
      w, h, matrix));
}

void ExpectMatricesEqual(const SharpYuvConversionMatrix& matrix1,
                         const SharpYuvConversionMatrix& matrix2) {
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(matrix1.rgb_to_y[i], matrix2.rgb_to_y[i]);
    EXPECT_EQ(matrix1.rgb_to_u[i], matrix2.rgb_to_u[i]);
    EXPECT_EQ(matrix1.rgb_to_v[i], matrix2.rgb_to_v[i]);
  }
}

// Check that the matrices created by SharpYuvComputeConversionMatrix for
// various colorspaces matches the precomputed matrices.

TEST(CreateSharpYuvConversionMatrix, Rec601Limited) {
  const SharpYuvColorSpace yuv_coeff{0.2990f, 0.1140f, 8,
                                     kSharpYuvRangeLimited};
  SharpYuvConversionMatrix computed_matrix;
  SharpYuvComputeConversionMatrix(&yuv_coeff, &computed_matrix);

  const SharpYuvConversionMatrix* reference_matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Limited);
  ExpectMatricesEqual(computed_matrix, *reference_matrix);
}

TEST(CreateSharpYuvConversionMatrix, Rec601Full) {
  const SharpYuvColorSpace yuv_coeff{0.2990f, 0.1140f, 8, kSharpYuvRangeFull};
  SharpYuvConversionMatrix computed_matrix;
  SharpYuvComputeConversionMatrix(&yuv_coeff, &computed_matrix);

  const SharpYuvConversionMatrix* reference_matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Full);
  ExpectMatricesEqual(computed_matrix, *reference_matrix);
}

TEST(CreateSharpYuvConversionMatrix, Rec709Limited) {
  const SharpYuvColorSpace yuv_coeff{0.2126f, 0.0722f, 8,
                                     kSharpYuvRangeLimited};
  SharpYuvConversionMatrix computed_matrix;
  SharpYuvComputeConversionMatrix(&yuv_coeff, &computed_matrix);

  const SharpYuvConversionMatrix* reference_matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Limited);
  ExpectMatricesEqual(computed_matrix, *reference_matrix);
}

TEST(CreateSharpYuvConversionMatrix, Rec709Full) {
  const SharpYuvColorSpace yuv_coeff{0.2126f, 0.0722f, 8, kSharpYuvRangeFull};
  SharpYuvConversionMatrix computed_matrix;
  SharpYuvComputeConversionMatrix(&yuv_coeff, &computed_matrix);

  const SharpYuvConversionMatrix* reference_matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Full);
  ExpectMatricesEqual(computed_matrix, *reference_matrix);
}

TEST(CreateSharpYuvConversionMatrix, ClampsBitDepth) {
  for (const SharpYuvRange range :
       {kSharpYuvRangeFull, kSharpYuvRangeLimited}) {
    SCOPED_TRACE(absl::StrCat("range: ", range));
    const auto compute = [range](int bit_depth) {
      const SharpYuvColorSpace yuv_coeff{0.2990f, 0.1140f, bit_depth, range};
      SharpYuvConversionMatrix matrix;
      SharpYuvComputeConversionMatrix(&yuv_coeff, &matrix);
      return matrix;
    };

    const SharpYuvConversionMatrix expected8 = compute(8);
    const SharpYuvConversionMatrix expected10 = compute(10);
    const SharpYuvConversionMatrix expected12 = compute(12);
    const SharpYuvConversionMatrix* const reference8 =
        SharpYuvGetConversionMatrix(range == kSharpYuvRangeFull
                                        ? kSharpYuvMatrixRec601Full
                                        : kSharpYuvMatrixRec601Limited);
    ASSERT_NE(reference8, nullptr);
    ExpectMatricesEqual(expected8, *reference8);
    EXPECT_EQ(expected8.rgb_to_u[3], 128 << 16);
    EXPECT_EQ(expected10.rgb_to_u[3], 512 << 16);
    EXPECT_EQ(expected12.rgb_to_u[3], 2048 << 16);

    for (const int bit_depth : {INT_MIN, -1, 0, 7}) {
      SCOPED_TRACE(absl::StrCat("bit_depth: ", bit_depth));
      ExpectMatricesEqual(compute(bit_depth), expected8);
    }
    for (const int bit_depth : {13, 16, 31, 32, INT_MAX}) {
      SCOPED_TRACE(absl::StrCat("bit_depth: ", bit_depth));
      ExpectMatricesEqual(compute(bit_depth), expected12);
    }
  }
}

uint8_t RGBToYUVComponent(const uint8_t rgb[3], const int coeffs[4]) {
  const int luma = coeffs[0] * (int)rgb[0] + coeffs[1] * (int)rgb[1] +
                   coeffs[2] * (int)rgb[2] + coeffs[3];
  return std::clamp(std::lround((float)luma / (1 << 16)), 0l, 255l);
}

std::array<uint8_t, 3> RgbToYuv(const std::array<uint8_t, 3>& rgb,
                                const SharpYuvConversionMatrix& matrix) {
  std::array<uint8_t, 3> yuv;
  yuv[0] = RGBToYUVComponent(rgb.data(), matrix.rgb_to_y);
  yuv[1] = RGBToYUVComponent(rgb.data(), matrix.rgb_to_u);
  yuv[2] = RGBToYUVComponent(rgb.data(), matrix.rgb_to_v);
  return yuv;
}

void CheckGray(const SharpYuvConversionMatrix& matrix) {
  for (int gray_level = 0; gray_level < 256; ++gray_level) {
    const std::array<uint8_t, 3> rgb = {
        (uint8_t)gray_level, (uint8_t)gray_level, (uint8_t)gray_level};
    const std::array<uint8_t, 3> yuv = RgbToYuv(rgb, matrix);
    ASSERT_EQ(yuv[1], 128) << "bad u value for gray level " << gray_level;
    ASSERT_EQ(yuv[2], 128) << "bad v value for gray level " << gray_level;
  }
}

// Check that converting gray to YUV keeps it gray (u and v are 128).
TEST(CreateSharpYuvConversionMatrix, GrayStaysGray) {
  for (int i = 0; i < kSharpYuvMatrixNum; ++i) {
    CheckGray(*SharpYuvGetConversionMatrix((SharpYuvMatrixType)i));

    const SharpYuvColorSpace yuv_coeff{0.2990f, 0.1140f, 8,
                                       kSharpYuvRangeLimited};
    SharpYuvConversionMatrix matrix;
    SharpYuvComputeConversionMatrix(&yuv_coeff, &matrix);
    CheckGray(matrix);
  }
}

void TestGammaToLinearAndBack(int bit_depth, int tolerance, int tc) {
  if (tc == 0 || tc == 2 || tc == 3) return;
  const SharpYuvTransferFunctionType transfer_type =
      static_cast<SharpYuvTransferFunctionType>(tc);
  CHECK_LE(bit_depth, 16);
  SCOPED_TRACE(absl::StrCat("transfer characteristics: ", tc));
  SCOPED_TRACE(absl::StrCat("bit_depth: ", bit_depth));
  float total_disto = 0;
  int max_disto = 0;
  bool has_errors = false;
  int error_count = 0;
  int num_values = 1 << bit_depth;
  for (int v = 0; v < num_values; ++v) {
    const uint32_t linear = SharpYuvGammaToLinear(v, bit_depth, transfer_type);
    const uint16_t gamma =
        SharpYuvLinearToGamma(linear, bit_depth, transfer_type);
    const int disto = std::abs(gamma - v);
    if (disto != 0) {
      ++error_count;
    }
    total_disto += disto;
    if (disto > max_disto) max_disto = disto;
    // Only print the first error for conciseness but keep going to compute
    // and print stats and check average disto.
    if (!has_errors) {
      EXPECT_NEAR(gamma, v, tolerance);
      if (disto > tolerance) has_errors = true;
    }
  }
  const float avg_disto = total_disto / num_values;
  LOG(INFO) << "Bit depth " << bit_depth << " and transfer function "
            << (int)transfer_type << ", average disto: " << avg_disto
            << ", count with error: " << error_count << " ("
            << (float)error_count * 100 / num_values
            << "%), max error: " << max_disto;
  EXPECT_LE(avg_disto, tolerance / 2.f);
}

TEST(SharpYuvGammaToLinear, ToLinearAndBack8) {
  SharpYuvInitGammaTables();
  constexpr std::array<int, (int)kSharpYuvTransferFunctionNum> kTolerances = {
      0, 1, 0, 0, 1, 3, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1, 14, 2, 3};
  for (int tc = 0; tc < kTolerances.size(); ++tc) {
    TestGammaToLinearAndBack(/*bit_depth=*/8, kTolerances[tc], tc);
  }
}

TEST(SharpYuvGammaToLinear, ToLinearAndBack10) {
  SharpYuvInitGammaTables();
  constexpr std::array<int, (int)kSharpYuvTransferFunctionNum> kTolerances = {
      0, 1, 0, 0, 4, 15, 1, 0, 0, 5, 3, 0, 0, 2, 1, 1, 56, 10, 13};
  for (int tc = 0; tc < kTolerances.size(); ++tc) {
    TestGammaToLinearAndBack(/*bit_depth=*/10, kTolerances[tc], tc);
  }
}

TEST(SharpYuvGammaToLinear, ToLinearAndBack12) {
  SharpYuvInitGammaTables();
  constexpr std::array<int, (int)kSharpYuvTransferFunctionNum> kTolerances = {
      0, 1, 0, 0, 19, 60, 1, 0, 0, 20, 13, 0, 0, 3, 1, 1, 226, 42, 52};
  for (int tc = 0; tc < kTolerances.size(); ++tc) {
    TestGammaToLinearAndBack(/*bit_depth=*/12, kTolerances[tc], tc);
  }
}

TEST(SharpYuvGammaToLinear, ToLinearAndBack14) {
  SharpYuvInitGammaTables();
  constexpr std::array<int, (int)kSharpYuvTransferFunctionNum> kTolerances = {
      0, 2, 0, 0, 77, 243, 2, 0, 0, 82, 52, 1, 1, 12, 2, 2, 906, 170, 209};
  for (int tc = 0; tc < kTolerances.size(); ++tc) {
    TestGammaToLinearAndBack(/*bit_depth=*/14, kTolerances[tc], tc);
  }
}

TEST(SharpYuvGammaToLinear, ToLinearAndBack16) {
  SharpYuvInitGammaTables();
  constexpr std::array<int, (int)kSharpYuvTransferFunctionNum> kTolerances = {
      0, 7, 0, 0, 309, 974, 7, 2, 0, 328, 207, 2, 2, 60, 7, 7, 3624, 681, 837};
  for (int tc = 0; tc < kTolerances.size(); ++tc) {
    TestGammaToLinearAndBack(/*bit_depth=*/16, kTolerances[tc], tc);
  }
}

// Check that the liner->gamma function has the right shape, i.e. it's mostly
// above the y=x diagonal.
// This detects bugs where the linear->gamma and
// gamma->linear implementations are swapped.
TEST(SharpYuvGammaToLinear, ToGammaHasCorrectShape) {
  SharpYuvInitGammaTables();

  for (int tc = 0; tc < kSharpYuvTransferFunctionNum; ++tc) {
    if (tc == 0 || tc == 2 || tc == 3) continue;
    SCOPED_TRACE(absl::StrCat("transfer characteristics: ", tc));

    for (int linear = 0; linear < std::numeric_limits<uint16_t>::max();
         linear += 1000) {
      const uint16_t gamma = SharpYuvLinearToGamma(
          linear, 16, static_cast<SharpYuvTransferFunctionType>(tc));

      if (tc == kSharpYuvTransferFunctionSmpte428 && linear > 60000) {
        continue;  // Smpte428 is a bit below the y=x diagonal at the high end.
      }

      // Check the point is above (or at) the y=x diagonal.
      ASSERT_GE(gamma, linear);
    }
  }
}

TEST(SharpYuvGammaToLinear, ClampsOutOfRangeInputs) {
  SharpYuvInitGammaTables();

  for (const SharpYuvTransferFunctionType tf :
       {kSharpYuvTransferFunctionBt709, kSharpYuvTransferFunctionSrgb}) {
    EXPECT_EQ(SharpYuvGammaToLinear(257, 8, tf),
              SharpYuvGammaToLinear(255, 8, tf));
    EXPECT_EQ(SharpYuvGammaToLinear(UINT16_MAX, 8, tf),
              SharpYuvGammaToLinear(255, 8, tf));
    EXPECT_EQ(SharpYuvLinearToGamma(65792, 8, tf),
              SharpYuvLinearToGamma(1u << 16, 8, tf));
    EXPECT_EQ(SharpYuvLinearToGamma(UINT32_MAX, 8, tf),
              SharpYuvLinearToGamma(1u << 16, 8, tf));
    for (const int bd : {INT_MIN, -1, 0}) {
      EXPECT_EQ(SharpYuvGammaToLinear(257, bd, tf),
                SharpYuvGammaToLinear(1, 1, tf));
      EXPECT_EQ(SharpYuvLinearToGamma(65792, bd, tf),
                SharpYuvLinearToGamma(1u << 16, 1, tf));
    }
    for (const int bd : {17, 32, INT_MAX}) {
      EXPECT_EQ(SharpYuvGammaToLinear(UINT16_MAX, bd, tf),
                SharpYuvGammaToLinear(UINT16_MAX, 16, tf));
      EXPECT_EQ(SharpYuvLinearToGamma(UINT32_MAX, bd, tf),
                SharpYuvLinearToGamma(1u << 16, 16, tf));
    }
  }

  for (const SharpYuvTransferFunctionType tf :
       {kSharpYuvTransferFunctionHlg, kSharpYuvTransferFunctionIec61966,
        kSharpYuvTransferFunctionSmpte428}) {
    EXPECT_EQ(SharpYuvGammaToLinear(257, 8, tf),
              SharpYuvGammaToLinear(255, 8, tf));
    EXPECT_EQ(SharpYuvLinearToGamma(UINT32_MAX, 8, tf), 255);
    EXPECT_EQ(SharpYuvLinearToGamma(UINT32_MAX, 16, tf), UINT16_MAX);
    for (const int bd : {INT_MIN, -1, 0}) {
      EXPECT_EQ(SharpYuvGammaToLinear(257, bd, tf),
                SharpYuvGammaToLinear(1, 1, tf));
      EXPECT_EQ(SharpYuvLinearToGamma(UINT32_MAX, bd, tf), 1);
    }
    for (const int bd : {17, 32, INT_MAX}) {
      EXPECT_EQ(SharpYuvGammaToLinear(UINT16_MAX, bd, tf),
                SharpYuvGammaToLinear(UINT16_MAX, 16, tf));
      EXPECT_EQ(SharpYuvLinearToGamma(UINT32_MAX, bd, tf), UINT16_MAX);
    }
  }

  // Linear transfer returns the input without clamping to bit_depth.
  EXPECT_EQ(SharpYuvGammaToLinear(257, 0, kSharpYuvTransferFunctionLinear),
            257u);
  EXPECT_EQ(SharpYuvLinearToGamma(65792, 0, kSharpYuvTransferFunctionLinear),
            256);

  // SMPTE 428 linear values above 65536 are preserved on the float path.
  EXPECT_EQ(
      SharpYuvGammaToLinear(UINT16_MAX, 16, kSharpYuvTransferFunctionSmpte428),
      71501u);
  EXPECT_LT(
      SharpYuvLinearToGamma(1u << 16, 16, kSharpYuvTransferFunctionSmpte428),
      UINT16_MAX);
  EXPECT_EQ(SharpYuvLinearToGamma(71501, 16, kSharpYuvTransferFunctionSmpte428),
            UINT16_MAX);
  EXPECT_EQ(SharpYuvLinearToGamma(71501, 8, kSharpYuvTransferFunctionSmpte428),
            255);
}

TEST(SharpYuvTest, Issue508312479) {
  const int width = 4;
  const int height = 4;
  const int rgb_bit_depth = 10;  // declared 10-bit RGB
  const int yuv_bit_depth = 8;
  const int rgb_bps = 2;  // 2 bytes per sample
  const int yuv_bps = 1;  // 8-bit YUV -> 1 byte per sample

  const int rgb_step = 3 * rgb_bps;
  const int rgb_stride = rgb_step * width;
  const int y_stride = yuv_bps * width;
  const int uv_stride = yuv_bps * ((width + 1) / 2);

  const size_t rgb_buf_size = (size_t)rgb_stride * (size_t)height;
  const size_t y_size = (size_t)y_stride * (size_t)height;
  const size_t u_size = (size_t)uv_stride * (size_t)((height + 1) / 2);
  const size_t v_size = u_size;

  // The RGB buffer is filled with 16 bit values of 0x7777 which exceeds the
  // 10-bit range.
  std::vector<uint8_t> rgb_buf(rgb_buf_size, 0x77);
  std::vector<uint8_t> y_buf(y_size);
  std::vector<uint8_t> u_buf(u_size);
  std::vector<uint8_t> v_buf(v_size);

  const uint8_t* r = rgb_buf.data() + 0 * rgb_bps;
  const uint8_t* g = rgb_buf.data() + 1 * rgb_bps;
  const uint8_t* b = rgb_buf.data() + 2 * rgb_bps;

  const SharpYuvConversionMatrix* matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Limited);
  ASSERT_NE(matrix, nullptr);

  // This should not crash.
  EXPECT_TRUE(SharpYuvConvert(r, g, b, rgb_step, rgb_stride, rgb_bit_depth,
                              y_buf.data(), y_stride, u_buf.data(), uv_stride,
                              v_buf.data(), uv_stride, yuv_bit_depth, width,
                              height, matrix));
}

TEST(SharpYuvTest, Issue515389025) {
  const int width = 4;
  const int height = 4;
  const int rgb_bit_depth = 12;
  const int yuv_bit_depth = 12;

  // Fill with 12 bit max, to check for potential overflows.
  std::vector<uint16_t> r_buf(width * height, 4095);
  std::vector<uint16_t> g_buf(width * height, 4095);
  std::vector<uint16_t> b_buf(width * height, 4095);

  const int half_w = (width + 1) / 2;
  const int half_h = (height + 1) / 2;
  std::vector<uint16_t> y_buf(width * height);
  std::vector<uint16_t> u_buf(half_w * half_h);
  std::vector<uint16_t> v_buf(half_w * half_h);

  const SharpYuvConversionMatrix* matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Full);
  ASSERT_NE(matrix, nullptr);

  // This should not crash/trigger UBSan.
  EXPECT_TRUE(SharpYuvConvert(
      r_buf.data(), g_buf.data(), b_buf.data(),
      /*rgb_step=*/2, /*rgb_stride=*/width * 2, rgb_bit_depth, y_buf.data(),
      /*y_stride=*/width * 2, u_buf.data(), /*u_stride=*/half_w * 2,
      v_buf.data(), /*v_stride=*/half_w * 2, yuv_bit_depth, width, height,
      matrix));
}

TEST(SharpYuvTest, ReservedTransferFunctionTypesRejected) {
  const int w = 2, h = 2;
  std::vector<uint8_t> rgba(w * h * 4, 128);
  std::vector<uint8_t> y(w * h), u(1), v(1);
  const SharpYuvConversionMatrix* const matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Full);
  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(matrix, &options));

  for (int bad_tf : {-1, 0, 2, 3, (int)kSharpYuvTransferFunctionNum}) {
    options.transfer_type = static_cast<SharpYuvTransferFunctionType>(bad_tf);
    EXPECT_FALSE(SharpYuvConvertWithOptions(
        rgba.data(), rgba.data() + 1, rgba.data() + 2, 4, w * 4, 8, y.data(), w,
        u.data(), 1, v.data(), 1, 8, w, h, &options))
        << "bad_tf=" << bad_tf;
  }
}

TEST(SharpYuvTest, DefaultTransferFunctionIsBt709) {
  const SharpYuvConversionMatrix* const matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Full);
  ASSERT_NE(matrix, nullptr);
  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(matrix, &options));
  EXPECT_EQ(options.transfer_type, kSharpYuvTransferFunctionBt709);

  // Conversion with default options (SharpYuvConvert) is bit-identical to
  // SharpYuvConvertWithOptions with kSharpYuvTransferFunctionBt709.
  constexpr int kWidth = 8, kHeight = 8;
  std::vector<uint8_t> rgb(kWidth * kHeight * 4);
  for (size_t i = 0; i < rgb.size(); ++i) {
    rgb[i] = static_cast<uint8_t>((i * 37 + 13) & 0xff);
  }
  std::vector<uint8_t> y_default(kWidth * kHeight);
  std::vector<uint8_t> u_default((kWidth / 2) * (kHeight / 2));
  std::vector<uint8_t> v_default((kWidth / 2) * (kHeight / 2));
  std::vector<uint8_t> y_709(kWidth * kHeight);
  std::vector<uint8_t> u_709((kWidth / 2) * (kHeight / 2));
  std::vector<uint8_t> v_709((kWidth / 2) * (kHeight / 2));

  ASSERT_TRUE(SharpYuvConvert(rgb.data(), rgb.data() + 1, rgb.data() + 2, 4,
                              kWidth * 4, 8, y_default.data(), kWidth,
                              u_default.data(), kWidth / 2, v_default.data(),
                              kWidth / 2, 8, kWidth, kHeight, matrix));
  ASSERT_TRUE(SharpYuvConvertWithOptions(
      rgb.data(), rgb.data() + 1, rgb.data() + 2, 4, kWidth * 4, 8,
      y_709.data(), kWidth, u_709.data(), kWidth / 2, v_709.data(), kWidth / 2,
      8, kWidth, kHeight, &options));

  EXPECT_EQ(y_default, y_709);
  EXPECT_EQ(u_default, u_709);
  EXPECT_EQ(v_default, v_709);
}

const libyuv::YuvConstants* GetLibYuvMatrix(SharpYuvMatrixType type) {
  switch (type) {
    case kSharpYuvMatrixWebp:
    case kSharpYuvMatrixRec601Limited:
      return &libyuv::kYvuI601Constants;
    case kSharpYuvMatrixRec601Full:
      return &libyuv::kYvuJPEGConstants;
    case kSharpYuvMatrixRec709Limited:
      return &libyuv::kYvuH709Constants;
    case kSharpYuvMatrixRec709Full:
      return &libyuv::kYvuF709Constants;
    default:
      CHECK(false) << "Unsupported matrix type";
  }
}

// Convert a blue image to YUV and back to RGB using various color spaces and
// check we get the color back.
TEST(SharpYuvTest, BlueImage) {
  for (const auto matrix_type :
       {kSharpYuvMatrixRec601Limited, kSharpYuvMatrixRec601Full,
        kSharpYuvMatrixRec709Limited, kSharpYuvMatrixRec709Full}) {
    std::vector<uint8_t> rgba(kW * kH * 4, 0);
    for (int i = 0; i < kW * kH; ++i) {
      // Fill with opaque blue.
      rgba[4 * i + 0] = 0;
      rgba[4 * i + 1] = 0;
      rgba[4 * i + 2] = 255;
      rgba[4 * i + 3] = 255;
    }

    std::vector<uint8_t> y420(kW * kH);
    std::vector<uint8_t> u420(kHalfW * kHalfH);
    std::vector<uint8_t> v420(kHalfW * kHalfH);
    ASSERT_TRUE(SharpYuvConvert(
        /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
        /*b_ptr=*/rgba.data() + 2,
        /*rgb_step=*/4, /*rgb_stride=*/kW * 4, /*rgb_bit_depth=*/8,
        /*y_ptr=*/&y420[0], /*y_stride=*/kW, /*u_ptr=*/&u420[0],
        /*u_stride=*/kHalfW,
        /*v_ptr=*/&v420[0], /*v_stride=*/kHalfW, /*yuv_bit_depth=*/8, kW, kH,
        SharpYuvGetConversionMatrix(matrix_type)));

    // Use libyuv to convert back to RGB.
    std::vector<uint8_t> reconstructed_rgba(kW * kH * 4);
    ASSERT_EQ(libyuv::I420ToARGBMatrix(&y420[0], kW, &v420[0], kHalfW, &u420[0],
                                       kHalfW, &reconstructed_rgba[0], kW * 4,
                                       GetLibYuvMatrix(matrix_type), kW, kH),
              0);

    // Rec709Limited needs a larger tolerance because of inexact conversion in
    // libyuv by default.
    const int tolerance =
        (matrix_type == kSharpYuvMatrixRec709Limited) ? 12 : 2;
    for (size_t i = 0; i < rgba.size(); ++i) {
      EXPECT_NEAR(reconstructed_rgba[i], rgba[i], tolerance)
          << "for matrix type " << matrix_type << " at index " << i;
    }
  }
}

TEST(SharpYuvTest, ToYuvAndBack) {
  const auto matrix_type = kSharpYuvMatrixRec601Full;
  std::vector<uint8_t> rgba(kW * kH * 4, 255);
  std::vector<uint8_t> y420(kW * kH);
  std::vector<uint8_t> u420(kHalfW * kHalfH);
  std::vector<uint8_t> v420(kHalfW * kHalfH);

  int total_disto = 0;
  int num = 0;
  // Try lots of different colors (all of them is a bit slow) and check we get
  // back the same color with a tolerance of 2.
  for (int r = 0; r < 256; r += 4) {
    for (int g = 0; g < 256; g += 2) {
      for (int b = 0; b < 256; b += 1) {
        SCOPED_TRACE(absl::StrFormat("for rgb(%d, %d, %d)", r, g, b));

        // Fill with color.
        for (int i = 0; i < kW * kH; ++i) {
          rgba[4 * i + 0] = r;
          rgba[4 * i + 1] = g;
          rgba[4 * i + 2] = b;
        }

        ASSERT_TRUE(SharpYuvConvert(
            /*r_ptr=*/rgba.data(), /*g_ptr=*/rgba.data() + 1,
            /*b_ptr=*/rgba.data() + 2,
            /*rgb_step=*/4, /*rgb_stride=*/kW * 4, /*rgb_bit_depth=*/8,
            /*y_ptr=*/&y420[0], /*y_stride=*/kW, /*u_ptr=*/&u420[0],
            /*u_stride=*/kHalfW,
            /*v_ptr=*/&v420[0], /*v_stride=*/kHalfW, /*yuv_bit_depth=*/8, kW,
            kH, SharpYuvGetConversionMatrix(matrix_type)));

        // Use libyuv to convert back to RGB.
        std::vector<uint8_t> reconstructed_rgba(kW * kH * 4);
        ASSERT_EQ(
            libyuv::I420ToARGBMatrix(&y420[0], kW, &v420[0], kHalfW, &u420[0],
                                     kHalfW, &reconstructed_rgba[0], kW * 4,
                                     GetLibYuvMatrix(matrix_type), kW, kH),
            0);

        constexpr int kTolerance = 2;
        ASSERT_NEAR(reconstructed_rgba[0], r, kTolerance);
        ASSERT_NEAR(reconstructed_rgba[1], g, kTolerance);
        ASSERT_NEAR(reconstructed_rgba[2], b, kTolerance);

        total_disto += std::abs(reconstructed_rgba[0] - r) +
                       std::abs(reconstructed_rgba[1] - g) +
                       std::abs(reconstructed_rgba[2] - b);
        num += 3;
      }
    }
  }
  const float avg_disto = (float)total_disto / num;
  LOG(INFO) << "Average disto: " << avg_disto;
  EXPECT_LT(avg_disto, 0.43);
}

void RgbaToYuv(const std::vector<uint8_t>& rgb,
               const SharpYuvConversionMatrix& matrix, std::vector<uint8_t>& y,
               std::vector<uint8_t>& u, std::vector<uint8_t>& v) {
  CHECK_EQ(rgb.size() % 4, 0);
  const int num_pixels = rgb.size() / 4;
  for (int i = 0; i < num_pixels; ++i) {
    y[i] = RGBToYUVComponent(&(rgb[4 * i]), matrix.rgb_to_y);
    u[i] = RGBToYUVComponent(&(rgb[4 * i]), matrix.rgb_to_u);
    v[i] = RGBToYUVComponent(&(rgb[4 * i]), matrix.rgb_to_v);
  }
}

// Convert to YUV using libsharpyuv's matrices then converts back to rgb
// using libyuv and checks that we get back the original.
TEST(CreateSharpYuvConversionMatrix, ToYuvAndBack) {
  for (const auto matrix_type :
       {kSharpYuvMatrixRec601Limited, kSharpYuvMatrixRec601Full,
        kSharpYuvMatrixRec709Limited, kSharpYuvMatrixRec709Full}) {
    constexpr int w = 2;
    constexpr int h = 2;
    const std::vector<uint8_t> rgba = {
        0,   0,   0,   255,  //
        255, 255, 255, 255,  //
        255, 0,   0,   255,  //
        24,  210, 53,  255,  //
    };

    std::vector<uint8_t> y(w * h);
    std::vector<uint8_t> u(w * h);
    std::vector<uint8_t> v(w * h);

    const auto matrix = *SharpYuvGetConversionMatrix(matrix_type);
    RgbaToYuv(rgba, matrix, y, u, v);

    // Use libyuv to convert back YUV to RGB.
    std::vector<uint8_t> reconstructed_rgba(w * h * 4);
    ASSERT_EQ(libyuv::I444ToARGBMatrix(&y[0], w, &v[0], w, &u[0], w,
                                       &reconstructed_rgba[0], w * 4,
                                       GetLibYuvMatrix(matrix_type), w, h),
              0);

    // Rec709Limited needs a larger tolerance because of inexact conversion in
    // libyuv by default.
    const int tolerance = (matrix_type == kSharpYuvMatrixRec709Limited) ? 7 : 1;
    for (size_t i = 0; i < rgba.size(); ++i) {
      EXPECT_NEAR(reconstructed_rgba[i], rgba[i], tolerance)
          << "for matrix type " << matrix_type << " at index " << i;
    }
  }
}

TEST(SharpYuvTest, ScratchSizeOverflow) {
  const SharpYuvConversionMatrix* const matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Full);
  ASSERT_NE(matrix, nullptr);
  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(matrix, &options));

  const uint8_t rgb[12] = {10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120};
  uint8_t y[4] = {0};
  uint8_t u[4] = {0};
  uint8_t v[4] = {0};

  // Check with small valid dimensions.
  EXPECT_TRUE(SharpYuvConvertWithOptions(
      rgb, rgb + 1, rgb + 2, /*rgb_step=*/3, /*rgb_stride=*/6,
      /*rgb_bit_depth=*/8, y, /*y_stride=*/2, u, /*u_stride=*/1, v,
      /*v_stride=*/1, /*yuv_bit_depth=*/8, /*width=*/2, /*height=*/2,
      &options));

  // Test with dimensions where width * (7 * height + 19) == 2^64 + 44, which
  // would wrap modulo 2^64 to 44 bytes if scratch byte size is unchecked.
  constexpr int kLargeWidth = 1232362948;
  constexpr int kLargeHeight = 2138370968;
  constexpr int kLargeHalfWidth = (kLargeWidth + 1) / 2;
  EXPECT_FALSE(SharpYuvConvertWithOptions(
      rgb, rgb + 1, rgb + 2, /*rgb_step=*/1, /*rgb_stride=*/kLargeWidth,
      /*rgb_bit_depth=*/8, y, /*y_stride=*/kLargeWidth, u,
      /*u_stride=*/kLargeHalfWidth, v, /*v_stride=*/kLargeHalfWidth,
      /*yuv_bit_depth=*/8, kLargeWidth, kLargeHeight, &options));

  // Maximum non-INT_MAX dimensions where scratch byte size also overflows
  // 64-bit size_t while per-plane input/output byte sizes do not.
  constexpr int kMaxDim = INT_MAX - 1;
  constexpr int kMaxHalfDim = (kMaxDim + 1) / 2;
  EXPECT_FALSE(SharpYuvConvertWithOptions(
      rgb, rgb + 1, rgb + 2, /*rgb_step=*/1, /*rgb_stride=*/kMaxDim,
      /*rgb_bit_depth=*/8, y, /*y_stride=*/kMaxDim, u, /*u_stride=*/kMaxHalfDim,
      v, /*v_stride=*/kMaxHalfDim, /*yuv_bit_depth=*/8, kMaxDim, kMaxDim,
      &options));
}

TEST(SharpYuvTest, NegativeStrideAndStepMultiRow) {
  const SharpYuvConversionMatrix* const matrix =
      SharpYuvGetConversionMatrix(kSharpYuvMatrixRec709Full);
  ASSERT_NE(matrix, nullptr);

  // Exercise both odd height (is_last_row) and even height (height - j == 2).
  for (const int dim : {3, 4}) {
    SCOPED_TRACE(absl::StrCat("dim: ", dim));
    const int half_dim = (dim + 1) / 2;
    std::vector<uint8_t> rgb_top_down(dim * dim * 3);
    for (size_t i = 0; i < rgb_top_down.size(); ++i) {
      rgb_top_down[i] = static_cast<uint8_t>((i * 29 + 7) & 0xff);
    }
    std::vector<uint8_t> rgb_flipped(dim * dim * 3);
    for (int r = 0; r < dim; ++r) {
      for (int c = 0; c < dim; ++c) {
        for (int ch = 0; ch < 3; ++ch) {
          rgb_flipped[((dim - 1 - r) * dim + (dim - 1 - c)) * 3 + ch] =
              rgb_top_down[(r * dim + c) * 3 + ch];
        }
      }
    }
    std::vector<uint8_t> y_ref(dim * dim), u_ref(half_dim * half_dim),
        v_ref(half_dim * half_dim);
    std::vector<uint8_t> y_neg(dim * dim), u_neg(half_dim * half_dim),
        v_neg(half_dim * half_dim);
    ASSERT_TRUE(SharpYuvConvert(
        rgb_top_down.data(), rgb_top_down.data() + 1, rgb_top_down.data() + 2,
        /*rgb_step=*/3, /*rgb_stride=*/dim * 3, /*rgb_bit_depth=*/8,
        y_ref.data(), /*y_stride=*/dim, u_ref.data(), /*u_stride=*/half_dim,
        v_ref.data(), /*v_stride=*/half_dim, /*yuv_bit_depth=*/8, dim, dim,
        matrix));
    const uint8_t* const last_pixel = rgb_flipped.data() + (dim * dim - 1) * 3;
    ASSERT_TRUE(SharpYuvConvert(
        last_pixel, last_pixel + 1, last_pixel + 2, /*rgb_step=*/-3,
        /*rgb_stride=*/-dim * 3, /*rgb_bit_depth=*/8, y_neg.data(),
        /*y_stride=*/dim, u_neg.data(), /*u_stride=*/half_dim, v_neg.data(),
        /*v_stride=*/half_dim, /*yuv_bit_depth=*/8, dim, dim, matrix));
    EXPECT_EQ(y_ref, y_neg);
    EXPECT_EQ(u_ref, u_neg);
    EXPECT_EQ(v_ref, v_neg);
  }
}

extern "C" void SharpYuvInit(VP8CPUInfo cpu_info_func);

VP8CPUInfo default_sharpyuv_cpu_info = nullptr;

int SharpYuvCpuInfoOnlyC(CPUFeature /*feature*/) { return 0; }

int SharpYuvCpuInfoNoAvx(CPUFeature feature) {
  if (feature == kAVX || feature == kAVX2) return 0;
  return default_sharpyuv_cpu_info != nullptr
             ? default_sharpyuv_cpu_info(feature)
             : 0;
}

void Convert16BitSharpYuv(int width, int height, int rgb_bit_depth,
                          int yuv_bit_depth,
                          const std::vector<uint16_t>& r_samples,
                          const std::vector<uint16_t>& g_samples,
                          const std::vector<uint16_t>& b_samples,
                          const SharpYuvOptions& options, VP8CPUInfo cpu_info,
                          std::vector<uint8_t>& y_dst,
                          std::vector<uint8_t>& u_dst,
                          std::vector<uint8_t>& v_dst) {
  const int yuv_bytes = (yuv_bit_depth > 8) ? 2 : 1;
  const int y_stride = width * yuv_bytes;
  const int uv_stride = ((width + 1) / 2) * yuv_bytes;
  y_dst.resize(static_cast<size_t>(y_stride) * height);
  u_dst.resize(static_cast<size_t>(uv_stride) * ((height + 1) / 2));
  v_dst.resize(static_cast<size_t>(uv_stride) * ((height + 1) / 2));

  SharpYuvInit(cpu_info);
  ASSERT_TRUE(SharpYuvConvertWithOptions(
      r_samples.data(), g_samples.data(), b_samples.data(),
      /*rgb_step=*/sizeof(uint16_t),
      /*rgb_stride=*/width * static_cast<int>(sizeof(uint16_t)), rgb_bit_depth,
      y_dst.data(), y_stride, u_dst.data(), uv_stride, v_dst.data(), uv_stride,
      yuv_bit_depth, width, height, &options));
}

void ExpectNoWraparound(const std::vector<uint8_t>& ref,
                        const std::vector<uint8_t>& actual, int yuv_bit_depth) {
  ASSERT_EQ(ref.size(), actual.size());
  const int max_allowed_diff = ((1 << yuv_bit_depth) - 1) / 2;
  if (yuv_bit_depth <= 8) {
    for (size_t i = 0; i < ref.size(); ++i) {
      EXPECT_LE(
          std::abs(static_cast<int>(ref[i]) - static_cast<int>(actual[i])),
          max_allowed_diff);
    }
  } else {
    const size_t num_samples = ref.size() / 2;
    for (size_t i = 0; i < num_samples; ++i) {
      uint16_t ref_val = 0, actual_val = 0;
      std::memcpy(&ref_val, &ref[2 * i], sizeof(ref_val));
      std::memcpy(&actual_val, &actual[2 * i], sizeof(actual_val));
      EXPECT_LE(
          std::abs(static_cast<int>(ref_val) - static_cast<int>(actual_val)),
          max_allowed_diff);
    }
  }
}

// High-contrast 12-bit blue/yellow blocks drive internal 14-bit chroma offsets
// past INT16_MAX in SharpYuvUpdateRGB, SharpYuvFilterRow32, and
// SharpYuvConvertRowY, catching both C/SIMD divergence and 16-bit wraparound.
TEST(SharpYuvTest, HighContrast12BitParityAndNoWraparound) {
  // Width >= 34 ensures SharpYuvFilterRow32 (len = (w - 1) / 2 >= 16) and
  // SharpYuvConvertRowY execute their full 16-wide AVX2/NEON and 8-wide SSE2
  // vector loops rather than falling back to scalar tails.
  constexpr int kWidth = 36;
  constexpr int kHeight = 8;
  std::vector<uint16_t> r10(kWidth * kHeight), g10(kWidth * kHeight),
      b10(kWidth * kHeight);
  std::vector<uint16_t> r12(kWidth * kHeight), g12(kWidth * kHeight),
      b12(kWidth * kHeight);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const bool is_blue = (((x / 2) + (y / 2)) % 2) == 0;
      const int idx = y * kWidth + x;
      r10[idx] = is_blue ? 0 : 1023;
      g10[idx] = is_blue ? 0 : 1023;
      b10[idx] = is_blue ? 1023 : 0;
      r12[idx] = is_blue ? 0 : 4095;
      g12[idx] = is_blue ? 0 : 4095;
      b12[idx] = is_blue ? 4095 : 0;
    }
  }
  // Place white pixels inside blue blocks next to yellow to push best_y + v0
  // past INT16_MAX in SharpYuvFilterRow32 and SharpYuvConvertRowY.
  for (int x = 2; x < kWidth; x += 4) {
    const int idx = 2 * kWidth + x;
    r10[idx] = g10[idx] = b10[idx] = 1023;
    r12[idx] = g12[idx] = b12[idx] = 4095;
  }

  default_sharpyuv_cpu_info = VP8GetCPUInfo;
  const VP8CPUInfo simd_cpu_infos[] = {SharpYuvCpuInfoNoAvx,
                                       default_sharpyuv_cpu_info};

  for (const int yuv_bit_depth : {8, 12}) {
    SCOPED_TRACE(absl::StrCat("yuv_bit_depth: ", yuv_bit_depth));
    const SharpYuvColorSpace color_space = {0.2126f, 0.0722f, yuv_bit_depth,
                                            kSharpYuvRangeFull};
    SharpYuvConversionMatrix matrix;
    SharpYuvComputeConversionMatrix(&color_space, &matrix);
    SharpYuvOptions options;
    ASSERT_TRUE(SharpYuvOptionsInit(&matrix, &options));
    options.transfer_type = kSharpYuvTransferFunctionBt709;

    std::vector<uint8_t> y10, u10, v10;
    Convert16BitSharpYuv(kWidth, kHeight, /*rgb_bit_depth=*/10, yuv_bit_depth,
                         r10, g10, b10, options, SharpYuvCpuInfoOnlyC, y10, u10,
                         v10);

    std::vector<uint8_t> y_c, u_c, v_c;
    Convert16BitSharpYuv(kWidth, kHeight, /*rgb_bit_depth=*/12, yuv_bit_depth,
                         r12, g12, b12, options, SharpYuvCpuInfoOnlyC, y_c, u_c,
                         v_c);
    ExpectNoWraparound(y10, y_c, yuv_bit_depth);
    ExpectNoWraparound(u10, u_c, yuv_bit_depth);
    ExpectNoWraparound(v10, v_c, yuv_bit_depth);

    for (size_t i = 0; i < std::size(simd_cpu_infos); ++i) {
      std::vector<uint8_t> y_opt, u_opt, v_opt;
      Convert16BitSharpYuv(kWidth, kHeight, /*rgb_bit_depth=*/12, yuv_bit_depth,
                           r12, g12, b12, options, simd_cpu_infos[i], y_opt,
                           u_opt, v_opt);
      EXPECT_EQ(y_c, y_opt) << "cpu_idx=" << i << " yuv_bd=" << yuv_bit_depth;
      EXPECT_EQ(u_c, u_opt) << "cpu_idx=" << i << " yuv_bd=" << yuv_bit_depth;
      EXPECT_EQ(v_c, v_opt) << "cpu_idx=" << i << " yuv_bd=" << yuv_bit_depth;
    }
  }
  SharpYuvInit(default_sharpyuv_cpu_info);
}

TEST(CreateSharpYuvConversionMatrix, InvalidInputYieldsZeroMatrix) {
  SharpYuvConversionMatrix matrix;
  const SharpYuvConversionMatrix zero = {};
  auto expect_zero = [&]() {
    for (int i = 0; i < 4; ++i) {
      EXPECT_EQ(matrix.rgb_to_y[i], zero.rgb_to_y[i]);
      EXPECT_EQ(matrix.rgb_to_u[i], zero.rgb_to_u[i]);
      EXPECT_EQ(matrix.rgb_to_v[i], zero.rgb_to_v[i]);
    }
  };
  std::memset(&matrix, 0x5a, sizeof(matrix));
  SharpYuvComputeConversionMatrix(nullptr, &matrix);
  expect_zero();
  // NULL matrix is a no-op (must not crash).
  const SharpYuvColorSpace valid{0.2990f, 0.1140f, 8, kSharpYuvRangeLimited};
  SharpYuvComputeConversionMatrix(&valid, nullptr);
  for (const SharpYuvColorSpace bad :
       {SharpYuvColorSpace{1.0f, 0.1140f, 8, kSharpYuvRangeLimited},
        SharpYuvColorSpace{0.2990f, 1.0f, 8, kSharpYuvRangeLimited},
        SharpYuvColorSpace{0.9f, 0.9f, 8, kSharpYuvRangeLimited},
        SharpYuvColorSpace{-0.1f, 0.1140f, 8, kSharpYuvRangeLimited},
        SharpYuvColorSpace{std::numeric_limits<float>::quiet_NaN(), 0.1140f, 8,
                           kSharpYuvRangeLimited},
        SharpYuvColorSpace{std::numeric_limits<float>::infinity(), 0.1140f, 8,
                           kSharpYuvRangeLimited},
        SharpYuvColorSpace{0.2990f, 0.1140f, 8,
                           static_cast<SharpYuvRange>(42)}}) {
    std::memset(&matrix, 0x5a, sizeof(matrix));
    SharpYuvComputeConversionMatrix(&bad, &matrix);
    expect_zero();
  }
  // A valid colorspace still produces the precomputed matrix.
  SharpYuvComputeConversionMatrix(&valid, &matrix);
  ExpectMatricesEqual(
      matrix, *SharpYuvGetConversionMatrix(kSharpYuvMatrixRec601Limited));
}

TEST(SharpYuvConvert, ExtremeMatrixDoesNotOverflow) {
  const int w = 16, h = 16;
  std::vector<uint8_t> rgb(w * h * 3, 128);
  std::vector<uint16_t> y16(w * h), u16((w / 2) * (h / 2)),
      v16((w / 2) * (h / 2));
  std::vector<uint8_t> y(w * h), u((w / 2) * (h / 2)), v((w / 2) * (h / 2));
  const SharpYuvConversionMatrix matrix = {
      {INT_MAX, INT_MAX, INT_MAX, INT_MAX},
      {INT_MIN, INT_MIN, INT_MIN, INT_MIN},
      {INT_MAX, INT_MIN, INT_MAX, INT_MIN}};
  // rgb_bit_depth != yuv_bit_depth exercises the coefficient rescaling;
  // equal depths exercise the offset shift and row conversion.
  EXPECT_EQ(SharpYuvConvert(rgb.data(), rgb.data() + 1, rgb.data() + 2, 3,
                            w * 3, 8, y16.data(), w * 2, u16.data(), w,
                            v16.data(), w, 12, w, h, &matrix),
            1);
  EXPECT_EQ(SharpYuvConvert(rgb.data(), rgb.data() + 1, rgb.data() + 2, 3,
                            w * 3, 8, y.data(), w, u.data(), w / 2, v.data(),
                            w / 2, 8, w, h, &matrix),
            1);
}

}  // namespace
}  // namespace libsharpyuv
