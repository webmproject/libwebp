// Copyright 2024 Google Inc.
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

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "imageio/image_dec.h"
#include "src/dsp/cpu.h"
#include "tests/fuzzer/fuzz_utils.h"
#include "webp/decode.h"
#include "webp/encode.h"
#include "webp/types.h"

namespace {

const VP8CPUInfo default_VP8GetCPUInfo = fuzz_utils::VP8GetCPUInfo;

void EncTestImpl(WebPPicture& pic, uint32_t optimization_index, bool use_argb,
                 WebPConfig config,
                 const fuzz_utils::CropOrScaleParams& crop_or_scale_params) {
  WebPMemoryWriter memory_writer;
  WebPMemoryWriterInit(&memory_writer);
  std::unique_ptr<WebPMemoryWriter, fuzz_utils::UniquePtrDeleter>
      memory_writer_owner(&memory_writer);
  if (!fuzz_utils::CropOrScaleAndEncode(crop_or_scale_params, config, pic,
                                        default_VP8GetCPUInfo,
                                        optimization_index, memory_writer)) {
    return;
  }

  // Try decoding the result.
  int w, h;
  const uint8_t* const out_data = memory_writer.mem;
  const size_t out_size = memory_writer.size;
  uint8_t* const rgba = WebPDecodeBGRA(out_data, out_size, &w, &h);
  if (rgba == nullptr || w != pic.width || h != pic.height) {
    std::cerr << "WebPDecodeBGRA failed.\n";
    WebPFree(rgba);
    std::abort();
  }

  // Compare the results if exact encoding.
  if (pic.use_argb && config.lossless && config.near_lossless == 100) {
    const uint32_t* src1 = (const uint32_t*)rgba;
    const uint32_t* src2 = pic.argb;
    for (int y = 0; y < h; ++y, src1 += w, src2 += pic.argb_stride) {
      for (int x = 0; x < w; ++x) {
        uint32_t v1 = src1[x], v2 = src2[x];
        if (!config.exact) {
          if ((v1 & 0xff000000u) == 0 || (v2 & 0xff000000u) == 0) {
            // Only keep alpha for comparison of fully transparent area.
            v1 &= 0xff000000u;
            v2 &= 0xff000000u;
          }
        }
        if (v1 != v2) {
          std::cerr << "Lossless compression failed pixel-exactness.\n";
          WebPFree(rgba);
          std::abort();
        }
      }
    }
  }

  WebPFree(rgba);
}

// For open source compatibility, maybe_unused is necessary.
[[maybe_unused]] void EncFileTest(
    std::string_view file, uint32_t optimization_index, bool use_argb,
    WebPConfig config,
    const fuzz_utils::CropOrScaleParams& crop_or_scale_params) {
  // Init the source picture.
  WebPPicture pic;
  std::unique_ptr<WebPPicture, fuzz_utils::UniquePtrDeleter> pic_owner(&pic);
  if (!WebPPictureInit(&pic)) {
    std::cerr << "WebPPictureInit failed.\n";
    std::abort();
  }
  pic.use_argb = use_argb;

  const uint8_t* const file_data =
      reinterpret_cast<const uint8_t*>(file.data());
  if (fuzz_utils::IsImageTooBig(file_data, file.size())) return;
  WebPImageReader reader = WebPGuessImageReader(file_data, file.size());
  if (!reader(file_data, file.size(), &pic, 1, NULL)) return;

  EncTestImpl(pic, optimization_index, use_argb, config, crop_or_scale_params);
}

void EncArbitraryTest(
    const fuzz_utils::WebPPictureCpp& pic_cpp, uint32_t optimization_index,
    bool use_argb, const WebPConfig& config,
    const fuzz_utils::CropOrScaleParams& crop_or_scale_params) {
  WebPPicture& pic = pic_cpp.ref();

  EncTestImpl(pic, optimization_index, use_argb, config, crop_or_scale_params);
}

}  // namespace

FUZZ_TEST(Enc, EncFileTest)
    .WithDomains(fuzztest::ElementOf<std::string>(fuzz_utils::DefaultSeeds(
                     fuzz_utils::FuzzSeedFormat::kImageIo)),
                 /*optimization_index=*/
                 fuzztest::InRange<uint32_t>(0,
                                             fuzz_utils::kMaxOptimizationIndex),
                 /*use_argb=*/fuzztest::Arbitrary<bool>(),
                 fuzz_utils::ArbitraryWebPConfig(),
                 fuzz_utils::ArbitraryCropOrScaleParams());

FUZZ_TEST(Enc, EncArbitraryTest)
    .WithDomains(fuzz_utils::ArbitraryWebPPicture(),
                 /*optimization_index=*/
                 fuzztest::InRange<uint32_t>(0,
                                             fuzz_utils::kMaxOptimizationIndex),
                 /*use_argb=*/fuzztest::Arbitrary<bool>(),
                 fuzz_utils::ArbitraryWebPConfig(),
                 fuzz_utils::ArbitraryCropOrScaleParams());

// NaN compares false with everything, so it used to pass the range checks of
// WebPValidateConfig() and reach float to int casts.
TEST(Enc, ValidateConfigRejectsNaN) {
  const float kNaN = std::numeric_limits<float>::quiet_NaN();
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  EXPECT_TRUE(WebPValidateConfig(&config));
  config.quality = kNaN;
  EXPECT_FALSE(WebPValidateConfig(&config));
  ASSERT_TRUE(WebPConfigInit(&config));
  config.target_PSNR = kNaN;
  EXPECT_FALSE(WebPValidateConfig(&config));

  for (const int lossless : {0, 1}) {
    ASSERT_TRUE(WebPConfigInit(&config));
    config.lossless = lossless;
    config.quality = kNaN;
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.use_argb = lossless;
    pic.width = 32;
    pic.height = 32;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    WebPMemoryWriter writer;
    WebPMemoryWriterInit(&writer);
    pic.writer = WebPMemoryWrite;
    pic.custom_ptr = &writer;
    EXPECT_FALSE(WebPEncode(&config, &pic));
    EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_INVALID_CONFIGURATION);
    WebPMemoryWriterClear(&writer);
    WebPPictureFree(&pic);
  }
}

#if !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

TEST(Enc, PlaneDistortionRejectsOverflowingStride) {
  std::vector<uint8_t> buf(16, 42);
  float distortion = 0.f;
  float result = 0.f;
  EXPECT_EQ(WebPPlaneDistortion(buf.data(), static_cast<size_t>(-1), buf.data(),
                                4, 1, 2, 1, 0, &distortion, &result),
            0);
  EXPECT_EQ(WebPPlaneDistortion(buf.data(), 4, buf.data(),
                                static_cast<size_t>(PTRDIFF_MAX) + 1, 1, 2, 1,
                                0, &distortion, &result),
            0);
  EXPECT_EQ(
      WebPPlaneDistortion(buf.data(), static_cast<size_t>(PTRDIFF_MAX),
                          buf.data(), 4, 1, 2, 1, 2, &distortion, &result),
      0);
  EXPECT_EQ(WebPPlaneDistortion(buf.data(), 4, buf.data(), 4, 4, 4, 1, 0,
                                &distortion, &result),
            1);
}

#endif  // !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

TEST(Enc, PictureHasTransparencyRejectsInvalidGeometry) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 0);

  std::vector<uint32_t> buf(8, 0x80ffffffu);
  pic.use_argb = 1;
  pic.width = 4;
  pic.height = 2;
  pic.argb = buf.data();
  pic.argb_stride = 1 << 30;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 0);
  pic.argb_stride = 2;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 0);
  pic.argb_stride = 4;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 1);
}

namespace {

#if !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

// Fuzzes WebPPlaneDistortion across valid padded strides, pixel steps
// (`x_step`), and metric types (0 = PSNR, 1 = SSIM, 2 = LSIM), checking finite
// results and bit-exact C-vs-SIMD parity.
void PlaneDistortionValidTest(int width, int height, size_t src_pad,
                              size_t ref_pad, size_t x_step, int type,
                              const std::vector<uint8_t>& src_pattern,
                              const std::vector<uint8_t>& ref_pattern,
                              uint32_t optimization_index) {
  if (src_pattern.empty() || ref_pattern.empty()) return;
  const size_t src_stride = static_cast<size_t>(width) * x_step + src_pad;
  const size_t ref_stride = static_cast<size_t>(width) * x_step + ref_pad;
  // Allocate only through the last accessed sample (no trailing slack past the
  // final pixel) so sanitizers catch any out-of-bounds read into row padding.
  const size_t src_size = static_cast<size_t>(height - 1) * src_stride +
                          static_cast<size_t>(width - 1) * x_step + 1;
  const size_t ref_size = static_cast<size_t>(height - 1) * ref_stride +
                          static_cast<size_t>(width - 1) * x_step + 1;

  std::vector<uint8_t> src(src_size);
  std::vector<uint8_t> ref(ref_size);
  for (size_t i = 0; i < src_size; ++i) {
    src[i] = src_pattern[i % src_pattern.size()];
  }
  for (size_t i = 0; i < ref_size; ++i) {
    ref[i] = ref_pattern[i % ref_pattern.size()];
  }

  // Run pure C (index == 0) vs. the fuzzed SIMD tier, then restore default CPU
  // dispatch for subsequent tests.
  float dist_c = 0.f;
  float res_c = 0.f;
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo, /*index=*/0);
  ASSERT_EQ(WebPPlaneDistortion(src.data(), src_stride, ref.data(), ref_stride,
                                width, height, x_step, type, &dist_c, &res_c),
            1);

  float dist_simd = 0.f;
  float res_simd = 0.f;
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo, optimization_index);
  ASSERT_EQ(
      WebPPlaneDistortion(src.data(), src_stride, ref.data(), ref_stride, width,
                          height, x_step, type, &dist_simd, &res_simd),
      1);
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo,
                              fuzz_utils::kMaxOptimizationIndex);

  EXPECT_TRUE(std::isfinite(dist_c));
  EXPECT_TRUE(std::isfinite(res_c));
  EXPECT_EQ(dist_simd, dist_c);
  EXPECT_EQ(res_simd, res_c);
}

#endif  // !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

// Fuzzes WebPPictureHasTransparency on valid ARGB and YUVA alpha planes with
// row padding and positive or negative strides, checking exact detection
// against a ground-truth oracle, C-vs-SIMD parity, and const safety.
void PictureHasTransparencyValidTest(bool use_argb, int width, int height,
                                     int pad, bool negative_stride,
                                     bool has_transparent_pixel, int tx, int ty,
                                     uint8_t alpha_val,
                                     uint32_t optimization_index) {
  const int abs_stride = width + pad;
  // Tight allocation through the last pixel of the final row (no slack past
  // `width` on the last row) so sanitizers flag any over-read.
  const size_t total =
      static_cast<size_t>(height - 1) * abs_stride + static_cast<size_t>(width);

  // Fill padding pixels with alpha == 0 so any out-of-bounds read into row
  // padding produces a false positive. Active pixels start fully opaque (0xff)
  // and optionally get one pixel set to `alpha_val` at (px, py).
  std::vector<uint32_t> argb;
  std::vector<uint8_t> alpha;
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.use_argb = use_argb ? 1 : 0;
  pic.width = width;
  pic.height = height;

  const int px = tx % width;
  const int py = ty % height;
  const int expected = (has_transparent_pixel && alpha_val != 0xffu) ? 1 : 0;

  if (use_argb) {
    argb.assign(total, 0x00112233u);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        argb[static_cast<size_t>(y) * abs_stride + x] = 0xff112233u;
      }
    }
    if (has_transparent_pixel) {
      argb[static_cast<size_t>(py) * abs_stride + px] =
          (static_cast<uint32_t>(alpha_val) << 24) | 0x00112233u;
    }
    // For bottom-up buffers, start at the last row and step backwards.
    pic.argb = negative_stride
                   ? argb.data() + static_cast<size_t>(height - 1) * abs_stride
                   : argb.data();
    pic.argb_stride = negative_stride ? -abs_stride : abs_stride;
  } else {
    alpha.assign(total, 0x00u);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        alpha[static_cast<size_t>(y) * abs_stride + x] = 0xffu;
      }
    }
    if (has_transparent_pixel) {
      alpha[static_cast<size_t>(py) * abs_stride + px] = alpha_val;
    }
    pic.a = negative_stride
                ? alpha.data() + static_cast<size_t>(height - 1) * abs_stride
                : alpha.data();
    pic.a_stride = negative_stride ? -abs_stride : abs_stride;
  }

  // Compare pure C against SIMD and confirm the const WebPPicture* parameter's
  // error_code is never mutated.
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo, /*index=*/0);
  const int res_c = WebPPictureHasTransparency(&pic);
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo, optimization_index);
  const int res_simd = WebPPictureHasTransparency(&pic);
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo,
                              fuzz_utils::kMaxOptimizationIndex);

  EXPECT_EQ(res_c, expected);
  EXPECT_EQ(res_simd, expected);
  EXPECT_EQ(pic.error_code, VP8_ENC_OK);
}

}  // namespace

#if !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

FUZZ_TEST(Enc, PlaneDistortionValidTest)
    .WithDomains(
        /*width=*/fuzztest::InRange(1, 64),
        /*height=*/fuzztest::InRange(1, 64),
        /*src_pad=*/fuzztest::InRange<size_t>(0, 64),
        /*ref_pad=*/fuzztest::InRange<size_t>(0, 64),
        /*x_step=*/fuzztest::InRange<size_t>(1, 4),
        /*type=*/fuzztest::InRange(0, 2),
        /*src_pattern=*/
        fuzztest::VectorOf(fuzztest::Arbitrary<uint8_t>())
            .WithMinSize(1)
            .WithMaxSize(32),
        /*ref_pattern=*/
        fuzztest::VectorOf(fuzztest::Arbitrary<uint8_t>())
            .WithMinSize(1)
            .WithMaxSize(32),
        /*optimization_index=*/
        fuzztest::InRange<uint32_t>(1, fuzz_utils::kMaxOptimizationIndex));

#endif  // !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

FUZZ_TEST(Enc, PictureHasTransparencyValidTest)
    .WithDomains(
        /*use_argb=*/fuzztest::Arbitrary<bool>(),
        /*width=*/fuzztest::InRange(1, 128),
        /*height=*/fuzztest::InRange(1, 64),
        /*pad=*/fuzztest::InRange(0, 32),
        /*negative_stride=*/fuzztest::Arbitrary<bool>(),
        /*has_transparent_pixel=*/fuzztest::Arbitrary<bool>(),
        /*tx=*/fuzztest::InRange(0, 127),
        /*ty=*/fuzztest::InRange(0, 63),
        /*alpha_val=*/fuzztest::Arbitrary<uint8_t>(),
        /*optimization_index=*/
        fuzztest::InRange<uint32_t>(1, fuzz_utils::kMaxOptimizationIndex));
