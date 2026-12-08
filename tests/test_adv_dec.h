// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for advanced decoding API unit tests.

#ifndef WEBP_TESTS_TEST_ADV_DEC_H_
#define WEBP_TESTS_TEST_ADV_DEC_H_

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dec/webpi_dec.h"
#include "src/utils/rescaler_utils.h"
#include "src/webp/decode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

// If either options.scaled_width/height is 0, recalculate the scaled size
// incorporating cropping. 'ref' may be the source image or the decoded image
// after applying crop / scale, therefore validation of the resulting
// dimensions is left to the caller.
inline void GetScaledDimensions(const WebPDecBuffer& ref,
                                const WebPDecoderOptions& options,
                                int* const scaled_width,
                                int* const scaled_height) {
  int sw = options.scaled_width;
  int sh = options.scaled_height;
  if (sw == 0 || sh == 0) {
    if (options.use_cropping) {
      CHECK(WebPRescalerGetScaledDimensions(options.crop_width,
                                            options.crop_height, &sw, &sh));
    } else {
      CHECK(WebPRescalerGetScaledDimensions(ref.width, ref.height, &sw, &sh));
    }
  }
  *scaled_width = sw;
  *scaled_height = sh;
}

inline void CheckDecodedArea(const WebPIDecoder& idec,
                             const WebPDecoderConfig& config, bool is_final) {
  int height = -1;
  int left, top, width;
  const WebPDecBuffer* const buf =
      WebPIDecodedArea(&idec, &left, &top, &width, &height);
  CHECK_EQ(left, 0);
  CHECK_EQ(top, 0);

  int expected_width, expected_height;
  if (config.options.use_scaling) {
    if (buf != nullptr) {
      GetScaledDimensions(*buf, config.options, &expected_width,
                          &expected_height);
    } else {
      expected_width = config.options.scaled_width;
      expected_height = config.options.scaled_height;
    }
  } else if (config.options.use_cropping) {
    expected_width = config.options.crop_width;
    expected_height = config.options.crop_height;
  } else {
    expected_width = config.input.width;
    expected_height = config.input.height;
  }
  if (buf != nullptr) {
    CHECK(buf == &config.output);
    if (is_final) {
      CHECK_EQ(width, expected_width);
      CHECK_EQ(height, expected_height);
    } else {
      CHECK_LE(width, expected_width);
      CHECK_LE(height, expected_height);
    }
  } else {
    CHECK_EQ(width, 0);
    CHECK_EQ(height, 0);
  }
}

inline void CheckIncrementalDecode(const std::string& webp, int imode,
                                   WebPDecoderConfig* config) {
  absl::BitGen rnd;
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();
  EXPECT_TRUE(WebPValidateDecoderConfig(config));
  ResetDSPFunctionPointers();
  if (imode == INCREMENTAL_NONE) {
    CHECK_EQ(WebPDecode(data, data_size, config), VP8_STATUS_OK);
  } else {
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, config);
    CHECK(idec != nullptr);
    size_t pos = 0;
    while (true) {
      const size_t new_pos =
          std::min(pos + 1 + absl::Uniform<int32_t>(rnd, 0, 5000), data_size);
      VP8StatusCode status;
      if (imode == INCREMENTAL_APPEND) {
        status = WebPIAppend(idec, data + pos, new_pos - pos);
      } else {
        status = WebPIUpdate(idec, data, new_pos);
      }
      if (status == VP8_STATUS_SUSPENDED) {
        CHECK_LT(pos, data_size);
        CheckDecodedArea(*idec, *config, false);
      } else if (status == VP8_STATUS_OK) {
        CheckDecodedArea(*idec, *config, true);
        break;
      } else {
        LOG(FATAL) << "Unexpected status " << status;
      }
      pos = new_pos;
    }
    WebPIDelete(idec);
  }
}

struct ExhaustiveScalingCroppingTestCase {
  const char* name;
  int width_max, height_max;
};

class ExhaustiveScalingCroppingTest
    : public ::testing::TestWithParam<ExhaustiveScalingCroppingTestCase> {};

inline void RunExhaustiveScalingCroppingTest(
    const ExhaustiveScalingCroppingTestCase& test_case) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.name, &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  WebPBitstreamFeatures input;
  ASSERT_EQ(VP8_STATUS_OK, WebPGetFeatures(data, data_size, &input));
  const int width = input.width;
  const int height = input.height;

  // Initialize configuration (once for all, note).
  WebPDecoderConfig config;
  ASSERT_EQ(1, WebPInitDecoderConfig(&config));
  for (int csp = MODE_RGB; csp < MODE_LAST; ++csp) {
    // cases 0, 1: crop 0,0,width-1,height-1
    // cases 2, 3: crop 0,0,1,1
    // cases 4, 5: no-crop
    // cases 0, 2, 4: scale dim x 1
    // cases 1, 3, 5: scale 1 x dim
    for (int n = 0; n <= 5; ++n) {
      const WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(csp);
      config.options.use_cropping = (n < 4);
      config.options.use_scaling = 1;
      config.options.bypass_filtering = true;
      CHECK(WebPInitDecBuffer(&config.output));
      config.output.colorspace = mode;
      for (int dim = 1;
           dim < (n & 1 ? test_case.width_max : test_case.height_max); ++dim) {
        config.options.alpha_dithering_strength = (dim & 1) ? 80 : 0;
        config.options.crop_left = 0;
        config.options.crop_top = 0;
        config.options.crop_width = (n & 2) ? 1 : width > 1 ? width - 1 : 1;
        config.options.crop_height = (n & 2) ? 1 : height > 1 ? height - 1 : 1;
        config.options.scaled_width = (n & 1) ? dim : 1;
        config.options.scaled_height = (n & 1) ? 1 : dim;
        for (int imode = INCREMENTAL_NONE; imode <= INCREMENTAL_UPDATE;
             ++imode) {
          CheckIncrementalDecode(webp, imode, &config);
          WebPFreeDecBuffer(&config.output);
        }
      }
      WebPFreeDecBuffer(&config.output);
    }
  }
}

struct CroppingTestCase {
  const char* name;
  bool is_lossless;
};

class CroppingTest : public ::testing::TestWithParam<CroppingTestCase> {};

inline void RunCroppingTest(const CroppingTestCase& test_case, int num_tests,
                            bool details, bool dump) {
  const bool is_lossless = test_case.is_lossless;
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.name, &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  // Retrieve bitstream specs.
  WebPBitstreamFeatures input;
  ASSERT_EQ(VP8_STATUS_OK, WebPGetFeatures(data, data_size, &input));
  const int width = input.width;
  const int height = input.height;
  EXPECT_EQ(input.format, is_lossless ? 2 : 1);
  if (details) {
    printf("File:%s dimension:%dx%d\n", test_case.name, width, height);
  }

  // Initialize configuration (once for all, note).
  WebPDecoderConfig config;
  ASSERT_EQ(1, WebPInitDecoderConfig(&config));
  int max_max_diff = 0;

  for (int csp = MODE_RGB; csp <= MODE_LAST; ++csp) {
    // When decoding a lossless file to YUV, there's first a decoding to RGB
    // and then an RGB->YUV conversion, with U/V subsampling. We can only
    // expect an exact match if the cropping rectangle has even dimensions.
    const int snap_unit = (is_lossless && csp >= MODE_YUV) ? 1 : 0;
    for (int filter = 0; filter <= 1; ++filter) {
      for (int fancy = 0; fancy <= (csp < MODE_YUV ? 1 : 0); ++fancy) {
        const bool include_boundary = !fancy;
        absl::BitGen rnd;
        config.options.use_cropping = 0;
        config.options.no_fancy_upsampling = !fancy;
        config.options.bypass_filtering = !filter;
        config.options.flip = 0;
        config.output.colorspace = static_cast<WEBP_CSP_MODE>(csp);

        if (csp == MODE_LAST) {
          // Special case! Test we abort correctly when using bad colorspace.
          CHECK_EQ(WebPDecode(data, data_size, &config),
                   VP8_STATUS_INVALID_PARAM);
          continue;
        }

        // Decode reference with the new fancy/filter settings.
        CHECK_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
        CHECK_EQ(config.input.width, width);
        CHECK_EQ(config.input.height, height);
        CHECK(!memcmp(&config.input, &input, sizeof(input)));

        // Grab the reference.
        WebPDecBuffer ref;
        WebPGrabDecBuffer(&config.output, &ref);

        // Reset output buffer to be de-coupled from the grabbed reference.
        CHECK(WebPInitDecBuffer(&config.output));

        for (int imode = INCREMENTAL_NONE; imode <= INCREMENTAL_UPDATE;
             ++imode) {
          for (int n = 0; n < num_tests; ++n) {
            CHECK(WebPInitDecBuffer(&config.output));
            config.output.colorspace = static_cast<WEBP_CSP_MODE>(csp);
            const int left =
                absl::Uniform<int32_t>(rnd, 0, width - 1) & ~snap_unit;
            const int right =
                (left + 1 + absl::Uniform<int32_t>(rnd, 0, width - left - 1) +
                 snap_unit) &
                ~snap_unit;
            const int top =
                absl::Uniform<int32_t>(rnd, 0, height - 1) & ~snap_unit;
            const int bottom =
                (top + 1 + absl::Uniform<int32_t>(rnd, 0, height - top - 1) +
                 snap_unit) &
                ~snap_unit;
            // Ensure use_cropping is treated as a boolean regardless of the
            // non-zero value.
            config.options.use_cropping = (n == 0) ? INT_MIN / 2 : n;
            config.options.crop_left = left;
            config.options.crop_top = top;
            config.options.crop_width = right - left;
            config.options.crop_height = bottom - top;
            config.options.flip = (n % 3) == 0;
            CheckIncrementalDecode(webp, imode, &config);
            CHECK_EQ(config.output.colorspace, ref.colorspace);

            // Compare the cropped version to the reference pixels.
            const int max_diff = GetMaxAbsDiff(&config, &ref, include_boundary,
                                               is_lossless ? 0 : 1, dump);
            max_max_diff = std::max(max_diff, max_max_diff);
            if (details) {
              printf(
                  "CSP:%d (fancy:%d flip:%d) Crop:%dx%d at %d,%d max"
                  " diff:%d max max diff:%d\n",
                  csp, fancy, config.options.flip, config.options.crop_width,
                  config.options.crop_height, config.options.crop_left,
                  config.options.crop_top, max_diff, max_max_diff);
            } else {
              CHECK_EQ(max_diff, 0)
                  << "CSP: " << csp << " file: " << test_case.name;
            }
            WebPFreeDecBuffer(&config.output);
          }
        }
        WebPFreeDecBuffer(&ref);
      }
    }
  }
  // shouldn't crash, even if config.output is already free'd
  WebPFreeDecBuffer(&config.output);
}

#endif  // WEBP_TESTS_TEST_ADV_DEC_H_
