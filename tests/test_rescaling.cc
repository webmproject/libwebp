// Copyright 2011 Google Inc.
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
//  Test picture rescaling

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/random/random.h"
#include "absl/strings/str_format.h"
#include "gtest/gtest.h"
#include "imageio/image_enc.h"
#include "src/dsp/cpu.h"
#include "src/dsp/dsp.h"
#include "src/utils/rescaler_utils.h"
#include "src/utils/utils.h"
#include "src/webp/encode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

using testing::LoadPicture;

ABSL_FLAG(int32_t, num_tests, 10, "how many tests should be performed.");
ABSL_FLAG(bool, print_details, false, "If true, print extra PSNR details.");
ABSL_FLAG(bool, dump, false, "If true, save intermediate pictures to PAM.");
ABSL_FLAG(std::string, dump_prefix, "/tmp/",
          "destination folder for dumping pictures.");

class RescalingTest : public ::testing::TestWithParam<VP8CPUInfo> {
  void SetUp() override {
    VP8GetCPUInfo = GetParam();
    VP8DspInit();
  }
};

namespace {

void SavePicture(const WebPPicture& pic, const std::string& name) {
  std::string safe_name = name;
  std::replace(safe_name.begin(), safe_name.end(), '/', '_');
  const std::filesystem::path out_name =
      std::filesystem::path(safe_name).replace_extension(".pam");
  const std::string filename =
      (std::filesystem::path(absl::GetFlag(FLAGS_dump_prefix)) / out_name)
          .string();
  CHECK(testing::SavePicture(pic, PAM, filename));
  LOG(INFO) << "Dumped picture: " << filename;
}

void DoRescalingTest(const char* filename) {
  const int kMaxWidth = 8192;
  const int kMaxHeight = 8192;
  WebPPicture source;
  CHECK(LoadPicture(filename, &source, /*keep_alpha=*/false,
                    /*use_argb=*/false));
  std::seed_seq seq{
      static_cast<uint32_t>(absl::GetFlag(FLAGS_num_tests) * 17 + 33)};
  absl::BitGen rnd(seq);
  for (int use_argb = 0; use_argb <= 1; ++use_argb) {
    if (use_argb) {
      CHECK(WebPPictureYUVAToARGB(&source));
    } else {
      source.use_argb = 0;
    }
    for (int n = 0; n < absl::GetFlag(FLAGS_num_tests); ++n) {
      const int width = source.width;
      const int height = source.height;
      const float rand_x = absl::Uniform<float>(absl::IntervalOpen, rnd, 0, 1);
      const float rand_y = absl::Uniform<float>(absl::IntervalOpen, rnd, 0, 1);
      // we weight the small dimensions more.
      const int new_width = width / 10 + std::pow(rand_x, 2.5) * kMaxWidth;
      const int new_height = height / 10 + std::pow(rand_y, 2.5) * kMaxHeight;
      WebPPicture pic;
      EXPECT_TRUE(WebPPictureCopy(&source, &pic));
      EXPECT_TRUE(WebPPictureRescale(&pic, new_width, new_height));
      if (absl::GetFlag(FLAGS_dump)) {
        SavePicture(pic, absl::StrFormat("dump1_%d_%s", n, filename));
      }
      EXPECT_TRUE(WebPPictureRescale(&pic, width, height));
      if (absl::GetFlag(FLAGS_dump)) {
        SavePicture(pic, absl::StrFormat("dump2_%d_%s", n, filename));
      }
      EXPECT_EQ(width, pic.width);
      EXPECT_EQ(height, pic.height);
      EXPECT_EQ(source.use_argb, pic.use_argb);

      float psnr_values[5];
      EXPECT_TRUE(WebPPictureDistortion(&source, &pic, 0, psnr_values));
      const float psnr = psnr_values[4];
      WebPPictureFree(&pic);

      // The more we shrink in either dimension, the more we lose signal.
      // Hence, the max_ratio-dependent psnr threshold.
      const double ratio_x =
          1. * std::max(new_width, width) / std::min(new_width, width);
      const double ratio_y =
          1. * std::max(new_height, height) / std::min(new_height, height);
      const double max_ratio = 1. + std::fabs(std::max(ratio_x, ratio_y) - 1.);
      EXPECT_GE(psnr, (max_ratio <= 1.) ? 31. : 31. - max_ratio * 1.25)
          << " ratio: " << max_ratio;
      EXPECT_GE(psnr, 20.);

      if (absl::GetFlag(FLAGS_print_details)) {
        printf(
            "%d,%d -> %d,%d (ratio:%.3f) "
            "psnr: (%.3f %.3f %.3f %.3f) %.3f (use_argb=%d)\n",
            width, height, new_width, new_height, max_ratio, psnr_values[0],
            psnr_values[1], psnr_values[2], psnr_values[3], psnr,
            source.use_argb);
      }
    }
  }
  WebPPictureFree(&source);
}

void DoRescalingSameSizeTest(const char* filename) {
  for (bool use_argb : {false, true}) {
    WebPPicture source, pic;
    CHECK(LoadPicture(filename, &source, /*keep_alpha=*/false,
                      /*use_argb=*/false));
    if (use_argb) CHECK(WebPPictureYUVAToARGB(&source));
    const int width = source.width;
    const int height = source.height;
    EXPECT_TRUE(WebPPictureCopy(&source, &pic));
    EXPECT_TRUE(WebPPictureRescale(&pic, width, height));
    if (absl::GetFlag(FLAGS_dump)) {
      SavePicture(pic, absl::StrFormat("dump_same_size_%s", filename));
    }
    float psnr_values[5];
    EXPECT_TRUE(WebPPictureDistortion(&source, &pic, 0, psnr_values));
    WebPPictureFree(&pic);
    WebPPictureFree(&source);
    const float psnr = psnr_values[4];
    EXPECT_GE(psnr, 99.);
    if (absl::GetFlag(FLAGS_print_details)) {
      printf("%d,%d: psnr = (%.3f %.3f %.3f %.3f) %.3f dB (use_argb=%d)\n",
             width, height, psnr_values[0], psnr_values[1], psnr_values[2],
             psnr_values[3], psnr, pic.use_argb);
    }
  }
}

//-----------------------------------------------------------------------------

void RescaleConstantPlaneTest(int src_width, int src_height, int dst_width,
                              int dst_height) {
  EXPECT_TRUE(
      WebPRescalerNeeds64Bit(src_width, src_height, dst_width, dst_height));
  const std::vector<uint8_t> src_row(src_width, 255);
  std::vector<uint8_t> dst(dst_width * dst_height, 0);
  const uint64_t work_size = WebPRescalerWorkSize(
      src_width, src_height, dst_width, dst_height, /*num_channels=*/1);
  ASSERT_TRUE(CheckSizeOverflow(work_size));
  std::vector<rescaler_accum_t> work(
      (work_size + sizeof(rescaler_accum_t) - 1) / sizeof(rescaler_accum_t));
  WebPRescaler rescaler;
  ASSERT_TRUE(WebPRescalerInit(&rescaler, src_width, src_height, dst.data(),
                               dst_width, dst_height, /*dst_stride=*/dst_width,
                               /*num_channels=*/1,
                               reinterpret_cast<rescaler_t*>(work.data())));
  int y = 0;
  while (y < src_height) {
    y += WebPRescalerImport(&rescaler, src_height - y, src_row.data(),
                            /*src_stride=*/0);
    WebPRescalerExport(&rescaler);
  }
  for (int i = 0; i < dst_width * dst_height; ++i) {
    EXPECT_EQ(dst[i], 255) << "i=" << i;
  }
}

// Rescales a virtual `src_width x src_height` plane built by repeating
// `src_row` (`src_stride == 0`) under the specified CPU dispatch, allowing
// large shrink ratios without allocating a full 2D source image. When
// `force_c_dsp` is true, explicitly binds the unconditionally exported `*_C`
// rescaler DSP pointers so pure C is tested even on ARM64 builds with
// `WEBP_NEON_OMIT_C_CODE == 1`.
std::vector<uint8_t> RunRescalerSingleRow(int src_width, int src_height,
                                          int dst_width, int dst_height,
                                          int num_channels,
                                          const std::vector<uint8_t>& src_row,
                                          VP8CPUInfo cpu_info,
                                          bool force_c_dsp = false) {
  VP8GetCPUInfo = cpu_info;
  const uint64_t work_size = WebPRescalerWorkSize(
      src_width, src_height, dst_width, dst_height, num_channels);
  // Use rescaler_accum_t to guarantee 64-bit alignment for the 64-bit path.
  std::vector<rescaler_accum_t> work(
      (work_size + sizeof(rescaler_accum_t) - 1) / sizeof(rescaler_accum_t));
  std::vector<uint8_t> dst(
      static_cast<size_t>(dst_width) * dst_height * num_channels, 0);
  WebPRescaler rescaler;
  if (!WebPRescalerInit(&rescaler, src_width, src_height, dst.data(), dst_width,
                        dst_height, dst_width * num_channels, num_channels,
                        reinterpret_cast<rescaler_t*>(work.data()))) {
    return {};
  }
  const WebPRescalerImportRowFunc saved_import_expand =
      WebPRescalerImportRowExpand;
  const WebPRescalerImportRowFunc saved_import_shrink =
      WebPRescalerImportRowShrink;
  const WebPRescalerExportRowFunc saved_export_expand =
      WebPRescalerExportRowExpand;
  const WebPRescalerExportRowFunc saved_export_shrink =
      WebPRescalerExportRowShrink;
  if (force_c_dsp) {
    WebPRescalerImportRowExpand = WebPRescalerImportRowExpand_C;
    WebPRescalerImportRowShrink = WebPRescalerImportRowShrink_C;
    WebPRescalerExportRowExpand = WebPRescalerExportRowExpand_C;
    WebPRescalerExportRowShrink = WebPRescalerExportRowShrink_C;
  }
  int y = 0;
  while (y < src_height) {
    y += WebPRescalerImport(&rescaler, src_height - y, src_row.data(),
                            /*src_stride=*/0);
    WebPRescalerExport(&rescaler);
  }
  if (force_c_dsp) {
    WebPRescalerImportRowExpand = saved_import_expand;
    WebPRescalerImportRowShrink = saved_import_shrink;
    WebPRescalerExportRowExpand = saved_export_expand;
    WebPRescalerExportRowShrink = saved_export_shrink;
  }
  EXPECT_TRUE(WebPRescalerInputDone(&rescaler));
  EXPECT_TRUE(WebPRescalerOutputDone(&rescaler));
  return dst;
}

}  // namespace

//-----------------------------------------------------------------------------

TEST_P(RescalingTest, TestRescaling) {
  DoRescalingTest("lossy_extreme_probabilities.webp");
  DoRescalingTest("vp80-00-comprehensive-008.webp");
}

TEST_P(RescalingTest, TestRescalingSameSize) {
  DoRescalingSameSizeTest("peak.pam");
  DoRescalingSameSizeTest("bug3.webp");
  DoRescalingSameSizeTest("lossy_alpha1.webp");
  DoRescalingSameSizeTest("very_short.webp");
}

TEST_P(RescalingTest, TestBadRescaling) {
  WebPPicture pic, copy;
  ASSERT_TRUE(WebPPictureInit(&pic));

  pic.width = 100;
  pic.height = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  ASSERT_TRUE(FillRandom(&pic, 6435423));

  ASSERT_TRUE(WebPPictureInit(&copy));
  ASSERT_TRUE(WebPPictureCopy(&pic, &copy));
  EXPECT_TRUE(WebPPictureRescale(&copy, 50, 0));
  WebPPictureFree(&copy);

  // try to rescale to 49x? without the rescaling width going to 0
  ASSERT_TRUE(WebPPictureCopy(&pic, &copy));
  EXPECT_TRUE(WebPPictureRescale(&copy, 49, 0));
  WebPPictureFree(&copy);

  ASSERT_TRUE(WebPPictureCopy(&pic, &copy));
  EXPECT_TRUE(WebPPictureRescale(&copy, 1, 0));
  WebPPictureFree(&copy);

  // invalid dimension
  EXPECT_FALSE(WebPPictureRescale(&pic, 0, 0));

  WebPPictureFree(&pic);
}

TEST(Rescaling, GetScaledDimensionsOverflow) {
  // 16383 * 262161 = 4,294,983,663 = 0x100003FEF, which truncates to 16367
  // when cast to int before checking max_size.
  struct Case {
    int src_w, src_h, w, h;
  };
  const Case cases[] = {
      {16383, 1, 0, 262161},
      {1, 16383, 262161, 0},
      {(1 << 30) + 1, 1, 0, 4},
  };
  for (const Case& c : cases) {
    int scaled_w = c.w;
    int scaled_h = c.h;
    EXPECT_EQ(
        WebPRescalerGetScaledDimensions(c.src_w, c.src_h, &scaled_w, &scaled_h),
        0)
        << "src=" << c.src_w << "x" << c.src_h << " init=" << c.w << "x" << c.h
        << " scaled=" << scaled_w << "x" << scaled_h;
    EXPECT_EQ(scaled_w, c.w);
    EXPECT_EQ(scaled_h, c.h);
  }
}

TEST(Rescaling, GetScaledDimensionsInvalidInputs) {
  constexpr int kMaxSize = std::numeric_limits<int>::max() / 2;
  struct Case {
    int src_w, src_h, w, h;
  };
  const Case cases[] = {
      // Zero source dimensions.
      {0, 0, 50, 50},
      {100, 0, 50, 50},
      {0, 100, 50, 50},
      {100, 0, 0, 50},
      {0, 100, 50, 0},
      // Negative inputs.
      {-1, 100, 50, 50},
      {100, -1, 50, 50},
      {100, 100, -1, 50},
      {100, 100, 50, -1},
      // Both scaled dimensions zero.
      {100, 100, 0, 0},
      // Scaled dimension exceeds max_size (including when the computed
      // dimension fits).
      {1, 1000, 0, kMaxSize + 1},
      {1000, 1, kMaxSize + 1, 0},
      {100, 100, kMaxSize + 1, 50},
      {100, 100, 50, kMaxSize + 1},
  };
  for (const Case& c : cases) {
    int scaled_w = c.w;
    int scaled_h = c.h;
    EXPECT_EQ(
        WebPRescalerGetScaledDimensions(c.src_w, c.src_h, &scaled_w, &scaled_h),
        0)
        << "src=" << c.src_w << "x" << c.src_h << " init=" << c.w << "x" << c.h
        << " scaled=" << scaled_w << "x" << scaled_h;
    EXPECT_EQ(scaled_w, c.w);
    EXPECT_EQ(scaled_h, c.h);
  }

  // Valid boundary dimensions at max_size.
  int scaled_w = 0;
  int scaled_h = kMaxSize;
  EXPECT_EQ(WebPRescalerGetScaledDimensions(1, 1, &scaled_w, &scaled_h), 1);
  EXPECT_EQ(scaled_w, kMaxSize);
  EXPECT_EQ(scaled_h, kMaxSize);

  scaled_w = kMaxSize;
  scaled_h = 0;
  EXPECT_EQ(WebPRescalerGetScaledDimensions(1, 1, &scaled_w, &scaled_h), 1);
  EXPECT_EQ(scaled_w, kMaxSize);
  EXPECT_EQ(scaled_h, kMaxSize);
}

TEST_P(RescalingTest, Needs64BitHorizontalRounding) {
  // 16383x513 -> 639x1: 255 * 16383 * 514 = 2,147,319,810 <= INT32_MAX,
  // but MULT_FIX rounding in WebPRescalerImportRowShrink adds up to
  // dst_width / 2 per row (+319), pushing 514 rows to 2,147,483,776 > INT_MAX.
  RescaleConstantPlaneTest(16383, 513, 639, 1);
  // Also keep the UINT32_MAX boundary case: 16368x1029 -> 501x1.
  RescaleConstantPlaneTest(16368, 1029, 501, 1);
}

TEST_P(RescalingTest, Needs64BitVerticalCarryOver) {
  // 16368x1540 -> 1x3: ceil(1540 / 3) = 514 and 255 * 16368 * 514 <=
  // INT32_MAX, but vertical carry-over adds up to one extra row (515 rows =
  // 2,149,527,600 > INT32_MAX).
  RescaleConstantPlaneTest(16368, 1540, 1, 3);
  // Also keep the UINT32_MAX boundary case: 16368x3086 -> 1x3.
  RescaleConstantPlaneTest(16368, 3086, 1, 3);
}

void ExpectRescalerParity(const std::vector<uint8_t>& opt,
                          const std::vector<uint8_t>& c,
                          bool allow_off_by_one) {
  if (!allow_off_by_one) {
    EXPECT_EQ(opt, c);
    return;
  }
  ASSERT_EQ(opt.size(), c.size());
  for (size_t i = 0; i < c.size(); ++i) {
    EXPECT_NEAR(opt[i], c[i], 1) << "at index " << i;
  }
}

TEST_P(RescalingTest, LargeShrinkConstantRowAndExpandParity) {
  // NEON uses signed vqrdmulhq_s32/vqdmulhq_s32 with scale >> 1, which may
  // differ by +/- 1 from C.
#if defined(WEBP_HAVE_NEON)
  const bool is_neon =
      WEBP_NEON_OMIT_C_CODE || (GetParam() != nullptr && GetParam()(kNEON));
#else
  const bool is_neon = false;
#endif
  // 16383x800 -> 8x1 with constant value 180 reaches irow = 2,359,152,000 >
  // INT32_MAX (while <= UINT32_MAX). WebPRescalerNeeds64Bit() routes this to
  // the 64-bit path so signed NEON vqrdmulhq_s32 cannot overflow.
  ASSERT_NE(WebPRescalerNeeds64Bit(16383, 800, 8, 1), 0);
  // 16383x500 -> 8x1 stays below INT32_MAX and exercises the 8-wide 32-bit
  // SIMD export loop (dst_width * num_channels >= 8).
  ASSERT_EQ(WebPRescalerNeeds64Bit(16383, 500, 8, 1), 0);
  for (int src_height : {800, 500}) {
    for (int num_channels : {1, 4}) {
      const std::vector<uint8_t> src_row(16383 * num_channels, 180);
      const std::vector<uint8_t> dst_c =
          RunRescalerSingleRow(16383, src_height, 8, 1, num_channels, src_row,
                               /*cpu_info=*/kCPUInfos[0], /*force_c_dsp=*/true);
      const std::vector<uint8_t> dst_opt =
          RunRescalerSingleRow(16383, src_height, 8, 1, num_channels, src_row,
                               /*cpu_info=*/GetParam());
      ASSERT_EQ(dst_c.size(), static_cast<size_t>(8 * num_channels));
      EXPECT_EQ(dst_opt, dst_c);
      for (uint8_t v : dst_opt) {
        EXPECT_EQ(v, 180);
      }
    }
  }

  // Vertical expand with odd fy_scale and x_out_max >= 8 covering both
  // y_accum == 0 and y_accum != 0 branches.
  const std::vector<uint8_t> expand_row = {0,   1,   127, 255, 17,  133,
                                           200, 254, 42,  99,  180, 250};
  const std::vector<uint8_t> expand_c =
      RunRescalerSingleRow(3, 2, 4, 4, 4, expand_row, kCPUInfos[0],
                           /*force_c_dsp=*/true);
  const std::vector<uint8_t> expand_opt =
      RunRescalerSingleRow(3, 2, 4, 4, 4, expand_row, GetParam());
  ExpectRescalerParity(expand_opt, expand_c, is_neon);

  // 2 -> 2172 has x_add = 2171 (odd fy_scale = 0x1e2fdf). With {237, 238},
  // index 1086 (inside the 8-wide SIMD loop) has frow[1086] = 515613, which
  // sits just above a half-integer boundary (238 in C; 237 in NEON because
  // vqrdmulhq_s32 shifts fy_scale >> 1).
  const std::vector<uint8_t> boundary_row = {237, 238};
  for (int src_h : {1, 2}) {
    const int dst_h = src_h * 2;
    const std::vector<uint8_t> boundary_c = RunRescalerSingleRow(
        2, src_h, 2172, dst_h, 1, boundary_row, kCPUInfos[0],
        /*force_c_dsp=*/true);
    const std::vector<uint8_t> boundary_opt = RunRescalerSingleRow(
        2, src_h, 2172, dst_h, 1, boundary_row, GetParam());
    ASSERT_EQ(boundary_c.size(), static_cast<size_t>(2172 * dst_h));
    EXPECT_EQ(boundary_c[1086], 238);
    ExpectRescalerParity(boundary_opt, boundary_c, is_neon);
  }
  // Restore the fixture's CPU dispatch in case subsequent checks rely on it.
  VP8GetCPUInfo = GetParam();
}

TEST_P(RescalingTest, LargeExpandFrowAboveIntMax) {
  // 9,000,000x2 -> 8x3 with constant value 240 triggers vertical expand
  // (both y_accum == 0 and y_accum != 0) with frow[x] = 2,160,000,000 >
  // INT32_MAX (<= UINT32_MAX) and x_out_max == 8. RescalerExportRowExpand_NEON
  // must fall back to the unsigned scalar path instead of overflowing signed
  // vqrdmulhq_s32 (which would saturate to 255).
  const std::vector<uint8_t> src_row(9000000, 240);
  const std::vector<uint8_t> dst_c =
      RunRescalerSingleRow(9000000, 2, 8, 3, 1, src_row,
                           /*cpu_info=*/kCPUInfos[0], /*force_c_dsp=*/true);
  const std::vector<uint8_t> dst_opt =
      RunRescalerSingleRow(9000000, 2, 8, 3, 1, src_row,
                           /*cpu_info=*/GetParam());
  ASSERT_EQ(dst_c.size(), static_cast<size_t>(8 * 3));
  EXPECT_EQ(dst_opt, dst_c);
  for (uint8_t v : dst_opt) {
    EXPECT_EQ(v, 240);
  }
  VP8GetCPUInfo = GetParam();
}

//-----------------------------------------------------------------------------

INSTANTIATE_TEST_SUITE_P(Tests, RescalingTest, ::testing::ValuesIn(kCPUInfos));

TEST(RescalerUtils, Needs64BitExtremeDownscale) {
  // 16383x16383 -> 1x1: a huge number of source rows (16383) accumulate into
  // a single output row, each contributing up to 255 * src_width. Overflows
  // a 32-bit accumulator; see WebPRescalerNeeds64Bit().
  EXPECT_TRUE(WebPRescalerNeeds64Bit(16383, 16383, 1, 1));
}

TEST(RescalerUtils, Needs64BitExtremeUpscale) {
  // 64x128 -> 524288x1: horizontal upscale makes each row contribute up to
  // 255 * (dst_width - 1), and 128 rows accumulate into the single output
  // row (dst_height == 1). Also overflows a 32-bit accumulator.
  EXPECT_TRUE(WebPRescalerNeeds64Bit(64, 128, 524288, 1));
}
