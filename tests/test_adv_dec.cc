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
// Unit-tests for advanced decoding API.

#include "tests/test_adv_dec.h"

#include <climits>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "gtest/gtest.h"
#include "src/dec/webpi_dec.h"  // WebPGrabDecBuffer, etc.
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

using testing::ReadTestFileToStringOrDie;

ABSL_FLAG(bool, details, false,
          "if true, print extra test details (and skip some CHECKs).");
ABSL_FLAG(bool, dump, false,
          "if true, dump PNG for reference and decoded pictures.");
ABSL_FLAG(int32_t, num_tests, 10, "how many tests to perform.");

namespace {

static constexpr ExhaustiveScalingCroppingTestCase
    kExhaustiveScalingCroppingCases[] = {{"small_1x1.webp", 33, 33},
                                         {"lossy_alpha1.webp", 4, 4}};

TEST_P(ExhaustiveScalingCroppingTest, TestExhaustiveScalingCropping) {
  RunExhaustiveScalingCroppingTest(GetParam());
}

INSTANTIATE_TEST_SUITE_P(ExhaustiveScalingCroppingTestInstantiation,
                         ExhaustiveScalingCroppingTest,
                         ::testing::ValuesIn(kExhaustiveScalingCroppingCases));

TEST(ExtremeScalingTest, IntegerOverflow) {
  std::string webp;
  ReadTestFileToStringOrDie("bryce.webp", &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  WebPBitstreamFeatures input;
  ASSERT_EQ(WebPGetFeatures(data, data_size, &input), VP8_STATUS_OK);

  WebPDecoderConfig config;
  ASSERT_EQ(WebPInitDecoderConfig(&config), 1);
  CHECK(WebPInitDecBuffer(&config.output));
  config.output.colorspace = MODE_RGB;
  // The source is 11158x2156 so we have 2^20 x 2156 (12-bits) during the
  // scale ratio calculation. The calculation is independent of the colorspace
  // and decode mode so we just use one as the scaling will be slow.
  config.options.use_scaling = 1;
  config.options.scaled_width = 1 << 20;
  config.options.scaled_height = 1;
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));
  EXPECT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
  WebPFreeDecBuffer(&config.output);
}

static constexpr CroppingTestCase kCroppingTestCases[] = {
    {"lossy_extreme_probabilities.webp", false},
    {"lossy_alpha1.webp", false},
    {"lossless_vec_1_0.webp", true},
    {"lossless_color_transform.webp", true}};

TEST_P(CroppingTest, TestCropping) {
  RunCroppingTest(GetParam(), absl::GetFlag(FLAGS_num_tests),
                  absl::GetFlag(FLAGS_details), absl::GetFlag(FLAGS_dump));
}

INSTANTIATE_TEST_SUITE_P(CroppingTestInstantiation, CroppingTest,
                         ::testing::ValuesIn(kCroppingTestCases));

//------------------------------------------------------------------------------

TEST(AdvAPI, TestAdvancedAPIError) {  // test advanced-API bad calls
  WebPDecoderConfig config;
  CHECK_EQ(WebPInitDecoderConfig(NULL), 0);
  CHECK_EQ(WebPInitDecoderConfigInternal(&config, -1), 0);
  CHECK_EQ(WebPInitDecoderConfig(&config), 1);

  WebPBitstreamFeatures features;
  const uint8_t fake_buf[] = {16, 23, 68, 16, 73, 64, 71};
  const size_t fake_size = sizeof(fake_buf);

  CHECK_EQ(WebPGetFeaturesInternal(fake_buf, fake_size, &features, -1),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPGetFeatures(NULL, fake_size, &features),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPGetFeatures(fake_buf, 0, &features), VP8_STATUS_NOT_ENOUGH_DATA);
  CHECK_EQ(WebPGetFeatures(fake_buf, fake_size, NULL),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPGetFeatures(fake_buf, fake_size, &features),
           VP8_STATUS_NOT_ENOUGH_DATA);

  CHECK_EQ(WebPDecode(NULL, fake_size, &config), VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPDecode(fake_buf, 0, &config), VP8_STATUS_BITSTREAM_ERROR);
  CHECK_EQ(WebPDecode(fake_buf, fake_size, NULL), VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPDecode(fake_buf, fake_size, &config),
           VP8_STATUS_BITSTREAM_ERROR);

  // The following NULL-parameter calls are legal:
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPIDecode(NULL, fake_size, &config)));
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPIDecode(fake_buf, 0, &config)));
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPIDecode(fake_buf, fake_size, NULL)));
}

//------------------------------------------------------------------------------

class TestDecBuffer : public ::testing::TestWithParam<int> {};

TEST_P(TestDecBuffer, DecodeToDecBuffer) {
  const int is_external = GetParam();
  WebPDecBuffer buf;
  uint8_t fake_buf[] = {65, 43, 35};
  CHECK_EQ(WebPInitDecBufferInternal(NULL, WEBP_DECODER_ABI_VERSION), 0);
  CHECK_EQ(WebPInitDecBufferInternal(&buf, -1), 0);
  CHECK(WebPInitDecBuffer(&buf));
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(NULL));
  WebPFreeDecBuffer(&buf);

  CHECK(WebPInitDecBuffer(&buf));
  buf.is_external_memory = is_external;
  buf.private_memory = fake_buf;
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&buf));
  CHECK(buf.private_memory == NULL);

  WebPDecBuffer buf2;
  CHECK(WebPInitDecBuffer(&buf));
  buf.is_external_memory = is_external;
  buf.private_memory = fake_buf;
  CHECK(WebPInitDecBuffer(&buf2));
  buf2.is_external_memory = is_external;
  buf2.private_memory = fake_buf + 1;
  EXPECT_NO_FATAL_FAILURE(WebPGrabDecBuffer(&buf, &buf2));
  CHECK_EQ(buf.is_external_memory, 1);
  CHECK(buf.private_memory == NULL);
  CHECK_EQ(buf2.is_external_memory, is_external);
  CHECK_EQ(buf2.private_memory, fake_buf);
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&buf));
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&buf2));

  WebPDecBuffer buf3;
  CHECK(WebPInitDecBuffer(&buf3));
  CHECK(WebPInitDecBuffer(&buf));
  buf.is_external_memory = is_external;
  buf.private_memory = fake_buf;
  EXPECT_NO_FATAL_FAILURE(WebPCopyDecBuffer(&buf, &buf3));
  CHECK_EQ(buf.is_external_memory, is_external);
  CHECK_EQ(buf3.is_external_memory, 1);
  CHECK(buf.private_memory != NULL);
  CHECK(buf3.private_memory == NULL);
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&buf));
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&buf3));
}

INSTANTIATE_TEST_SUITE_P(TestDecBufferInstantiation, TestDecBuffer,
                         ::testing::Values(1, 2));

//------------------------------------------------------------------------------

TEST(AdvAPI, TestBadParamsAPI) {  // Test erroneous calls on WebPDecParams
  EXPECT_NO_FATAL_FAILURE(WebPResetDecParams(NULL));  // shouldn't crash

  WebPDecParams params;
  WebPResetDecParams(&params);

  WebPDecoderOptions options;
  params.options = &options;

  WebPDecBuffer output;
  CHECK(WebPInitDecBuffer(&output));
  params.output = &output;

  CHECK_EQ(WebPAllocateDecBuffer(0, 0, &options, params.output),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPAllocateDecBuffer(-1, 240, &options, params.output),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPAllocateDecBuffer(320, -1, &options, params.output),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPAllocateDecBuffer(320, 240, &options, NULL),
           VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(WebPAllocateDecBuffer(320, 240, NULL, params.output), VP8_STATUS_OK);
  CHECK_EQ(WebPAllocateDecBuffer(200, 200, NULL, params.output), VP8_STATUS_OK);

  WebPResetDecParams(&params);
  WebPFreeDecBuffer(&output);  // reclaim memory
}

//------------------------------------------------------------------------------

WebPRGBABuffer* InitValidRGBABuffer(WebPDecBuffer* const output, int w, int h,
                                    WEBP_CSP_MODE csp_mode) {
  static uint8_t dummy8;
  output->colorspace = csp_mode;
  output->is_external_memory = 1;
  output->width = w;
  output->height = h;
  WebPRGBABuffer* const buf = &output->u.RGBA;
  buf->rgba = &dummy8;
  const size_t bpp = kModeBpp[csp_mode];
  buf->stride = bpp * w + 3;
  buf->size = buf->stride * (h - 1) + bpp * w;
  return buf;
}

WebPYUVABuffer* InitValidYUVABuffer(WebPDecBuffer* const output, int w, int h,
                                    WEBP_CSP_MODE csp_mode) {
  static uint8_t dummy8;
  const int uv_w = (w + 1) / 2, uv_h = (h + 1) / 2;
  output->colorspace = csp_mode;
  output->is_external_memory = 1;
  output->width = w;
  output->height = h;
  WebPYUVABuffer* const buf = &output->u.YUVA;
  buf->y = &dummy8;
  buf->u = &dummy8;
  buf->v = &dummy8;
  buf->a = &dummy8;
  buf->y_stride = w + 7;
  buf->u_stride = uv_w + 3;
  buf->v_stride = uv_w + 5;
  buf->a_stride = w + 11;
  buf->y_size = buf->y_stride * (h - 1) + w;
  buf->u_size = buf->u_stride * (uv_h - 1) + uv_w;
  buf->v_size = buf->v_stride * (uv_h - 1) + uv_w;
  buf->a_size = buf->a_stride * (h - 1) + w;
  return buf;
}

class BadParamTest : public ::testing::TestWithParam<WEBP_CSP_MODE> {};

TEST_P(BadParamTest, TestBadBufferParams) {
  WEBP_CSP_MODE csp_mode = GetParam();
  const int w = 17, h = 17;
  bool done = false;
  if (WebPIsRGBMode(csp_mode)) {
    for (int test_case = 0; !done; ++test_case) {
      WebPDecBuffer output;
      CHECK(WebPInitDecBuffer(&output));
      auto* buf = InitValidRGBABuffer(&output, w, h, csp_mode);
      switch (test_case) {
        case 0:
          buf->rgba = NULL;
          break;
        case 1:
          buf->stride /= 2;
          break;
        case 2:
          buf->size -= 1;
          break;
        default:
          output.is_external_memory = 2;  // just testin'
          done = true;
          break;
      }
      CHECK_EQ(WebPAllocateDecBuffer(w, h, NULL, &output),
               done ? VP8_STATUS_OK : VP8_STATUS_INVALID_PARAM)
          << "Test case #" << test_case;
      WebPFreeDecBuffer(&output);  // shouldn't crash
      WebPFreeDecBuffer(&output);  // try the double-free too
    }
  } else if (csp_mode != MODE_LAST) {
    for (int test_case = 0; !done; ++test_case) {
      WebPDecBuffer output;
      CHECK(WebPInitDecBuffer(&output));
      auto* buf = InitValidYUVABuffer(&output, w, h, csp_mode);
      switch (test_case) {
        case 0:
          buf->y = NULL;
          break;
        case 1:
          buf->y_stride /= 2;
          break;
        case 2:
          buf->y_size -= 1;
          break;
        case 3:
          buf->u = NULL;
          break;
        case 4:
          buf->u_stride /= 2;
          break;
        case 5:
          buf->u_size -= 1;
          break;
        case 6:
          buf->v = NULL;
          break;
        case 7:
          buf->v_stride /= 2;
          break;
        case 8:
          buf->v_size -= 1;
          break;
        case 9: {
          if (!WebPIsAlphaMode(csp_mode)) {
            done = true;  // skip alpha-testing
          } else {
            buf->a = NULL;
          }
          break;
        }
        case 10:
          buf->a_stride /= 2;
          break;
        case 11:
          buf->a_size -= 1;
          break;
        default:
          output.is_external_memory = 2;  // just testin'
          done = true;
          break;
      }
      CHECK_EQ(WebPAllocateDecBuffer(w, h, NULL, &output),
               done ? VP8_STATUS_OK : VP8_STATUS_INVALID_PARAM)
          << "Test case #" << test_case;
      WebPFreeDecBuffer(&output);  // shouldn't crash
      WebPFreeDecBuffer(&output);  // try the double-free too
    }
  } else {  // test invalid csp_mode
    WebPDecBuffer output;
    CHECK(WebPInitDecBuffer(&output));
    InitValidYUVABuffer(&output, w, h, csp_mode);
    CHECK_EQ(WebPAllocateDecBuffer(w, h, NULL, &output),
             VP8_STATUS_INVALID_PARAM);
    WebPFreeDecBuffer(&output);  // shouldn't crash
    WebPFreeDecBuffer(&output);  // try the double-free too
  }
}

INSTANTIATE_TEST_SUITE_P(BadParamTestInstantiation, BadParamTest,
                         ::testing::Values(MODE_YUVA, MODE_YUV, MODE_RGBA,
                                           MODE_BGR, MODE_LAST));

TEST(AdvAPI, TruncatedAfterAlphChunkFeatures) {
  // RIFF/WEBP + VP8X (flags=0, 1x1) + complete ALPH + 1x1 VP8L.
  static const uint8_t kData[] = {
      'R', 'I', 'F', 'F', 46,  0,   0,    0, 'W', 'E', 'B', 'P', 'V', 'P',
      '8', 'X', 10,  0,   0,   0,   0,    0, 0,   0,   0,   0,   0,   0,
      0,   0,   'A', 'L', 'P', 'H', 2,    0, 0,   0,   0,   0,   'V', 'P',
      '8', 'L', 6,   0,   0,   0,   0x2f, 0, 0,   0,   0,   0};
  WebPBitstreamFeatures f_trunc, f_full;
  ASSERT_EQ(WebPGetFeatures(kData, sizeof(kData) - 14, &f_trunc),
            VP8_STATUS_OK);
  ASSERT_EQ(WebPGetFeatures(kData, sizeof(kData), &f_full), VP8_STATUS_OK);
  EXPECT_EQ(f_trunc.has_alpha, 1);
  EXPECT_EQ(f_trunc.has_alpha, f_full.has_alpha);
}

#define TEST_BAD_CROP(top, left, width, height)                               \
  do {                                                                        \
    config.options.crop_left = (top);                                         \
    config.options.crop_top = (left);                                         \
    config.options.crop_width = (width);                                      \
    config.options.crop_height = (height);                                    \
    EXPECT_FALSE(WebPValidateDecoderConfig(&config));                         \
    CHECK_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_INVALID_PARAM); \
  } while (0)

TEST(AdvAPI, TestBadConfigAPI) {  // Test erroneous calls on WebPDecoderConfig
  std::string webp;
  ReadTestFileToStringOrDie("examples/test.webp", &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  WebPDecoderConfig config;
  CHECK_EQ(WebPInitDecoderConfigInternal(&config, -1), 0);
  CHECK_EQ(WebPInitDecoderConfig(&config), 1);

  int width, height;
  {
    WebPBitstreamFeatures features;
    CHECK_EQ(WebPGetFeatures(nullptr, data_size, &features),
             VP8_STATUS_INVALID_PARAM);
    CHECK_EQ(WebPGetFeatures(data, 0, &features), VP8_STATUS_NOT_ENOUGH_DATA);
    CHECK_EQ(WebPGetFeatures(data, 9, &features), VP8_STATUS_NOT_ENOUGH_DATA);
    CHECK_EQ(WebPGetFeatures(data, data_size, nullptr),
             VP8_STATUS_INVALID_PARAM);
    CHECK_EQ(WebPGetFeatures(data, data_size, &features), VP8_STATUS_OK);
    width = features.width;
    height = features.height;
  }

  config.options.use_cropping = 1;

  TEST_BAD_CROP(-1, 0, width, height);
  TEST_BAD_CROP(0, -1, width, height);
  TEST_BAD_CROP(0, 0, width + 1, height);
  TEST_BAD_CROP(0, 0, width, height + 1);
  TEST_BAD_CROP(width - 8, 0, 10, 10);
  TEST_BAD_CROP(0, height - 8, 10, 10);
  TEST_BAD_CROP(0, 0, -width, height);
  TEST_BAD_CROP(0, 0, width, -height);
  TEST_BAD_CROP(width, 0, 1, height);
  TEST_BAD_CROP(0, height, width, 1);
  TEST_BAD_CROP(INT_MAX, 0, width, height);
  TEST_BAD_CROP(0, INT_MAX, width, height);
  TEST_BAD_CROP(0, 0, INT_MAX, height);
  TEST_BAD_CROP(0, 0, width, INT_MAX);
  // Try freeing non-allocated memory after a failure:
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&config.output));
  // Try calling it twice:
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&config.output));

  // Try again, but with real allocated memory now:
  CHECK_EQ(WebPAllocateDecBuffer(32, 24, nullptr, &config.output),
           VP8_STATUS_OK);
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&config.output));
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&config.output));
  CHECK_EQ(config.output.private_memory, nullptr);
}

#undef TEST_BAD_CROP

#define TEST_BAD_SCALING(width, height)                                       \
  do {                                                                        \
    config.options.scaled_width = (width);                                    \
    config.options.scaled_height = (height);                                  \
    EXPECT_FALSE(WebPValidateDecoderConfig(&config));                         \
    CHECK_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_INVALID_PARAM); \
  } while (0)

TEST(AdvAPI, TestBadScalingAPI) {  // Test erroneous scaling calls
  std::string webp;
  ReadTestFileToStringOrDie("examples/test.webp", &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  WebPDecoderConfig config;
  CHECK_EQ(WebPInitDecoderConfigInternal(&config, -1), 0);
  CHECK_EQ(WebPInitDecoderConfig(&config), 1);

  WebPBitstreamFeatures features;
  CHECK_EQ(WebPGetFeatures(data, data_size, &features), VP8_STATUS_OK);
  const int width = features.width;
  const int height = features.height;

  config.options.use_scaling = 1;

  TEST_BAD_SCALING(-1, height);
  TEST_BAD_SCALING(width, -1);
  TEST_BAD_SCALING(0, 0);
  TEST_BAD_SCALING(0, 0x7fffffff);
  TEST_BAD_SCALING(0x7fffffff, 0);
  TEST_BAD_SCALING(1, INT_MAX / 2 + 1);
  TEST_BAD_SCALING(INT_MAX / 2 + 1, 1);

  // Finish with a 'normal' scaling to 1x1.
  config.options.scaled_width = 1;
  config.options.scaled_height = 1;
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));
  CHECK_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
  EXPECT_NO_FATAL_FAILURE(WebPFreeDecBuffer(&config.output));
  CHECK_EQ(config.output.private_memory, nullptr);
}

#undef TEST_BAD_SCALING

// An 8x3 lossy+alpha WebP whose lossless ALPH stream uses 8-bit paletted
// decoding (COLOR_INDEXING_TRANSFORM with 2 colors, bundled to 1x3 bytes).
// Dropping the 14th ALPH byte leaves 96 bits (94 header bits + 2 row symbols),
// so decoding the 3rd and final row reaches src == src_end while reading 1 bit
// past EOF (br->eos == 1).
TEST(AdvancedApi, TruncatedPalettedAlphaAtLastPixel) {
  // RIFF/WEBP + VP8X (8x3 canvas with alpha) + 14-byte paletted ALPH + VP8.
  uint8_t webp[] = {
      'R',  'I',  'F',  'F',  0x4c, 0x00, 0x00, 0x00, 'W',  'E',  'B',  'P',
      'V',  'P',  '8',  'X',  0x0a, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00,
      0x07, 0x00, 0x00, 0x02, 0x00, 0x00, 'A',  'L',  'P',  'H',  0x0e, 0x00,
      0x00, 0x00, 0x01, 0x0f, 0x70, 0x80, 0xff, 0x88, 0xfe, 0x87, 0x38, 0x40,
      0x40, 0x44, 0xc4, 0x00, 'V',  'P',  '8',  ' ',  0x18, 0x00, 0x00, 0x00,
      0x30, 0x01, 0x00, 0x9d, 0x01, 0x2a, 0x08, 0x00, 0x03, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x0d, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

  // With all 14 ALPH bytes, decoding succeeds.
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    EXPECT_EQ(WebPDecode(webp, sizeof(webp), &config), VP8_STATUS_OK);
    WebPFreeDecBuffer(&config.output);
  }

  // Truncate ALPH chunk size from 14 to 13 bytes (the 14th byte becomes the
  // RIFF padding byte, so the container remains well-formed).
  webp[34] = 0x0d;
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    EXPECT_EQ(WebPDecode(webp, sizeof(webp), &config),
              VP8_STATUS_BITSTREAM_ERROR);
    WebPFreeDecBuffer(&config.output);
  }
}

TEST(AdvancedApi, RejectsIntMinStride) {
  const uint8_t pixel[4] = {10, 20, 30, 255};
  uint8_t* webp = nullptr;
  const size_t webp_size = WebPEncodeLosslessRGBA(pixel, 1, 1, 4, &webp);
  ASSERT_NE(webp, nullptr);
  ASSERT_GT(webp_size, 0u);

  const int int_min = std::numeric_limits<int>::min();
  for (int flip : {0, 1}) {
    // RGBA external buffer with INT_MIN stride must be rejected.
    {
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.options.flip = flip;
      ExternalDecBuffer ext;
      ASSERT_TRUE(
          ext.Init(/*width=*/1, /*height=*/1, MODE_RGBA, &config.output));
      config.output.u.RGBA.stride = int_min;
      EXPECT_EQ(WebPDecode(webp, webp_size, &config), VP8_STATUS_INVALID_PARAM);
    }

    // YUVA external buffer with INT_MIN stride must also be rejected.
    {
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.options.flip = flip;
      ExternalDecBuffer ext;
      ASSERT_TRUE(
          ext.Init(/*width=*/1, /*height=*/1, MODE_YUVA, &config.output));
      config.output.u.YUVA.y_stride = int_min;
      EXPECT_EQ(WebPDecode(webp, webp_size, &config), VP8_STATUS_INVALID_PARAM);
    }
  }

  WebPFree(webp);
}

TEST(AdvancedApi, FlipBufferRejectsIntMinStride) {
  const int int_min = std::numeric_limits<int>::min();
  EXPECT_EQ(WebPFlipBuffer(nullptr), VP8_STATUS_INVALID_PARAM);

  auto init_buf = [](int width, int height, WEBP_CSP_MODE mode,
                     ExternalDecBuffer* ext, WebPDecBuffer* buf) {
    if (!WebPInitDecBuffer(buf) || !ext->Init(width, height, mode, buf)) {
      return false;
    }
    buf->width = width;
    buf->height = height;
    return true;
  };

  {
    ExternalDecBuffer ext;
    WebPDecBuffer buf;
    ASSERT_TRUE(init_buf(/*width=*/2, /*height=*/1, MODE_RGBA, &ext, &buf));
    buf.u.RGBA.stride = int_min;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_INVALID_PARAM);
    EXPECT_EQ(buf.u.RGBA.stride, int_min);
    buf.u.RGBA.stride = ext.y_or_rgba_stride;
    EXPECT_TRUE(ext.DescriptorMatches(buf));
  }

  for (int WebPYUVABuffer::* stride_field :
       {&WebPYUVABuffer::y_stride, &WebPYUVABuffer::u_stride,
        &WebPYUVABuffer::v_stride, &WebPYUVABuffer::a_stride}) {
    ExternalDecBuffer ext;
    WebPDecBuffer buf;
    ASSERT_TRUE(init_buf(/*width=*/2, /*height=*/2, MODE_YUVA, &ext, &buf));
    const int orig_stride = buf.u.YUVA.*stride_field;
    buf.u.YUVA.*stride_field = int_min;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_INVALID_PARAM);
    EXPECT_EQ(buf.u.YUVA.*stride_field, int_min);
    buf.u.YUVA.*stride_field = orig_stride;
    EXPECT_TRUE(ext.DescriptorMatches(buf));
  }

  // Alpha plane is ignored for MODE_YUV.
  {
    ExternalDecBuffer ext;
    WebPDecBuffer buf;
    uint8_t a_dummy[4] = {};
    ASSERT_TRUE(init_buf(/*width=*/2, /*height=*/2, MODE_YUV, &ext, &buf));
    buf.u.YUVA.a = a_dummy;
    buf.u.YUVA.a_stride = int_min;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_OK);
    EXPECT_EQ(buf.u.YUVA.y, ext.y.data() + ext.y_or_rgba_stride);
    EXPECT_EQ(buf.u.YUVA.y_stride, -ext.y_or_rgba_stride);
    EXPECT_EQ(buf.u.YUVA.u_stride, -ext.u_stride);
    EXPECT_EQ(buf.u.YUVA.v_stride, -ext.v_stride);
    EXPECT_EQ(buf.u.YUVA.a, a_dummy);
    EXPECT_EQ(buf.u.YUVA.a_stride, int_min);
  }

  // MODE_YUVA requires a non-null alpha plane per CheckDecBuffer().
  {
    ExternalDecBuffer ext;
    WebPDecBuffer buf;
    ASSERT_TRUE(init_buf(/*width=*/2, /*height=*/2, MODE_YUVA, &ext, &buf));
    buf.u.YUVA.a = nullptr;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_INVALID_PARAM);
    EXPECT_EQ(buf.u.YUVA.a, nullptr);
    buf.u.YUVA.a = ext.a.data();
    EXPECT_TRUE(ext.DescriptorMatches(buf));
  }

  // Non-positive and INT_MAX dimensions are rejected without overflow.
  for (int bad_dim : {0, -1, std::numeric_limits<int>::max()}) {
    ExternalDecBuffer ext;
    WebPDecBuffer buf;
    ASSERT_TRUE(init_buf(/*width=*/2, /*height=*/2, MODE_YUV, &ext, &buf));
    buf.width = bad_dim;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_INVALID_PARAM);
    buf.width = 2;
    buf.height = bad_dim;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_INVALID_PARAM);
  }

  // Negative-stride pointer underflow is rejected without mutating the buffer.
  {
    WebPDecBuffer buf;
    ASSERT_TRUE(WebPInitDecBuffer(&buf));
    uint8_t* const low_ptr =
        reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(0x1000));
    buf.colorspace = MODE_RGBA;
    buf.width = 1;
    buf.height = 2;
    buf.u.RGBA.rgba = low_ptr;
    buf.u.RGBA.stride = -0x1000;
    buf.u.RGBA.size = 0x1004;
    EXPECT_EQ(WebPFlipBuffer(&buf), VP8_STATUS_INVALID_PARAM);
    EXPECT_EQ(buf.u.RGBA.rgba, low_ptr);
    EXPECT_EQ(buf.u.RGBA.stride, -0x1000);
  }
}

TEST(AdvancedApi, AllocateDecBufferReallocatesInternalBuffer) {
  WebPDecBuffer buf;
  ASSERT_TRUE(WebPInitDecBuffer(&buf));

  // Allocate a flipped YUVA buffer, then reuse directly for RGBA without
  // unflipping or freeing.
  WebPDecoderOptions options = {};
  options.flip = 1;
  buf.colorspace = MODE_YUVA;
  ASSERT_EQ(WebPAllocateDecBuffer(16, 12, &options, &buf), VP8_STATUS_OK);
  EXPECT_LT(buf.u.YUVA.y_stride, 0);
  ASSERT_NE(buf.private_memory, nullptr);

  buf.colorspace = MODE_RGBA;
  ASSERT_EQ(WebPAllocateDecBuffer(32, 24, nullptr, &buf), VP8_STATUS_OK);
  EXPECT_EQ(buf.u.RGBA.rgba, buf.private_memory);
  EXPECT_EQ(buf.u.RGBA.stride, 32 * 4);
  EXPECT_EQ(buf.u.RGBA.size, static_cast<size_t>(32 * 4 * 24));

  // On stride overflow, previous private memory is released and the descriptor
  // union is cleared rather than left pointing at freed storage.
  EXPECT_EQ(WebPAllocateDecBuffer(1 << 30, 1, nullptr, &buf),
            VP8_STATUS_INVALID_PARAM);
  EXPECT_EQ(buf.private_memory, nullptr);
  EXPECT_EQ(buf.u.RGBA.rgba, nullptr);
  EXPECT_EQ(buf.u.RGBA.stride, 0);
  EXPECT_EQ(buf.u.RGBA.size, 0u);

  // INT_MAX width/height in MODE_YUV must compute chroma dimensions without
  // signed overflow and fail cleanly with VP8_STATUS_OUT_OF_MEMORY.
  buf.colorspace = MODE_YUV;
  EXPECT_EQ(WebPAllocateDecBuffer(INT_MAX, 16, nullptr, &buf),
            VP8_STATUS_OUT_OF_MEMORY);
  EXPECT_EQ(buf.private_memory, nullptr);
  EXPECT_EQ(WebPAllocateDecBuffer(16, INT_MAX, nullptr, &buf),
            VP8_STATUS_OUT_OF_MEMORY);
  EXPECT_EQ(buf.private_memory, nullptr);

  WebPFreeDecBuffer(&buf);
}

}  // namespace
