// Copyright 2026 Google Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
////////////////////////////////////////////////////////////////////////////////

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <vector>

#include "./fuzz_utils.h"
#include "sharpyuv/sharpyuv.h"
#include "sharpyuv/sharpyuv_csp.h"
#include "src/dsp/cpu.h"

extern "C" void SharpYuvInit(VP8CPUInfo cpu_info_func);

namespace {

const VP8CPUInfo default_VP8GetCPUInfo = fuzz_utils::VP8GetCPUInfo;

void SetSharpYuvOptimization(uint32_t optimization_index) {
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo, optimization_index);
  SharpYuvInit(fuzz_utils::VP8GetCPUInfo);
}

void ConvertSharpYuv(int width, int height, int rgb_bit_depth,
                     int yuv_bit_depth, const std::vector<uint16_t>& r_samples,
                     const std::vector<uint16_t>& g_samples,
                     const std::vector<uint16_t>& b_samples,
                     const SharpYuvOptions& options,
                     uint32_t optimization_index, std::vector<uint8_t>& y_dst,
                     std::vector<uint8_t>& u_dst, std::vector<uint8_t>& v_dst) {
  const size_t num_pixels = static_cast<size_t>(width) * height;
  const int yuv_bytes = (yuv_bit_depth > 8) ? 2 : 1;
  const int y_stride = width * yuv_bytes;
  const int uv_stride = ((width + 1) / 2) * yuv_bytes;

  y_dst.resize(static_cast<size_t>(y_stride) * height);
  u_dst.resize(static_cast<size_t>(uv_stride) * ((height + 1) / 2));
  v_dst.resize(static_cast<size_t>(uv_stride) * ((height + 1) / 2));

  SetSharpYuvOptimization(optimization_index);
  if (rgb_bit_depth == 8) {
    std::vector<uint8_t> r8(num_pixels), g8(num_pixels), b8(num_pixels);
    for (size_t i = 0; i < num_pixels; ++i) {
      r8[i] = static_cast<uint8_t>(r_samples[i]);
      g8[i] = static_cast<uint8_t>(g_samples[i]);
      b8[i] = static_cast<uint8_t>(b_samples[i]);
    }
    EXPECT_TRUE(SharpYuvConvertWithOptions(
        r8.data(), g8.data(), b8.data(), 1, width, rgb_bit_depth, y_dst.data(),
        y_stride, u_dst.data(), uv_stride, v_dst.data(), uv_stride,
        yuv_bit_depth, width, height, &options));
  } else {
    EXPECT_TRUE(SharpYuvConvertWithOptions(
        r_samples.data(), g_samples.data(), b_samples.data(), 2, width * 2,
        rgb_bit_depth, y_dst.data(), y_stride, u_dst.data(), uv_stride,
        v_dst.data(), uv_stride, yuv_bit_depth, width, height, &options));
  }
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

void MaybeReplicate2x2(int width, int height, bool replicate_2x2,
                       std::vector<uint16_t>& r_buf,
                       std::vector<uint16_t>& g_buf,
                       std::vector<uint16_t>& b_buf) {
  if (!replicate_2x2) return;
  // Replicating 2x2 blocks preserves high-contrast chroma across subsampling.
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const size_t src_idx = static_cast<size_t>(y & ~1) * width + (x & ~1);
      const size_t dst_idx = static_cast<size_t>(y) * width + x;
      r_buf[dst_idx] = r_buf[src_idx];
      g_buf[dst_idx] = g_buf[src_idx];
      b_buf[dst_idx] = b_buf[src_idx];
    }
  }
}

SharpYuvConversionMatrix GetConversionMatrix(SharpYuvMatrixType matrix_type,
                                             int yuv_bit_depth) {
  if (yuv_bit_depth == 8) {
    const SharpYuvConversionMatrix* const matrix =
        SharpYuvGetConversionMatrix(matrix_type);
    if (matrix != nullptr) return *matrix;
  }
  SharpYuvColorSpace color_space = {0.2990f, 0.1140f, yuv_bit_depth,
                                    kSharpYuvRangeLimited};
  switch (matrix_type) {
    case kSharpYuvMatrixRec601Limited:
      color_space = {0.2990f, 0.1140f, yuv_bit_depth, kSharpYuvRangeLimited};
      break;
    case kSharpYuvMatrixRec601Full:
      color_space = {0.2990f, 0.1140f, yuv_bit_depth, kSharpYuvRangeFull};
      break;
    case kSharpYuvMatrixRec709Limited:
      color_space = {0.2126f, 0.0722f, yuv_bit_depth, kSharpYuvRangeLimited};
      break;
    case kSharpYuvMatrixRec709Full:
      color_space = {0.2126f, 0.0722f, yuv_bit_depth, kSharpYuvRangeFull};
      break;
    case kSharpYuvMatrixWebp:
    case kSharpYuvMatrixNum:
      // kSharpYuvMatrixWebp is 8-bit only (handled above when
      // yuv_bit_depth == 8); fall back to Rec601 limited for > 8-bit YUV.
      break;
  }
  SharpYuvConversionMatrix matrix;
  SharpYuvComputeConversionMatrix(&color_space, &matrix);
  return matrix;
}

void SharpYuvConvertFuzz(int width, int height, int rgb_bit_depth,
                         int yuv_bit_depth,
                         const std::vector<uint16_t>& r_samples,
                         const std::vector<uint16_t>& g_samples,
                         const std::vector<uint16_t>& b_samples,
                         bool replicate_2x2, int matrix_type_int,
                         int transfer_type_int, uint32_t optimization_index) {
  const size_t num_pixels = static_cast<size_t>(width) * height;
  ASSERT_LE(num_pixels, r_samples.size());
  ASSERT_LE(num_pixels, g_samples.size());
  ASSERT_LE(num_pixels, b_samples.size());

  std::vector<uint16_t> r_buf = r_samples;
  std::vector<uint16_t> g_buf = g_samples;
  std::vector<uint16_t> b_buf = b_samples;
  MaybeReplicate2x2(width, height, replicate_2x2, r_buf, g_buf, b_buf);

  const SharpYuvMatrixType matrix_type =
      static_cast<SharpYuvMatrixType>(matrix_type_int);
  const SharpYuvTransferFunctionType transfer_type =
      static_cast<SharpYuvTransferFunctionType>(transfer_type_int);

  const SharpYuvConversionMatrix matrix =
      GetConversionMatrix(matrix_type, yuv_bit_depth);

  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(&matrix, &options));
  options.transfer_type = transfer_type;

  std::vector<uint8_t> y_dst, u_dst, v_dst;
  ConvertSharpYuv(width, height, rgb_bit_depth, yuv_bit_depth, r_buf, g_buf,
                  b_buf, options, optimization_index, y_dst, u_dst, v_dst);

  // Verify C vs SIMD bit-exactness across optimization levels.
  const uint32_t ref_optimization_index =
      (optimization_index == 0) ? fuzz_utils::kMaxOptimizationIndex : 0;
  std::vector<uint8_t> y_ref, u_ref, v_ref;
  ConvertSharpYuv(width, height, rgb_bit_depth, yuv_bit_depth, r_buf, g_buf,
                  b_buf, options, ref_optimization_index, y_ref, u_ref, v_ref);
  SetSharpYuvOptimization(fuzz_utils::kMaxOptimizationIndex);

  EXPECT_EQ(y_dst, y_ref);
  EXPECT_EQ(u_dst, u_ref);
  EXPECT_EQ(v_dst, v_ref);
}

// Converts a 10-bit RGB image (where 12-bit internal precision cannot overflow
// int16_t) and its upscaled 12-bit or 16-bit equivalent (14-bit internal
// precision), verifying that high-bit-depth intermediates do not wrap around
// int16_t (even when C and SIMD implementations agree on the wrapped value).
void SharpYuvBitDepthConsistencyFuzz(
    int width, int height, int high_rgb_bit_depth, int yuv_bit_depth,
    const std::vector<uint16_t>& r10, const std::vector<uint16_t>& g10,
    const std::vector<uint16_t>& b10, bool replicate_2x2, int matrix_type_int,
    int transfer_type_int, uint32_t optimization_index) {
  const size_t num_pixels = static_cast<size_t>(width) * height;
  ASSERT_LE(num_pixels, r10.size());
  ASSERT_LE(num_pixels, g10.size());
  ASSERT_LE(num_pixels, b10.size());

  std::vector<uint16_t> r10_buf = r10;
  std::vector<uint16_t> g10_buf = g10;
  std::vector<uint16_t> b10_buf = b10;
  MaybeReplicate2x2(width, height, replicate_2x2, r10_buf, g10_buf, b10_buf);

  const SharpYuvMatrixType matrix_type =
      static_cast<SharpYuvMatrixType>(matrix_type_int);
  const SharpYuvTransferFunctionType transfer_type =
      static_cast<SharpYuvTransferFunctionType>(transfer_type_int);
  const SharpYuvConversionMatrix matrix =
      GetConversionMatrix(matrix_type, yuv_bit_depth);

  SharpYuvOptions options;
  ASSERT_TRUE(SharpYuvOptionsInit(&matrix, &options));
  options.transfer_type = transfer_type;

  std::vector<uint16_t> r_hi(num_pixels), g_hi(num_pixels), b_hi(num_pixels);
  auto scale_from_10 = [high_rgb_bit_depth](uint16_t v) -> uint16_t {
    if (high_rgb_bit_depth == 12) {
      return static_cast<uint16_t>((v << 2) | (v >> 8));
    }
    return static_cast<uint16_t>((v << 6) | (v >> 4));
  };
  for (size_t i = 0; i < num_pixels; ++i) {
    r_hi[i] = scale_from_10(r10_buf[i]);
    g_hi[i] = scale_from_10(g10_buf[i]);
    b_hi[i] = scale_from_10(b10_buf[i]);
  }

  std::vector<uint8_t> y10, u10, v10;
  ConvertSharpYuv(width, height, /*rgb_bit_depth=*/10, yuv_bit_depth, r10_buf,
                  g10_buf, b10_buf, options, /*optimization_index=*/0, y10, u10,
                  v10);

  std::vector<uint8_t> y_hi, u_hi, v_hi;
  ConvertSharpYuv(width, height, high_rgb_bit_depth, yuv_bit_depth, r_hi, g_hi,
                  b_hi, options, optimization_index, y_hi, u_hi, v_hi);
  SetSharpYuvOptimization(fuzz_utils::kMaxOptimizationIndex);

  ExpectNoWraparound(y10, y_hi, yuv_bit_depth);
  ExpectNoWraparound(u10, u_hi, yuv_bit_depth);
  ExpectNoWraparound(v10, v_hi, yuv_bit_depth);
}

auto AnyTransferFunction() {
  return fuzztest::ElementOf<int>({
      kSharpYuvTransferFunctionBt709,
      kSharpYuvTransferFunctionBt470M,
      kSharpYuvTransferFunctionBt470Bg,
      kSharpYuvTransferFunctionBt601,
      kSharpYuvTransferFunctionSmpte240,
      kSharpYuvTransferFunctionLinear,
      kSharpYuvTransferFunctionLog100,
      kSharpYuvTransferFunctionLog100_Sqrt10,
      kSharpYuvTransferFunctionIec61966,
      kSharpYuvTransferFunctionBt1361,
      kSharpYuvTransferFunctionSrgb,
      kSharpYuvTransferFunctionBt2020_10Bit,
      kSharpYuvTransferFunctionBt2020_12Bit,
      kSharpYuvTransferFunctionSmpte2084,
      kSharpYuvTransferFunctionSmpte428,
      kSharpYuvTransferFunctionHlg,
  });
}

auto MatrixTypeDomain(int yuv_bit_depth) {
  const int min_matrix =
      (yuv_bit_depth == 8) ? 0 : static_cast<int>(kSharpYuvMatrixRec601Limited);
  return fuzztest::InRange(min_matrix,
                           static_cast<int>(kSharpYuvMatrixNum) - 1);
}

auto SharpYuvDomain() {
  return fuzztest::FlatMap(
      [](int w, int h, int rgb_bd, int yuv_bd) {
        // Create input/output buffers of the right size, mixing in-range,
        // extreme-corner, and arbitrary out-of-range values.
        const size_t n = static_cast<size_t>(w * h);
        const uint16_t max_val = static_cast<uint16_t>((1u << rgb_bd) - 1u);
        auto sample =
            fuzztest::OneOf(fuzztest::InRange<uint16_t>(0, max_val),
                            fuzztest::ElementOf<uint16_t>({0, max_val}),
                            fuzztest::Arbitrary<uint16_t>());
        return fuzztest::TupleOf(
            fuzztest::Just(w), fuzztest::Just(h), fuzztest::Just(rgb_bd),
            fuzztest::Just(yuv_bd), fuzztest::VectorOf(sample).WithSize(n),
            fuzztest::VectorOf(sample).WithSize(n),
            fuzztest::VectorOf(sample).WithSize(n), fuzztest::Arbitrary<bool>(),
            MatrixTypeDomain(yuv_bd), AnyTransferFunction(),
            fuzztest::InRange<uint32_t>(0, fuzz_utils::kMaxOptimizationIndex));
      },
      /*width=*/fuzztest::InRange(1, 128),
      /*height=*/fuzztest::InRange(1, 128),
      /*rgb_bit_depth=*/fuzztest::ElementOf({8, 10, 12, 16}),
      /*yuv_bit_depth=*/fuzztest::ElementOf({8, 10, 12}));
}

auto SharpYuvBitDepthConsistencyDomain() {
  return fuzztest::FlatMap(
      [](int w, int h, int high_rgb_bd, int yuv_bd) {
        const size_t n = static_cast<size_t>(w * h);
        auto sample10 =
            fuzztest::OneOf(fuzztest::InRange<uint16_t>(0, 1023),
                            fuzztest::ElementOf<uint16_t>({0, 1023}));
        return fuzztest::TupleOf(
            fuzztest::Just(w), fuzztest::Just(h), fuzztest::Just(high_rgb_bd),
            fuzztest::Just(yuv_bd), fuzztest::VectorOf(sample10).WithSize(n),
            fuzztest::VectorOf(sample10).WithSize(n),
            fuzztest::VectorOf(sample10).WithSize(n),
            fuzztest::Arbitrary<bool>(), MatrixTypeDomain(yuv_bd),
            AnyTransferFunction(),
            fuzztest::InRange<uint32_t>(0, fuzz_utils::kMaxOptimizationIndex));
      },
      /*width=*/fuzztest::InRange(1, 64),
      /*height=*/fuzztest::InRange(1, 64),
      /*high_rgb_bit_depth=*/fuzztest::ElementOf({12, 16}),
      /*yuv_bit_depth=*/fuzztest::ElementOf({8, 10, 12}));
}

void SharpYuvConvertFuzzWrapped(
    const std::tuple<int, int, int, int, std::vector<uint16_t>,
                     std::vector<uint16_t>, std::vector<uint16_t>, bool, int,
                     int, uint32_t>& args) {
  std::apply(SharpYuvConvertFuzz, args);
}

void SharpYuvBitDepthConsistencyFuzzWrapped(
    const std::tuple<int, int, int, int, std::vector<uint16_t>,
                     std::vector<uint16_t>, std::vector<uint16_t>, bool, int,
                     int, uint32_t>& args) {
  std::apply(SharpYuvBitDepthConsistencyFuzz, args);
}

FUZZ_TEST(SharpYuvFuzz, SharpYuvConvertFuzzWrapped)
    .WithDomains(SharpYuvDomain());

FUZZ_TEST(SharpYuvFuzz, SharpYuvBitDepthConsistencyFuzzWrapped)
    .WithDomains(SharpYuvBitDepthConsistencyDomain());

}  // namespace
