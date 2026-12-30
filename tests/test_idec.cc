// Copyright 2011 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: somnath@google.com (Somnath Banerjee)
//
// Test incremental decoding of WebP

#include "tests/test_idec.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dec/vp8_dec.h"
#include "src/dec/webpi_dec.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/dec_buffer_utils.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

using testing::ReadTestFileToStringOrDie;

ABSL_FLAG(int32_t, num_trial, 8,
          "Number of trials to do incremental decoding by varying buffer size");
ABSL_FLAG(int32_t, min_len, 1,
          "Minimum length of the buffer to be decoded next");
ABSL_FLAG(int32_t, max_len, 8,
          "Maximum length of the buffer to be decoded next");

//-----------------------------------------------------------------------------

TEST_P(TestIDecode, TestWebPIDecode) {
  RunIDecodeTest(GetParam(), absl::GetFlag(FLAGS_num_trial),
                 absl::GetFlag(FLAGS_min_len), absl::GetFlag(FLAGS_max_len));
}

INSTANTIATE_TEST_SUITE_P(TestIDecodeInstantiation, TestIDecode,
                         ::testing::Values("examples/test.webp",
                                           "icc_xmp_ex.webp"));

TEST(IDecTest, TestIDecodeProgress) {
  static constexpr IDecProgressTestCase kCases[] = {
      {"icc_xmp_ex.webp", 3947},
  };
  RunIDecProgressTests(kCases, std::size(kCases));
}

//-----------------------------------------------------------------------------

TEST(IDecTest, TestDecodeMix) {
  for (const char* image : {"examples/test.webp", "icc_xmp_ex.webp",
                            "lossy_extreme_probabilities.webp"}) {
    RunDecodeMixTest(image);
  }
}

//-----------------------------------------------------------------------------
// Test WebPISetIOHooks

namespace {

const size_t kMemorySize = 137;
typedef struct {
  int test_counter;
  uint8_t* memory;
} TestOpaque;

int block_put(const VP8Io* io) {
  TestOpaque* const opaque = reinterpret_cast<TestOpaque*>(io->opaque);
  opaque->memory[opaque->test_counter % kMemorySize] = 1;
  opaque->test_counter++;
  return 1;
}

int block_failing_put(const VP8Io* io) {
  TestOpaque* const opaque = reinterpret_cast<TestOpaque*>(io->opaque);
  return (opaque->test_counter != 0);  // fail if test_counter is zero
}

int block_setup(VP8Io* io) {
  TestOpaque* const opaque = reinterpret_cast<TestOpaque*>(io->opaque);
  opaque->test_counter = 0x0aaaaaaa;
  opaque->memory = new uint8_t[kMemorySize];
  return 1;
}

uint8_t* const kDummyPtr =
    reinterpret_cast<uint8_t*>(reinterpret_cast<void*>(0x1234));

int block_failing_setup(VP8Io* io) {
  TestOpaque* const opaque = reinterpret_cast<TestOpaque*>(io->opaque);
  opaque->test_counter = 3;
  opaque->memory = kDummyPtr;
  return 0;  // fail
}

void block_teardown(const VP8Io* io) {
  TestOpaque* const opaque = reinterpret_cast<TestOpaque*>(io->opaque);
  CHECK_NE(opaque->test_counter, -1);
  CHECK(opaque->memory != NULL);
  opaque->test_counter = -1;
  delete[] opaque->memory;
  opaque->memory = NULL;
}

}  // namespace

TEST(IDecTest, TestCustomIOHooks) {
  std::string out;
  ReadTestFileToStringOrDie("examples/test.webp", &out);

  const int webp_size = out.size();
  const int half = webp_size / 2;
  const uint8_t* webp_data = reinterpret_cast<const uint8_t*>(out.data());

  TestOpaque opaque;
  opaque.test_counter = -2;
  opaque.memory = NULL;

  WebPDecBuffer buffer;
  CHECK(WebPInitDecBuffer(&buffer));
  buffer.colorspace = MODE_YUV;
  WebPIDecoder* idec = WebPINewDecoder(&buffer);
  ASSERT_TRUE(idec != NULL);

  EXPECT_EQ(0, WebPISetIOHooks(NULL, block_put, block_setup, block_teardown,
                               reinterpret_cast<void*>(&opaque)));
  EXPECT_EQ(1, WebPISetIOHooks(idec, NULL, NULL, NULL, NULL));
  EXPECT_EQ(1, WebPISetIOHooks(idec, block_put, NULL, NULL, NULL));
  EXPECT_EQ(1, WebPISetIOHooks(idec, block_put, block_setup, block_teardown,
                               reinterpret_cast<void*>(&opaque)));
  EXPECT_EQ(-2, opaque.test_counter);
  EXPECT_TRUE(opaque.memory == NULL);
  EXPECT_EQ(VP8_STATUS_SUSPENDED, WebPIAppend(idec, webp_data, half));
  EXPECT_LT(0x0aaaaaaa, opaque.test_counter);
  EXPECT_TRUE(opaque.memory != NULL);
  EXPECT_EQ(0, WebPISetIOHooks(idec, block_put, block_setup, block_teardown,
                               reinterpret_cast<void*>(&opaque)));
  EXPECT_EQ(VP8_STATUS_OK,
            WebPIAppend(idec, webp_data + half, webp_size - half));
  EXPECT_EQ(-1, opaque.test_counter);
  EXPECT_TRUE(opaque.memory == NULL);
  WebPIDelete(idec);
  WebPFreeDecBuffer(&buffer);
}

TEST(IDecTest, TestCustomIOFail) {
  std::string out;
  ReadTestFileToStringOrDie("examples/test.webp", &out);

  const int webp_size = out.size();
  const uint8_t* webp_data = reinterpret_cast<const uint8_t*>(out.data());

  TestOpaque opaque;
  opaque.test_counter = -2;
  opaque.memory = NULL;

  WebPDecBuffer buffer;
  CHECK(WebPInitDecBuffer(&buffer));
  buffer.colorspace = MODE_YUV;
  WebPIDecoder* idec = WebPINewDecoder(&buffer);
  ASSERT_TRUE(idec != NULL);
  EXPECT_EQ(
      1, WebPISetIOHooks(idec, block_failing_put, block_setup, block_teardown,
                         reinterpret_cast<void*>(&opaque)));
  EXPECT_EQ(-2, opaque.test_counter);
  EXPECT_TRUE(opaque.memory == NULL);
  EXPECT_EQ(VP8_STATUS_SUSPENDED, WebPIUpdate(idec, webp_data, webp_size / 2));
  opaque.test_counter = 0;  // will make the next call abort
  EXPECT_EQ(VP8_STATUS_USER_ABORT, WebPIUpdate(idec, webp_data, webp_size));
  EXPECT_EQ(-1, opaque.test_counter);
  EXPECT_TRUE(opaque.memory == NULL);
  WebPIDelete(idec);
  WebPFreeDecBuffer(&buffer);
}

TEST(IDecTest, TestCustomIOFailSetup) {
  std::string out;
  ReadTestFileToStringOrDie("examples/test.webp", &out);

  const int webp_size = out.size();
  const uint8_t* webp_data = reinterpret_cast<const uint8_t*>(out.data());

  TestOpaque opaque;
  opaque.test_counter = -2;
  opaque.memory = NULL;

  WebPDecBuffer buffer;
  CHECK(WebPInitDecBuffer(&buffer));
  buffer.colorspace = MODE_YUV;
  WebPIDecoder* idec = WebPINewDecoder(&buffer);
  ASSERT_TRUE(idec != NULL);
  EXPECT_EQ(
      1, WebPISetIOHooks(idec, block_put, block_failing_setup, block_teardown,
                         reinterpret_cast<void*>(&opaque)));
  EXPECT_EQ(-2, opaque.test_counter);
  EXPECT_TRUE(opaque.memory == NULL);
  EXPECT_EQ(VP8_STATUS_INVALID_PARAM, WebPIUpdate(idec, webp_data, webp_size));
  EXPECT_EQ(3, opaque.test_counter);
  EXPECT_EQ(opaque.memory, kDummyPtr);
  WebPIDelete(idec);
  WebPFreeDecBuffer(&buffer);
}

//-----------------------------------------------------------------------------
// Null pointers checks

TEST(IDecTest, TestNullPointers) {
  const uint32_t kDataSize = 5000;
  uint8_t data[kDataSize];

  // Generate a random image
  absl::BitGen rand_r;
  for (int i = 0; i < kDataSize; i++) {
    data[i] = absl::Uniform<int32_t>(rand_r, 0, 256);
  }

  WebPDecBuffer buffer;
  CHECK(WebPInitDecBuffer(&buffer));
  buffer.colorspace = MODE_RGB;
  WebPIDecoder* const idec = WebPINewDecoder(&buffer);
  ASSERT_TRUE(idec != NULL);
  EXPECT_EQ(WebPIAppend(NULL, data, kDataSize), VP8_STATUS_INVALID_PARAM);
  EXPECT_EQ(WebPIUpdate(NULL, data, kDataSize), VP8_STATUS_INVALID_PARAM);

  EXPECT_EQ(WebPIAppend(idec, NULL, 0), VP8_STATUS_INVALID_PARAM);
  EXPECT_EQ(WebPIUpdate(idec, NULL, 0), VP8_STATUS_INVALID_PARAM);

  EXPECT_EQ(WebPIAppend(idec, NULL, 1), VP8_STATUS_INVALID_PARAM);
  EXPECT_EQ(WebPIUpdate(idec, NULL, 50), VP8_STATUS_INVALID_PARAM);

  EXPECT_EQ(WebPIAppend(idec, data, kDataSize), VP8_STATUS_BITSTREAM_ERROR);

  WebPDecoderConfig config;
  CHECK(WebPInitDecoderConfig(&config));
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPIDecode(data, kDataSize, NULL)));
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPIDecode(data, 0, &config)));
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPIDecode(NULL, kDataSize, &config)));

  // It's ok to create WebPIDecoder with NULL output buffer.
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(WebPINewRGB(MODE_RGBA, NULL, 0, 0)));
  EXPECT_NO_FATAL_FAILURE(WebPIDelete(
      WebPINewYUVA(NULL, 0, 0, NULL, 0, 0, NULL, 0, 0, NULL, 0, 0)));
  // deprecated function. TODO(skal): remove later.
  EXPECT_NO_FATAL_FAILURE(
      WebPIDelete(WebPINewYUV(NULL, 0, 0, NULL, 0, 0, NULL, 0, 0)));

  EXPECT_NO_FATAL_FAILURE(WebPIDelete(NULL));
  WebPIDelete(idec);
  WebPFreeDecBuffer(&buffer);

  // Test bad parameter passing. Use a heap allocation to avoid
  // -fsanitize=bounds checks on a stack allocation.
  auto dummy = std::make_unique<uint8_t[]>(8);
  uint8_t* const tmp =
      dummy.get() + 7;  // Invalid address. Shouldn't be accessed.
  CHECK(WebPINewRGB(MODE_YUV, NULL, 0, 0) == NULL);
  CHECK(WebPINewRGB(MODE_YUVA, NULL, 0, 0) == NULL);
  CHECK(WebPINewRGB(MODE_RGBA, tmp, 0, 10) == NULL);
  CHECK(WebPINewRGB(MODE_RGBA, tmp, 10, 0) == NULL);

  CHECK(WebPINewYUVA(tmp, 0, 1, tmp, 1, 1, tmp, 1, 1, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 0, tmp, 1, 1, tmp, 1, 1, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 0, 1, tmp, 1, 1, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 1, 0, tmp, 1, 1, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 1, 1, tmp, 0, 1, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 1, 1, tmp, 1, 0, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 1, 1, tmp, 1, 1, tmp, 0, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 1, 1, tmp, 1, 1, tmp, 1, 0) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, NULL, 0, 0, tmp, 1, 1, tmp, 1, 1) == NULL);
  CHECK(WebPINewYUVA(tmp, 1, 1, tmp, 1, 1, NULL, 0, 0, tmp, 1, 1) == NULL);
}

//-----------------------------------------------------------------------------
// Test volatile output buffer

TEST_P(TestVolatileBuffer, TestVolatileOutput) {
  RunVolatileOutputTest(GetParam());
}

INSTANTIATE_TEST_SUITE_P(TestVolatileBufferInstantiation, TestVolatileBuffer,
                         ::testing::Values("lossy_alpha1.webp",
                                           "lossless_vec_1_0.webp",
                                           "small_31x13.webp",
                                           "very_short.webp",
                                           "vp80-04-partitions-1404.webp"));

//-----------------------------------------------------------------------------
// Make sure there is no memleak on partial decode.

TEST(VP8, TestPartialDecode) {
  // See this bug for context: crbug.com/293043
  TestPartialDecode("examples/test.webp");
  TestPartialDecode("lossy_alpha1.webp");
  TestPartialDecode("lossless_vec_2_0.webp");
}

class TestSlowOutput : public ::testing::TestWithParam<std::string> {};

TEST_P(TestSlowOutput, TestSlowOutputDecode) {
  std::string webp;
  ReadTestFileToStringOrDie(GetParam(), &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  static const WEBP_CSP_MODE kModes[] = {
      MODE_RGBA, MODE_BGR,  MODE_RGBA_4444, MODE_RGB_565,
      MODE_rgbA, MODE_bgrA, MODE_Argb,      MODE_rgbA_4444};

  for (auto mode : kModes) {
    WebPDecoderConfig config;
    CHECK(WebPInitDecoderConfig(&config));
    config.output.colorspace = mode;
    EXPECT_TRUE(WebPValidateDecoderConfig(&config));
    EXPECT_EQ(WebPDecode(data, webp.size(), &config), VP8_STATUS_OK);

    WebPDecBuffer ref;
    WebPGrabDecBuffer(&config.output, &ref);

    // Emulate a 'slow' external buffer.
    WebPDecBuffer slow_buf;
    CHECK(WebPInitDecBuffer(&slow_buf));
    slow_buf.colorspace = mode;
    EXPECT_EQ(WebPAllocateDecBuffer(ref.width, ref.height, nullptr, &slow_buf),
              VP8_STATUS_OK);

    for (int api = 0; api <= 2; ++api) {
      WebPCopyDecBuffer(&slow_buf, &config.output);
      config.output.is_external_memory = 2;
      WebPIDecoder* idec;
      if (api == 0) {
        idec = WebPINewDecoder(&slow_buf);
      } else if (api == 1) {
        idec = WebPIDecode(data, webp.size(), &config);
      } else {
        idec = WebPIDecode(nullptr, 0, &config);
      }
      ASSERT_TRUE(idec != nullptr);
      for (int percent = 10; percent <= 100; percent += 10) {
        const size_t partial_size = percent * webp.size() / 100;
        VP8StatusCode st = WebPIUpdate(idec, data, partial_size);
        ASSERT_EQ(percent >= 100 ? VP8_STATUS_OK : VP8_STATUS_SUSPENDED, st)
            << "Decode status " << st << " position " << partial_size
            << " percent " << percent;
        int last_y = 0x1234567;
        int w, h, stride;
        if (WebPIsRGBMode(mode)) {
          uint8_t* const ptr = WebPIDecGetRGB(idec, &last_y, &w, &h, &stride);
          if (ptr == nullptr) {
            CHECK_EQ(last_y, 0x1234567);
          } else {
            if (st == VP8_STATUS_SUSPENDED) {
              CHECK_LE(last_y, ref.height);
            } else {
              CHECK_EQ(last_y, ref.height);
              CHECK_EQ(ptr, slow_buf.u.RGBA.rgba);
              CHECK_EQ(w, ref.width);
              CHECK_EQ(h, ref.height);
              CHECK_EQ(stride, slow_buf.u.RGBA.stride);
              CHECK(CompareDecBuffers(slow_buf, ref));
            }
            CHECK_EQ(ptr, slow_buf.u.RGBA.rgba);
          }
        }
      }
      WebPIDelete(idec);
    }
    // Try non-incremental decoding too, with external_memory = 2.
    WebPCopyDecBuffer(&slow_buf, &config.output);
    config.output.is_external_memory = 2;
    CHECK_EQ(WebPDecode(data, webp.size(), &config), VP8_STATUS_OK);
    if (WebPIsRGBMode(mode)) {
      CHECK(CompareDecBuffers(slow_buf, ref));
    }
    WebPFreeDecBuffer(&config.output);
    WebPFreeDecBuffer(&ref);
    WebPFreeDecBuffer(&slow_buf);
  }
}

INSTANTIATE_TEST_SUITE_P(TestSlowOutputInstantiation, TestSlowOutput,
                         ::testing::Values("lossless_vec_1_0.webp",
                                           "lossless_vec_2_0.webp",
                                           "lossy_alpha1.webp",
                                           "examples/test.webp",
                                           "icc_xmp_ex.webp"));

TEST(IDecTest, GetRGBReturnsNullInErrorState) {
  const uint8_t bad_webp[] = {'R', 'I', 'F', 'F', 12,  0,   0,   0,
                              'W', 'E', 'B', 'P', 'V', 'P', '8', 'L',
                              4,   0,   0,   0,   0,   0,   0,   0};
  WebPIDecoder* const idec = WebPINewRGB(MODE_RGBA, NULL, 0, 0);
  ASSERT_NE(idec, nullptr);
  EXPECT_EQ(VP8_STATUS_BITSTREAM_ERROR,
            WebPIUpdate(idec, bad_webp, sizeof(bad_webp)));
  int last_y = -1, width = -1, height = -1, stride = -1;
  EXPECT_EQ(nullptr, WebPIDecGetRGB(idec, &last_y, &width, &height, &stride));
  EXPECT_EQ(nullptr, WebPIDecodedArea(idec, NULL, NULL, NULL, NULL));
  WebPIDelete(idec);
}

TEST(IDecTest, TruncatedNonLastPartitionReturnsBitstreamError) {
  std::string webp;
  ReadTestFileToStringOrDie("vp80-04-partitions-1404.webp", &webp);
  ASSERT_GT(webp.size(), 33u);

  uint8_t* const data = reinterpret_cast<uint8_t*>(webp.data());
  // Frame tag starts at byte 20 (after 12-byte RIFF header and 8-byte VP8 chunk
  // header); partition #0 starts at byte 30 (after 10-byte VP8 frame header).
  const uint32_t bits = data[20] | (data[21] << 8) | (data[22] << 16);
  const uint32_t part0_length = bits >> 5;
  const size_t part_size_offset = 30 + part0_length;
  ASSERT_LE(part_size_offset + 3, webp.size());
  // Set the 24-bit size of the first token partition (non-last partition) to 0
  // so VP8DecodeMB hits EOF on partition 0 during DecodeRemaining.
  data[part_size_offset + 0] = 0;
  data[part_size_offset + 1] = 0;
  data[part_size_offset + 2] = 0;

  WebPIDecoder* const idec = WebPINewRGB(MODE_RGBA, NULL, 0, 0);
  ASSERT_NE(idec, nullptr);
  EXPECT_EQ(VP8_STATUS_BITSTREAM_ERROR, WebPIUpdate(idec, data, webp.size()));
  WebPIDelete(idec);
}

TEST(IDecTest, Buganizer574243267) {
  static constexpr uint8_t kData[81] = {
      0x10, 0x02, 0x00, 0x9d, 0x01, 0x2a, 0x00, 0x81, 0x0e, 0x80, 0x30, 0xff,
      0x41, 0x20, 0x00, 0x00, 0xa6, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0xff, 0x02, 0xff, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0xf4, 0x09, 0xea, 0x00, 0x00, 0x00, 0x00,
      0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x6b, 0x2a, 0x25, 0x20, 0x45,
  };
  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  config.output.colorspace = MODE_RGB;
  config.options.use_scaling = 1;
  config.options.scaled_width = 1;
  config.options.scaled_height = 1;

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);
  const uint8_t* ptr = kData;
  size_t step = 2;
  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  while (status == VP8_STATUS_SUSPENDED && ptr < kData + sizeof(kData)) {
    const size_t n = std::min<size_t>(step, kData + sizeof(kData) - ptr);
    status = WebPIAppend(idec, ptr, n);
    ptr += n;
    step *= 2;
  }
  WebPIDelete(idec);
  EXPECT_EQ(status, VP8_STATUS_BITSTREAM_ERROR);

  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ref_config.options = config.options;
  ref_config.output.colorspace = config.output.colorspace;
  EXPECT_EQ(WebPDecode(kData, sizeof(kData), &ref_config),
            VP8_STATUS_BITSTREAM_ERROR);
  WebPFreeDecBuffer(&config.output);
  WebPFreeDecBuffer(&ref_config.output);
}

TEST(IDecTest, Buganizer579214225) {
  // 1. Headerless raw VP8L (112 bytes, 7x41) and RIFF-wrapped equivalent.
  static constexpr uint8_t kRawVp8l[112] = {
      0x2f, 0x06, 0x00, 0x0a, 0x00, 0xff, 0x30, 0xff, 0xff, 0x5b, 0xef, 0x49,
      0x46, 0x46, 0xfc, 0xff, 0xff, 0x00, 0x00, 0x01, 0x2f, 0xb9, 0x46, 0x3e,
      0x3e, 0x3e, 0x3e, 0x5a, 0x49, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0x11, 0x46, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x49, 0x46, 0x01, 0x2f, 0x06,
      0x10, 0x00, 0x00, 0xff, 0x32, 0xff, 0xff, 0xff, 0xff, 0x49, 0x46, 0x46,
      0xbc, 0x27, 0xff, 0x00, 0x00, 0x46, 0xff, 0x00, 0x00, 0x00, 0xf7, 0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0x04, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0x40, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfd, 0xff, 0xe1, 0x50,
      0x41, 0x4c, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0x00, 0x00,
  };
  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ASSERT_EQ(WebPDecode(kRawVp8l, sizeof(kRawVp8l), &ref_config), VP8_STATUS_OK);

  // Chunked WebPIAppend(48, 64), 1-byte WebPIAppend, and WebPIUpdate must
  // suspend on incomplete prefixes and decode to the exact same output.
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    EXPECT_EQ(WebPIAppend(idec, kRawVp8l, 48), VP8_STATUS_SUSPENDED);
    EXPECT_EQ(WebPIAppend(idec, kRawVp8l + 48, sizeof(kRawVp8l) - 48),
              VP8_STATUS_OK);
    EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }
  for (bool use_update : {false, true}) {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    VP8StatusCode status = VP8_STATUS_SUSPENDED;
    for (size_t i = 0; i < sizeof(kRawVp8l); ++i) {
      status = use_update ? WebPIUpdate(idec, kRawVp8l, i + 1)
                          : WebPIAppend(idec, kRawVp8l + i, 1);
      if (i + 1 < sizeof(kRawVp8l)) {
        ASSERT_TRUE(status == VP8_STATUS_SUSPENDED || status == VP8_STATUS_OK)
            << "i=" << i << " use_update=" << use_update;
      }
      if (status != VP8_STATUS_SUSPENDED) break;
    }
    EXPECT_EQ(status, VP8_STATUS_OK);
    EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }
  WebPFreeDecBuffer(&ref_config.output);

  // 2. "VP8L" chunk whose declared size (39) is smaller than its bitstream
  // (112) must fail in both one-shot and incremental decoding, while suspending
  // before 39 payload bytes arrive.
  std::vector<uint8_t> short_chunk = {'V', 'P', '8', 'L', 39, 0, 0, 0};
  short_chunk.insert(short_chunk.end(), std::begin(kRawVp8l),
                     std::end(kRawVp8l));
  {
    WebPDecoderConfig one_shot;
    ASSERT_TRUE(WebPInitDecoderConfig(&one_shot));
    EXPECT_EQ(WebPDecode(short_chunk.data(), short_chunk.size(), &one_shot),
              VP8_STATUS_BITSTREAM_ERROR);
    WebPFreeDecBuffer(&one_shot.output);
  }
  for (bool use_update : {false, true}) {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    const size_t kSteps[] = {26, 19, 1, 2};
    size_t pos = 0;
    for (size_t step : kSteps) {
      const VP8StatusCode s =
          use_update ? WebPIUpdate(idec, short_chunk.data(), pos + step)
                     : WebPIAppend(idec, short_chunk.data() + pos, step);
      pos += step;
      if (pos < 8 + 39) {
        EXPECT_EQ(s, VP8_STATUS_SUSPENDED) << "pos=" << pos;
      } else {
        EXPECT_EQ(s, VP8_STATUS_BITSTREAM_ERROR) << "pos=" << pos;
      }
    }
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }
}

// Partition #0 is 7 bytes here, so VP8GetHeaders() prefetches all of its
// remaining intra-mode bits into dec->br.value (leaving br->buf == br->buf_end,
// i.e. part_size == 0 in CopyParts0Data()).
TEST(IDecTest, IncrementalPrefetchedPartition0) {
  static constexpr uint8_t kWebP[] = {
      'R',  'I',  'F',  'F',  0x22, 0x00, 0x00, 0x00, 'W',  'E', 'B',  //
      'P',  'V',  'P',  '8',  ' ',  0x16, 0x00, 0x00, 0x00,            //
      0xf0, 0x00, 0x00,                          // keyframe, part0_len=7
      0x9d, 0x01, 0x2a, 0x01, 0x00, 0x01, 0x00,  // 1x1 dimensions
      0x00, 0x00, 0x00, 0x00, 0x00, 0x0d, 0xc0,  // 7-byte partition #0
      0x00, 0x00, 0x00, 0x00, 0x00,              // token partition
  };

  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ASSERT_EQ(WebPDecode(kWebP, sizeof(kWebP), &ref_config), VP8_STATUS_OK);

  for (bool use_update : {false, true}) {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    VP8StatusCode status = VP8_STATUS_SUSPENDED;
    for (size_t i = 0; i < sizeof(kWebP) && status == VP8_STATUS_SUSPENDED;
         ++i) {
      status = use_update ? WebPIUpdate(idec, kWebP, i + 1)
                          : WebPIAppend(idec, kWebP + i, 1);
    }
    EXPECT_EQ(status, VP8_STATUS_OK);
    if (status == VP8_STATUS_OK) {
      EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
    }
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }
  WebPFreeDecBuffer(&ref_config.output);
}

// When a backward reference jumps across next_sync_row (row 8) to row 15,
// SaveState() runs at row 15 and sets next_sync_row = 23. Once row 15 finishes,
// ProcessRows(dec, 16, 1) advances dec->last_row to 16, leaving
// dec->saved_last_pixel (15 * width) < dec->last_row * width (16 * width) while
// row (16) < next_sync_row (23). Incremental decoding must checkpoint at row 16
// before suspending so RestoreState() never rewinds dec->last_pixel behind
// dec->last_row * width.
TEST(IDecTest, LosslessIncrementalBackwardRefCrossesSyncRow) {
  constexpr int kWidth = 16;
  constexpr int kHeight = 32;
  std::vector<uint8_t> rgba(kWidth * kHeight * 4);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const size_t i = 4u * (y * kWidth + x);
      if (y >= 6 && y <= 14) {
        // Rows 6..14 are identical so a single backward reference jumps from
        // row 6 across row 8 (next_sync_row) to row 15.
        rgba[i + 0] = 0x11;
        rgba[i + 1] = 0x22;
        rgba[i + 2] = 0x33;
        rgba[i + 3] = 0xff;
      } else {
        const uint32_t v = (y * 131u + x * 17u) ^ (y * x * 29u);
        rgba[i + 0] = static_cast<uint8_t>(v & 0xff);
        rgba[i + 1] = static_cast<uint8_t>((v >> 3) ^ (x * 43));
        rgba[i + 2] = static_cast<uint8_t>((v >> 6) ^ (y * 59));
        rgba[i + 3] = 0xff;
      }
    }
  }

  uint8_t* encoded = nullptr;
  const size_t encoded_size = WebPEncodeLosslessRGBA(
      rgba.data(), kWidth, kHeight, kWidth * 4, &encoded);
  ASSERT_NE(encoded, nullptr);
  ASSERT_GT(encoded_size, 0u);

  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ref_config.output.colorspace = MODE_RGBA;
  ASSERT_EQ(WebPDecode(encoded, encoded_size, &ref_config), VP8_STATUS_OK);

  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  config.output.colorspace = MODE_RGBA;
  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);
  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  for (size_t i = 0; i < encoded_size && status == VP8_STATUS_SUSPENDED; ++i) {
    status = WebPIAppend(idec, encoded + i, 1);
  }
  ASSERT_EQ(status, VP8_STATUS_OK);
  EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));

  WebPIDelete(idec);
  WebPFreeDecBuffer(&config.output);
  WebPFreeDecBuffer(&ref_config.output);
  WebPFree(encoded);
}

// When VP8ProcessRow() fails due to a corrupt ALPH chunk (rather than an
// io->put() callback aborting), incremental decoding must propagate dec->status
// (VP8_STATUS_BITSTREAM_ERROR) instead of reporting VP8_STATUS_USER_ABORT.
TEST(IDecTest, IncrementalCorruptAlphaPropagatesStatus) {
  constexpr int kWidth = 32;
  constexpr int kHeight = 32;
  std::vector<uint8_t> rgba(kWidth * kHeight * 4, 128);
  uint8_t* encoded = nullptr;
  const size_t encoded_size =
      WebPEncodeRGBA(rgba.data(), kWidth, kHeight, kWidth * 4, 75.f, &encoded);
  ASSERT_NE(encoded, nullptr);
  ASSERT_GT(encoded_size, 38u);

  std::vector<uint8_t> corrupted(encoded, encoded + encoded_size);
  WebPFree(encoded);

  // Locate the ALPH chunk payload and set an invalid compression method (3).
  size_t pos = 12;
  bool found_alph = false;
  while (pos + 8 <= corrupted.size()) {
    const uint32_t chunk_size = corrupted[pos + 4] |
                                (uint32_t{corrupted[pos + 5]} << 8) |
                                (uint32_t{corrupted[pos + 6]} << 16) |
                                (uint32_t{corrupted[pos + 7]} << 24);
    if (std::memcmp(&corrupted[pos], "ALPH", 4) == 0 &&
        pos + 8 < corrupted.size()) {
      corrupted[pos + 8] |= 0x03;
      found_alph = true;
      break;
    }
    pos += 8 + chunk_size + (chunk_size & 1);
  }
  ASSERT_TRUE(found_alph);

  for (int use_threads : {0, 1}) {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.output.colorspace = MODE_RGBA;
    config.options.use_threads = use_threads;

    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    VP8StatusCode status = VP8_STATUS_SUSPENDED;
    size_t offset = 0;
    while (offset < corrupted.size() && status == VP8_STATUS_SUSPENDED) {
      const size_t chunk = std::min<size_t>(64, corrupted.size() - offset);
      status = WebPIAppend(idec, corrupted.data() + offset, chunk);
      offset += chunk;
    }
    EXPECT_EQ(status, VP8_STATUS_BITSTREAM_ERROR);
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }
}

// Verifies that ReadHuffmanCodeLengths() checks VP8LIsEndOfStream(br) and
// synchronizes br->eos after advancing br->bit_pos via VP8LSetBitPos().
TEST(IDecTest, LosslessReadHuffmanCodeLengthsEos) {
  // 1. Invalid 1x1 VP8L with 4 simple 1-symbol pixel trees and a 3-symbol
  // normal DIST tree whose final 1-bit code-length symbol sits at payload byte
  // 14 bit 0 (incomplete Huffman tree in the full stream, previously accepted
  // incrementally via wrapped bit 0 when truncated to a 14-byte prefix).
  static constexpr uint8_t kInvalidWebp[] = {
      'R',  'I',  'F',  'F',  0x1c, 0x00, 0x00, 0x00, 'W',  'E',  'B',  'P',
      'V',  'P',  '8',  'L',  0x0f, 0x00, 0x00, 0x00, 0x2f, 0x00, 0x00, 0x00,
      0x00, 0x28, 0x40, 0x01, 0x0a, 0x50, 0x00, 0x00, 0x24, 0xd1, 0x01, 0x00,
  };
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    EXPECT_EQ(WebPDecode(kInvalidWebp, sizeof(kInvalidWebp), &config),
              VP8_STATUS_BITSTREAM_ERROR);
    WebPFreeDecBuffer(&config.output);
  }
  for (bool use_update : {false, true}) {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    constexpr size_t kPrefixSize = 34;
    EXPECT_EQ(use_update ? WebPIUpdate(idec, kInvalidWebp, kPrefixSize)
                         : WebPIAppend(idec, kInvalidWebp, kPrefixSize),
              VP8_STATUS_SUSPENDED);
    EXPECT_EQ(use_update ? WebPIUpdate(idec, kInvalidWebp, sizeof(kInvalidWebp))
                         : WebPIAppend(idec, kInvalidWebp + kPrefixSize,
                                       sizeof(kInvalidWebp) - kPrefixSize),
              VP8_STATUS_BITSTREAM_ERROR);
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }

  // 2. Valid 1x1 VP8L whose DIST tree's final 2-bit code-length symbol sits at
  // payload byte 14 bits 0..1, followed by GREEN pixel bit 2.
  static constexpr uint8_t kValidWebp[] = {
      'R',  'I',  'F',  'F',  0x1c, 0x00, 0x00, 0x00, 'W',  'E',  'B',  'P',
      'V',  'P',  '8',  'L',  0x0f, 0x00, 0x00, 0x00, 0x2f, 0x00, 0x00, 0x00,
      0x00, 0x38, 0xc0, 0x7f, 0x01, 0x22, 0x04, 0x10, 0x69, 0x22, 0x05, 0x00,
  };
  {
    WebPDecoderConfig ref_config;
    ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
    ASSERT_EQ(WebPDecode(kValidWebp, sizeof(kValidWebp), &ref_config),
              VP8_STATUS_OK);
    for (bool use_update : {false, true}) {
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);
      constexpr size_t kPrefixSize = 34;
      EXPECT_EQ(use_update ? WebPIUpdate(idec, kValidWebp, kPrefixSize)
                           : WebPIAppend(idec, kValidWebp, kPrefixSize),
                VP8_STATUS_SUSPENDED);
      EXPECT_EQ(use_update ? WebPIUpdate(idec, kValidWebp, sizeof(kValidWebp))
                           : WebPIAppend(idec, kValidWebp + kPrefixSize,
                                         sizeof(kValidWebp) - kPrefixSize),
                VP8_STATUS_OK);
      EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
      WebPIDelete(idec);
      WebPFreeDecBuffer(&config.output);
    }
    WebPFreeDecBuffer(&ref_config.output);
  }

  // 3. Valid exact-EOF 1-symbol code-length tree (p->bits == 0) consumes 0 bits
  // in ReadHuffmanCodeLengths() and must still succeed.
  static constexpr uint8_t kExactEofZeroBitClWebp[] = {
      'R',  'I',  'F',  'F',  0x1a, 0x00, 0x00, 0x00, 'W',  'E',  'B',  'P',
      'V',  'P',  '8',  'L',  0x0e, 0x00, 0x00, 0x00, 0x2f, 0x00, 0x00, 0x00,
      0x00, 0x28, 0x40, 0x01, 0x0a, 0x50, 0x00, 0x00, 0x20, 0x03,
  };
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    EXPECT_EQ(WebPDecode(kExactEofZeroBitClWebp, sizeof(kExactEofZeroBitClWebp),
                         &config),
              VP8_STATUS_OK);
    WebPFreeDecBuffer(&config.output);
  }
}

TEST(AdvancedApi, IncrementalExternalYUVABufferReplacementWithScaling) {
  constexpr int kWidth = 256;
  constexpr int kHeight = 256;
  constexpr int kOutWidth = 128;
  constexpr int kOutHeight = 128;

  // Build a deterministic RGBA image with non-trivial alpha.
  std::vector<uint8_t> rgba(kWidth * kHeight * 4);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const size_t i = 4u * (y * kWidth + x);
      rgba[i + 0] = static_cast<uint8_t>(x * 13 + y * 7 + (x ^ y));
      rgba[i + 1] = static_cast<uint8_t>(x * 3 + y * 17);
      rgba[i + 2] = static_cast<uint8_t>((x ^ (y * 5)) + x * 11);
      rgba[i + 3] = static_cast<uint8_t>(x * 5 + y * 9);
    }
  }

  uint8_t* encoded = nullptr;
  const size_t encoded_size =
      WebPEncodeRGBA(rgba.data(), kWidth, kHeight, kWidth * 4, 75.f, &encoded);
  ASSERT_NE(encoded, nullptr);
  ASSERT_GT(encoded_size, 0u);

  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  ASSERT_EQ(WebPGetFeatures(encoded, encoded_size, &config.input),
            VP8_STATUS_OK);

  config.options.use_scaling = 1;
  config.options.scaled_width = kOutWidth;
  config.options.scaled_height = kOutHeight;

  // A uses tight strides.
  ExternalDecBuffer buf_a;
  ASSERT_TRUE(buf_a.Init(kOutWidth, kOutHeight, MODE_YUVA));
  std::fill(buf_a.y.begin(), buf_a.y.end(), 0x11);
  std::fill(buf_a.u.begin(), buf_a.u.end(), 0x22);
  std::fill(buf_a.v.begin(), buf_a.v.end(), 0x33);
  std::fill(buf_a.a.begin(), buf_a.a.end(), 0x44);

  // B deliberately uses different, padded strides. Pointer and stride changes
  // are both permitted for external buffers between incremental decode calls.
  ExternalDecBuffer buf_b;
  ASSERT_TRUE(
      buf_b.Init(kOutWidth, kOutHeight, MODE_YUVA, /*out=*/nullptr,
                 /*external_memory_mode=*/1,
                 StridePadding{/*y_or_rgba=*/7, /*u=*/5, /*v=*/9, /*a=*/11}));
  std::fill(buf_b.y.begin(), buf_b.y.end(), 0xa1);
  std::fill(buf_b.u.begin(), buf_b.u.end(), 0xa2);
  std::fill(buf_b.v.begin(), buf_b.v.end(), 0xa3);
  std::fill(buf_b.a.begin(), buf_b.a.end(), 0xa4);

  buf_a.Bind(&config.output);
  ASSERT_TRUE(WebPValidateDecoderConfig(&config));

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);

  bool switched = false;
  size_t offset = 0;
  VP8StatusCode status = VP8_STATUS_SUSPENDED;

  std::vector<uint8_t> ay_at_switch;
  std::vector<uint8_t> au_at_switch;
  std::vector<uint8_t> av_at_switch;
  std::vector<uint8_t> aa_at_switch;

  while (offset < encoded_size && status == VP8_STATUS_SUSPENDED) {
    const size_t chunk = std::min<size_t>(64, encoded_size - offset);

    status = WebPIAppend(idec, encoded + offset, chunk);
    offset += chunk;

    ASSERT_TRUE(status == VP8_STATUS_OK || status == VP8_STATUS_SUSPENDED);

    if (!switched && status == VP8_STATUS_SUSPENDED) {
      int last_y = -1;
      int width = 0, height = 0;
      int y_stride = 0, uv_stride = 0, a_stride = 0;
      uint8_t *u = nullptr, *v = nullptr, *a = nullptr;

      uint8_t* const y =
          WebPIDecGetYUVA(idec, &last_y, &u, &v, &a, &width, &height, &y_stride,
                          &uv_stride, &a_stride);

      // Wait until rescaled output has actually started, so the rescalers
      // already contain their initially configured destinations.
      if (y != nullptr && last_y > 0) {
        ay_at_switch = buf_a.y;
        au_at_switch = buf_a.u;
        av_at_switch = buf_a.v;
        aa_at_switch = buf_a.a;

        buf_b.Bind(&config.output);
        switched = true;
      }
    }
  }

  EXPECT_TRUE(switched);
  EXPECT_EQ(status, VP8_STATUS_OK);

  if (switched) {
    // Once config.output points at B, no later decoder output may be written
    // through the stale destinations originally captured from A.
    EXPECT_EQ(buf_a.y, ay_at_switch);
    EXPECT_EQ(buf_a.u, au_at_switch);
    EXPECT_EQ(buf_a.v, av_at_switch);
    EXPECT_EQ(buf_a.a, aa_at_switch);

    // Confirm that decoding actually continued into the replacement buffer.
    EXPECT_TRUE(std::any_of(buf_b.y.begin(), buf_b.y.end(),
                            [](uint8_t v) { return v != 0xa1; }));
    EXPECT_TRUE(std::any_of(buf_b.a.begin(), buf_b.a.end(),
                            [](uint8_t v) { return v != 0xa4; }));
  }

  WebPIDelete(idec);
  WebPFree(encoded);
}

// Incremental lossy decoding must stop at the last macroblock row needed by
// the crop window, like WebPDecode() does. It used to decode (and loop-filter)
// all the rows below it, reading never-written filter cache rows.
TEST(AdvancedApi, IncrementalCropStopsAtCropBottom) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 256;
  constexpr int kCropHeight = 8;  // Only the first macroblock row is needed.

  std::vector<uint8_t> rgb(kWidth * kHeight * 3);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const size_t i = 3u * (y * kWidth + x);
      rgb[i + 0] = static_cast<uint8_t>(x * 13 + y * 7 + (x ^ y));
      rgb[i + 1] = static_cast<uint8_t>(x * 3 + y * 17);
      rgb[i + 2] = static_cast<uint8_t>((x ^ (y * 5)) + x * 11);
    }
  }
  uint8_t* encoded = nullptr;
  const size_t encoded_size =
      WebPEncodeRGB(rgb.data(), kWidth, kHeight, kWidth * 3, 75.f, &encoded);
  ASSERT_NE(encoded, nullptr);
  ASSERT_GT(encoded_size, 0u);

  WebPDecoderConfig ref_config, config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ref_config.output.colorspace = MODE_RGBA;
  ref_config.options.use_cropping = 1;
  ref_config.options.crop_left = 0;
  ref_config.options.crop_top = 0;
  ref_config.options.crop_width = kWidth;
  ref_config.options.crop_height = kCropHeight;
  config = ref_config;
  ASSERT_EQ(WebPDecode(encoded, encoded_size, &ref_config), VP8_STATUS_OK);

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);
  size_t offset = 0;
  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  while (offset < encoded_size && status == VP8_STATUS_SUSPENDED) {
    const size_t chunk = std::min<size_t>(64, encoded_size - offset);
    status = WebPIAppend(idec, encoded + offset, chunk);
    offset += chunk;
  }
  ASSERT_EQ(status, VP8_STATUS_OK);
  // The rows below the crop window come last in the bitstream and must not be
  // waited for.
  EXPECT_LT(offset, encoded_size / 2);

  ASSERT_EQ(config.output.width, kWidth);
  ASSERT_EQ(config.output.height, kCropHeight);
  EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));

  WebPIDelete(idec);
  WebPFreeDecBuffer(&config.output);
  WebPFreeDecBuffer(&ref_config.output);
  WebPFree(encoded);
}

TEST(AdvancedApi, Buganizer498966235) {
  const std::string blob(
      "RIFF\014|"
      "\000\000WEBPVP8X\n\000\000\000\020\000\000D\002\000\000\017\000\000A"
      "LPH5\000\000\000\004\327\000\000\000\000\000\000c8\345S\000\243\000"
      "\253c\311\000\027\000\000\000\200\000\000\000\000\240\"AE\001\000"
      "\000\0008<"
      "ALP\010\000s\002\000\000\000\000\000\000\000\000\000ALPH\000\000\000"
      "\000VP8 "
      "(\000\000\000\224\001\000\235\001*\003\000\020\000\003,\000~"
      "\342\000\000se\002ionR\265Vq\302M}\"webp\"r\010\003\000\020#"
      "\366\356\002\323\220\000 "
      "\212N@\000\026\327A\367\266\201\201\"IFF@\"RIFF\"&\226!"
      "VP\n8Rg\000\0001\"\335\"I\"XEBP\"\002\002\"\367\\x0\203\203\203\341"
      "\341l,\203\\sectiqncJUN=\"sectistre\\x9D\\x01\\x2A\"JUKQ\"",
      257);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(blob.data());
  const size_t size = blob.size();
  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  if (WebPGetFeatures(data, size, &config.input) != VP8_STATUS_OK) return;

  uint8_t value = 0;
  size_t incr = size / 128;
  if (!incr) incr = 1;
  for (size_t i = 0; i < size; i += incr) value += data[i];
  const float factor = 68 / 255.f;

  config.options = {
      0, 0, 1, 5, 10, 5, 9, 0, 1, 3, 0, 72, 0, 83, {0, 0, 0, 0, 0}};
  if (config.options.use_cropping) {
    config.options.crop_width =
        std::max(1, static_cast<int>(config.input.width * (1 - factor)));
    config.options.crop_height =
        std::max(1, static_cast<int>(config.input.height * (1 - factor)));
    config.options.crop_left =
        5 % (config.input.width - config.options.crop_width + 1);
    config.options.crop_top =
        10 % (config.input.height - config.options.crop_height + 1);
  }
  config.output.colorspace = static_cast<WEBP_CSP_MODE>(3);

  for (int i = 0; i < 2; ++i) {
    if (i == 1) {
      constexpr size_t kDataOffset = 50;
      if (kDataOffset + sizeof(config.options) >= size) break;
      std::memcpy(&config.options, data + kDataOffset, sizeof(config.options));
    }
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    const uint8_t* new_data = data;
    size_t new_size = value + 1;
    VP8StatusCode status;
    while (true) {
      if (new_data + new_size > data + size) {
        new_size = data + size - new_data;
      }
      status = WebPIAppend(idec, new_data, new_size);
      if (status != VP8_STATUS_SUSPENDED || new_size == 0) break;
      new_data += new_size;
      new_size *= 2;
    }
    WebPIDelete(idec);
    EXPECT_NE(status, VP8_STATUS_NOT_ENOUGH_DATA);
    EXPECT_NE(status, VP8_STATUS_USER_ABORT);
    WebPFreeDecBuffer(&config.output);
  }
}

TEST(AdvancedApi, RawAndTruncatedChunkIncrementalConsistency) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 64;
  std::vector<uint8_t> rgb(kWidth * kHeight * 3);
  for (size_t i = 0; i < rgb.size(); ++i) {
    rgb[i] = static_cast<uint8_t>(i * 37 + (i >> 3) * 13);
  }

  for (bool lossless : {false, true}) {
    uint8_t* encoded = nullptr;
    const size_t encoded_size =
        lossless ? WebPEncodeLosslessRGB(rgb.data(), kWidth, kHeight,
                                         kWidth * 3, &encoded)
                 : WebPEncodeRGB(rgb.data(), kWidth, kHeight, kWidth * 3, 75.f,
                                 &encoded);
    ASSERT_NE(encoded, nullptr);
    ASSERT_GT(encoded_size, 40u);
    const uint32_t payload_size = encoded[16] | (uint32_t{encoded[17]} << 8) |
                                  (uint32_t{encoded[18]} << 16) |
                                  (uint32_t{encoded[19]} << 24);
    ASSERT_LE(20u + payload_size, encoded_size);
    ASSERT_GT(payload_size, 24u);

    // 1. Headerless raw VP8/VP8L bitstream must decode identically via
    // one-shot WebPDecode(), chunked WebPIAppend(), and WebPIUpdate().
    const uint8_t* const raw_data = encoded + 20;
    WebPDecoderConfig ref_config;
    ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
    ASSERT_EQ(WebPDecode(raw_data, payload_size, &ref_config), VP8_STATUS_OK);

    for (bool use_update : {false, true}) {
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);
      VP8StatusCode status = VP8_STATUS_SUSPENDED;
      for (size_t pos = 0; pos < payload_size && status == VP8_STATUS_SUSPENDED;
           pos += 13) {
        const size_t chunk = std::min<size_t>(13, payload_size - pos);
        status = use_update ? WebPIUpdate(idec, raw_data, pos + chunk)
                            : WebPIAppend(idec, raw_data + pos, chunk);
      }
      EXPECT_EQ(status, VP8_STATUS_OK);
      EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
      WebPIDelete(idec);
      WebPFreeDecBuffer(&config.output);
    }
    WebPFreeDecBuffer(&ref_config.output);

    // 2. A "VP8 "/"VP8L" chunk whose declared size is smaller than its
    // bitstream must fail in both one-shot and incremental decoding.
    std::vector<uint8_t> bad_chunk(encoded + 12, encoded + encoded_size);
    const uint32_t part0_size = ((raw_data[0] | (uint32_t{raw_data[1]} << 8) |
                                  (uint32_t{raw_data[2]} << 16)) >>
                                 5) +
                                10u;
    const uint32_t short_size = lossless ? 16u : (part0_size + 4u);
    ASSERT_LT(short_size + 16u, payload_size);
    bad_chunk[4] = static_cast<uint8_t>(short_size & 0xff);
    bad_chunk[5] = static_cast<uint8_t>((short_size >> 8) & 0xff);
    bad_chunk[6] = static_cast<uint8_t>((short_size >> 16) & 0xff);
    bad_chunk[7] = static_cast<uint8_t>((short_size >> 24) & 0xff);

    WebPDecoderConfig one_shot_config;
    ASSERT_TRUE(WebPInitDecoderConfig(&one_shot_config));
    EXPECT_NE(WebPDecode(bad_chunk.data(), bad_chunk.size(), &one_shot_config),
              VP8_STATUS_OK);
    WebPFreeDecBuffer(&one_shot_config.output);

    for (bool use_update : {false, true}) {
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);
      // Incomplete prefix (< 8 + short_size) must suspend, not error.
      const size_t prefix = 8 + short_size - 1;
      EXPECT_EQ(use_update ? WebPIUpdate(idec, bad_chunk.data(), prefix)
                           : WebPIAppend(idec, bad_chunk.data(), prefix),
                VP8_STATUS_SUSPENDED);
      // Reaching declared chunk size must report BITSTREAM_ERROR.
      EXPECT_EQ(use_update
                    ? WebPIUpdate(idec, bad_chunk.data(), bad_chunk.size())
                    : WebPIAppend(idec, bad_chunk.data() + prefix,
                                  bad_chunk.size() - prefix),
                VP8_STATUS_BITSTREAM_ERROR);
      WebPIDelete(idec);
      WebPFreeDecBuffer(&config.output);
    }

    WebPFree(encoded);
  }
}

namespace {

std::vector<uint8_t> EncodeTestWebP(int width, int height, bool lossless,
                                    bool with_alpha, int alpha_compression,
                                    int alpha_filtering, int partitions) {
  std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const size_t i = 4u * (static_cast<size_t>(y) * width + x);
      const uint32_t v =
          static_cast<uint32_t>(x * 37 + y * 17 + ((x * y) ^ (x << 3)));
      rgba[i + 0] = static_cast<uint8_t>(v & 0xff);
      rgba[i + 1] = static_cast<uint8_t>((v >> 3) ^ (y * 13));
      rgba[i + 2] = static_cast<uint8_t>((v >> 5) ^ (x * 29));
      rgba[i + 3] =
          with_alpha ? static_cast<uint8_t>((x * 7 + y * 11) & 0xff) : 0xff;
    }
  }

  WebPConfig config;
  CHECK(WebPConfigInit(&config));
  config.lossless = lossless ? 1 : 0;
  config.quality = 80.f;
  config.alpha_compression = alpha_compression;
  config.alpha_filtering = alpha_filtering;
  config.partitions = partitions;
  CHECK(WebPValidateConfig(&config));

  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  pic.width = width;
  pic.height = height;
  pic.use_argb = 1;
  CHECK(WebPPictureImportRGBA(&pic, rgba.data(), width * 4));

  WebPMemoryWriter writer;
  WebPMemoryWriterInit(&writer);
  pic.writer = WebPMemoryWrite;
  pic.custom_ptr = &writer;
  CHECK(WebPEncode(&config, &pic));
  WebPPictureFree(&pic);

  std::vector<uint8_t> encoded(writer.mem, writer.mem + writer.size);
  WebPMemoryWriterClear(&writer);
  return encoded;
}

struct RelocationTestCase {
  const char* name;
  const char* filename;  // If nullptr, synthesize with the encoder params.
  bool lossless;
  bool with_alpha;
  int alpha_compression;
  int alpha_filtering;
  int partitions;
};

class IncrementalBufferRelocationTest
    : public ::testing::TestWithParam<RelocationTestCase> {};

// Exercises WebPIAppend() buffer reallocations (past CHUNK_SIZE = 4096) and
// WebPIUpdate() with a newly allocated buffer at a guaranteed-distinct address
// on every call, freeing the previous buffer either before or after the call.
TEST_P(IncrementalBufferRelocationTest, AppendAndRelocatingUpdateMatchOneShot) {
  const RelocationTestCase& tc = GetParam();
  std::vector<uint8_t> data;
  if (tc.filename != nullptr) {
    std::string raw;
    ReadTestFileToStringOrDie(tc.filename, &raw);
    data.assign(raw.begin(), raw.end());
  } else {
    data =
        EncodeTestWebP(/*width=*/96, /*height=*/96, tc.lossless, tc.with_alpha,
                       tc.alpha_compression, tc.alpha_filtering, tc.partitions);
  }
  // Ensure the bitstream exceeds CHUNK_SIZE (4096) so AppendToMemBuffer()
  // must reallocate its internal buffer during incremental decoding.
  ASSERT_GT(data.size(), 4096u);

  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ref_config.output.colorspace = MODE_RGBA;
  ASSERT_EQ(WebPDecode(data.data(), data.size(), &ref_config), VP8_STATUS_OK);

  // 1. WebPIAppend() in small chunks crossing multiple 4096-byte reallocations.
  for (size_t step : {size_t{7}, size_t{64}}) {
    SCOPED_TRACE(testing::Message() << "WebPIAppend step=" << step);
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.output.colorspace = MODE_RGBA;
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);

    VP8StatusCode status = VP8_STATUS_SUSPENDED;
    size_t pos = 0;
    while (pos < data.size() && status == VP8_STATUS_SUSPENDED) {
      const size_t n = std::min(step, data.size() - pos);
      status = WebPIAppend(idec, data.data() + pos, n);
      pos += n;
      if (pos < data.size()) {
        ASSERT_TRUE(status == VP8_STATUS_SUSPENDED || status == VP8_STATUS_OK)
            << "status=" << status << " pos=" << pos;
      }
    }
    EXPECT_EQ(status, VP8_STATUS_OK);
    EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }

  // 2. WebPIUpdate() with a fresh buffer at a guaranteed-distinct address on
  // every call, freeing the previous buffer either before or after the call.
  for (bool free_before : {true, false}) {
    for (size_t step : {size_t{17}, size_t{64}}) {
      SCOPED_TRACE(testing::Message() << "WebPIUpdate free_before="
                                      << free_before << " step=" << step);
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.output.colorspace = MODE_RGBA;
      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);

      VP8StatusCode status = VP8_STATUS_SUSPENDED;
      std::unique_ptr<uint8_t[]> prev_buf;
      size_t avail = 0;
      while (avail < data.size() && status == VP8_STATUS_SUSPENDED) {
        avail = std::min(avail + step, data.size());
        // Allocate while prev_buf is still live so the address must differ.
        auto next_buf = std::make_unique<uint8_t[]>(avail);
        std::memcpy(next_buf.get(), data.data(), avail);
        if (free_before) {
          prev_buf.reset();
        }
        status = WebPIUpdate(idec, next_buf.get(), avail);
        prev_buf = std::move(next_buf);
        if (avail < data.size()) {
          ASSERT_TRUE(status == VP8_STATUS_SUSPENDED || status == VP8_STATUS_OK)
              << "status=" << status << " avail=" << avail;
        }
      }
      EXPECT_EQ(status, VP8_STATUS_OK);
      EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
      WebPIDelete(idec);
      WebPFreeDecBuffer(&config.output);
    }
  }

  WebPFreeDecBuffer(&ref_config.output);
}

INSTANTIATE_TEST_SUITE_P(
    IncrementalBufferRelocation, IncrementalBufferRelocationTest,
    ::testing::Values(
        RelocationTestCase{"LossySinglePartition", "examples/test.webp", false,
                           false, 0, 0, 0},
        RelocationTestCase{"LossyMultiPartition",
                           "vp80-04-partitions-1404.webp", false, false, 0, 0,
                           0},
        RelocationTestCase{"LossyLosslessAlpha", "lossy_alpha1.webp", false,
                           true, 1, 0, 0},
        RelocationTestCase{"LossyUncompressedAlphaFilter0", nullptr, false,
                           true, 0, 0, 2},
        RelocationTestCase{"LossyUncompressedAlphaFilter1", nullptr, false,
                           true, 0, 1, 2},
        RelocationTestCase{"LossyUncompressedAlphaFilter2", nullptr, false,
                           true, 0, 2, 2},
        RelocationTestCase{"LossyLosslessAlphaMultiPart", nullptr, false, true,
                           1, 1, 2},
        RelocationTestCase{"Lossless", nullptr, true, true, 0, 0, 0}),
    [](const ::testing::TestParamInfo<RelocationTestCase>& info) {
      return info.param.name;
    });

// Truncates the VP8/VP8L chunk payload of a single-chunk RIFF WebP by
// 'cut_bytes' and updates the RIFF and chunk size headers accordingly so that
// incremental decoding parses headers successfully and then fails with
// VP8_STATUS_BITSTREAM_ERROR at end-of-chunk.
std::vector<uint8_t> MakeTruncatedChunkWebP(const std::vector<uint8_t>& valid,
                                            size_t cut_bytes) {
  const uint32_t payload_size = valid[16] | (uint32_t{valid[17]} << 8) |
                                (uint32_t{valid[18]} << 16) |
                                (uint32_t{valid[19]} << 24);
  EXPECT_GT(payload_size, cut_bytes + 32u);
  const uint32_t short_size = payload_size - static_cast<uint32_t>(cut_bytes);
  EXPECT_GE(valid.size(), 20u + short_size);

  std::vector<uint8_t> bad(valid.begin(), valid.begin() + 20 + short_size);
  const uint32_t riff_size = 12u + short_size;
  bad[4] = static_cast<uint8_t>(riff_size & 0xff);
  bad[5] = static_cast<uint8_t>((riff_size >> 8) & 0xff);
  bad[6] = static_cast<uint8_t>((riff_size >> 16) & 0xff);
  bad[7] = static_cast<uint8_t>((riff_size >> 24) & 0xff);
  bad[16] = static_cast<uint8_t>(short_size & 0xff);
  bad[17] = static_cast<uint8_t>((short_size >> 8) & 0xff);
  bad[18] = static_cast<uint8_t>((short_size >> 16) & 0xff);
  bad[19] = static_cast<uint8_t>((short_size >> 24) & 0xff);
  return bad;
}

std::vector<uint8_t> EncodeOpaqueTestWebP(int width, int height,
                                          bool lossless) {
  return EncodeTestWebP(width, height, lossless, /*with_alpha=*/false,
                        /*alpha_compression=*/0, /*alpha_filtering=*/0,
                        /*partitions=*/0);
}

// Owns caller-allocated external RGBA or YUVA output buffers and binds them to
// a WebPDecoderConfig configured with options.flip = 1.
struct ExternalFlipConfig {
  ExternalDecBuffer buf;
  WebPDecoderConfig config;

  bool Init(int width, int height, WEBP_CSP_MODE mode,
            bool use_threads = false) {
    if (!WebPInitDecoderConfig(&config)) return false;
    config.options.flip = 1;
    config.options.use_threads = use_threads ? 1 : 0;
    return buf.Init(width, height, mode, &config.output);
  }

  void ExpectRestored() const {
    EXPECT_TRUE(buf.DescriptorMatches(config.output));
  }
};

// Advances an incremental decoder in 'step'-byte increments until
// WebPAllocateDecBuffer() has succeeded while the decoder remains in
// VP8_STATUS_SUSPENDED, returning the number of bytes fed so far.
size_t FeedUntilOutputAllocated(WebPIDecoder* idec,
                                const std::vector<uint8_t>& webp, size_t step,
                                bool use_update) {
  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  size_t pos = 0;
  while (pos < webp.size() && status == VP8_STATUS_SUSPENDED &&
         WebPIDecodedArea(idec, nullptr, nullptr, nullptr, nullptr) ==
             nullptr) {
    const size_t chunk = std::min(step, webp.size() - pos);
    status = use_update ? WebPIUpdate(idec, webp.data(), pos + chunk)
                        : WebPIAppend(idec, webp.data() + pos, chunk);
    pos += chunk;
  }
  EXPECT_EQ(status, VP8_STATUS_SUSPENDED);
  EXPECT_NE(WebPIDecodedArea(idec, nullptr, nullptr, nullptr, nullptr),
            nullptr);
  return pos;
}

// Feeds the remaining bytes of 'webp' starting at 'pos' in 'step'-byte
// increments and returns the final status.
VP8StatusCode FeedRemaining(WebPIDecoder* idec,
                            const std::vector<uint8_t>& webp, size_t pos,
                            size_t step, bool use_update) {
  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  while (pos < webp.size() && status == VP8_STATUS_SUSPENDED) {
    const size_t chunk = std::min(step, webp.size() - pos);
    status = use_update ? WebPIUpdate(idec, webp.data(), pos + chunk)
                        : WebPIAppend(idec, webp.data() + pos, chunk);
    pos += chunk;
  }
  return status;
}

void CopyDecBufferPixelsTo(const WebPDecBuffer& src, ExternalDecBuffer* dst) {
  if (src.width <= 0 || src.height <= 0) return;
  WebPDecBuffer dst_view;
  ASSERT_TRUE(WebPInitDecBuffer(&dst_view));
  dst->Bind(&dst_view);
  ASSERT_EQ(WebPCopyDecBufferPixels(&src, &dst_view), VP8_STATUS_OK);
}

// Feeds all but the final byte of 'truncated_webp' so output allocation and
// flipping occur while suspended, then feeds the last byte to trigger
// IDecError() with VP8_STATUS_BITSTREAM_ERROR.
void FeedTruncatedToError(WebPIDecoder* idec,
                          const std::vector<uint8_t>& truncated_webp,
                          bool use_update) {
  const size_t prefix = truncated_webp.size() - 1;
  ASSERT_EQ(use_update ? WebPIUpdate(idec, truncated_webp.data(), prefix)
                       : WebPIAppend(idec, truncated_webp.data(), prefix),
            VP8_STATUS_SUSPENDED);
  ASSERT_NE(WebPIDecodedArea(idec, nullptr, nullptr, nullptr, nullptr),
            nullptr);
  const VP8StatusCode status =
      use_update
          ? WebPIUpdate(idec, truncated_webp.data(), truncated_webp.size())
          : WebPIAppend(idec, truncated_webp.data() + prefix,
                        truncated_webp.size() - prefix);
  ASSERT_EQ(status, VP8_STATUS_BITSTREAM_ERROR);
}

// Verifies that after cleaning up an incremental decode, 'ext->config' retains
// its original external buffer parameters and can be reused to decode a taller
// image into the same buffer.
void ExpectConfigReuseWithTallerImage(ExternalFlipConfig* ext,
                                      const std::vector<uint8_t>& tall_webp) {
  WebPFreeDecBuffer(&ext->config.output);
  ext->ExpectRestored();
  EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &ext->config),
            VP8_STATUS_OK);
  ext->ExpectRestored();
  WebPFreeDecBuffer(&ext->config.output);
}

}  // namespace

// Verifies that cancelling an in-progress incremental decode via WebPIDelete()
// while VP8_STATUS_SUSPENDED restores a flipped external RGBA or YUVA buffer
// (lossy and lossless, WebPIAppend and WebPIUpdate) so the config can be reused
// for a taller image.
TEST(AdvancedApi, IncrementalFlipRestoresExternalBufferOnCancel) {
  constexpr int kWidth = 64;
  constexpr int kSmallHeight = 32;
  constexpr int kTallHeight = 64;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> small_webp =
        EncodeOpaqueTestWebP(kWidth, kSmallHeight, lossless);
    const std::vector<uint8_t> tall_webp =
        EncodeOpaqueTestWebP(kWidth, kTallHeight, lossless);

    for (bool use_update : {false, true}) {
      for (WEBP_CSP_MODE mode : {MODE_RGBA, MODE_YUVA}) {
        SCOPED_TRACE(::testing::Message()
                     << "lossless=" << lossless << " use_update=" << use_update
                     << " mode=" << mode);
        ExternalFlipConfig ext;
        ASSERT_TRUE(ext.Init(kWidth, kTallHeight, mode));

        WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &ext.config);
        ASSERT_NE(idec, nullptr);
        ASSERT_NO_FATAL_FAILURE(FeedUntilOutputAllocated(
            idec, small_webp, /*step=*/64, use_update));

        // Cancel incremental decode while suspended and verify restoration.
        WebPIDelete(idec);
        ExpectConfigReuseWithTallerImage(&ext, tall_webp);
      }
    }
  }
}

// Verifies that hitting a bitstream error (IDecError) after output buffer
// allocation immediately restores a flipped external buffer (even before
// WebPIDelete) for lossy/lossless streams and WebPIAppend/WebPIUpdate.
TEST(AdvancedApi, IncrementalFlipRestoresExternalBufferOnError) {
  constexpr int kWidth = 65;
  constexpr int kSmallHeight = 32;
  constexpr int kTallHeight = 64;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> small_webp =
        EncodeOpaqueTestWebP(kWidth, kSmallHeight, lossless);
    const std::vector<uint8_t> truncated_webp =
        MakeTruncatedChunkWebP(small_webp, /*cut_bytes=*/32);
    const std::vector<uint8_t> tall_webp =
        EncodeOpaqueTestWebP(kWidth, kTallHeight, lossless);

    for (bool use_update : {false, true}) {
      SCOPED_TRACE(::testing::Message()
                   << "lossless=" << lossless << " use_update=" << use_update);
      ExternalFlipConfig ext;
      ASSERT_TRUE(ext.Init(kWidth, kTallHeight, MODE_RGBA));

      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &ext.config);
      ASSERT_NE(idec, nullptr);
      ASSERT_NO_FATAL_FAILURE(
          FeedTruncatedToError(idec, truncated_webp, use_update));

      // Buffer must already be restored on error (before WebPIDelete).
      ext.ExpectRestored();
      WebPIDelete(idec);
      ExpectConfigReuseWithTallerImage(&ext, tall_webp);
    }
  }
}

// Verifies that a failure in DecodePartition0() after WebPAllocateDecBuffer()
// (here via a failing IO setup hook in VP8EnterCritical(), before entering
// STATE_VP8_DATA) restores the flipped external buffer.
TEST(AdvancedApi, IncrementalFlipRestoresExternalBufferOnSetupError) {
  constexpr int kWidth = 64;
  constexpr int kSmallHeight = 32;
  constexpr int kTallHeight = 64;

  const std::vector<uint8_t> small_webp =
      EncodeOpaqueTestWebP(kWidth, kSmallHeight, /*lossless=*/false);
  const std::vector<uint8_t> tall_webp =
      EncodeOpaqueTestWebP(kWidth, kTallHeight, /*lossless=*/false);

  ExternalFlipConfig ext;
  ASSERT_TRUE(ext.Init(kWidth, kTallHeight, MODE_RGBA));

  TestOpaque opaque;
  opaque.test_counter = -2;
  opaque.memory = nullptr;

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &ext.config);
  ASSERT_NE(idec, nullptr);
  ASSERT_EQ(1, WebPISetIOHooks(idec, block_put, block_failing_setup,
                               block_teardown, &opaque));

  EXPECT_EQ(WebPIAppend(idec, small_webp.data(), small_webp.size()),
            VP8_STATUS_INVALID_PARAM);
  ext.ExpectRestored();
  WebPIDelete(idec);
  ExpectConfigReuseWithTallerImage(&ext, tall_webp);
}

// Verifies external buffer restoration on both cancel and bitstream error when
// multithreaded VP8 decoding is active (width >= MIN_WIDTH_FOR_THREADS (512)
// selects mt_method == 2), ensuring worker threads are synchronized before the
// buffer is unflipped.
TEST(AdvancedApi, IncrementalFlipRestoresExternalBufferMultithreaded) {
  constexpr int kWidth = 512;
  constexpr int kSmallHeight = 32;
  constexpr int kTallHeight = 64;

  const std::vector<uint8_t> small_webp =
      EncodeOpaqueTestWebP(kWidth, kSmallHeight, /*lossless=*/false);
  const std::vector<uint8_t> truncated_webp =
      MakeTruncatedChunkWebP(small_webp, /*cut_bytes=*/64);
  const std::vector<uint8_t> tall_webp =
      EncodeOpaqueTestWebP(kWidth, kTallHeight, /*lossless=*/false);

  for (bool trigger_error : {false, true}) {
    SCOPED_TRACE(::testing::Message() << "trigger_error=" << trigger_error);
    ExternalFlipConfig ext;
    ASSERT_TRUE(ext.Init(kWidth, kTallHeight, MODE_RGBA, /*use_threads=*/true));

    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &ext.config);
    ASSERT_NE(idec, nullptr);

    if (!trigger_error) {
      ASSERT_NO_FATAL_FAILURE(FeedUntilOutputAllocated(
          idec, small_webp, /*step=*/256, /*use_update=*/false));
    } else {
      ASSERT_NO_FATAL_FAILURE(
          FeedTruncatedToError(idec, truncated_webp, /*use_update=*/false));
      ext.ExpectRestored();
    }
    WebPIDelete(idec);
    ExpectConfigReuseWithTallerImage(&ext, tall_webp);
  }
}

// Verifies that when WebPAllocateDecBuffer() rejects an undersized external
// buffer (before flipping it), neither IDecError() nor WebPIDelete() flips the
// caller's buffer.
TEST(AdvancedApi, IncrementalFlipAllocFailureDoesNotFlipExternalBuffer) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 64;
  const std::vector<uint8_t> webp =
      EncodeOpaqueTestWebP(kWidth, kHeight, /*lossless=*/false);

  // Allocate only 4 rows so WebPAllocateDecBuffer() fails validation.
  ExternalFlipConfig ext;
  ASSERT_TRUE(ext.Init(kWidth, /*height=*/4, MODE_RGBA));

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &ext.config);
  ASSERT_NE(idec, nullptr);
  EXPECT_EQ(WebPIAppend(idec, webp.data(), webp.size()),
            VP8_STATUS_INVALID_PARAM);
  ext.ExpectRestored();
  WebPIDelete(idec);
  ext.ExpectRestored();
  WebPFreeDecBuffer(&ext.config.output);
}

namespace {

uint8_t ReverseBits8(uint8_t v) {
  v = static_cast<uint8_t>(((v & 0xf0) >> 4) | ((v & 0x0f) << 4));
  v = static_cast<uint8_t>(((v & 0xcc) >> 2) | ((v & 0x33) << 2));
  return static_cast<uint8_t>(((v & 0xaa) >> 1) | ((v & 0x55) << 1));
}

// Builds a valid 512x256 raw VP8L bitstream with 8,192 all-used 4x4
// meta-Huffman groups (20 bits per group, ~37 KB header).
std::vector<uint8_t> BuildLargeMetaHuffmanRawVp8l() {
  std::vector<uint8_t> bytes;
  int num_bits = 0;
  const auto put = [&bytes, &num_bits](uint32_t val, int n) {
    for (int i = 0; i < n; ++i) {
      if (num_bits % 8 == 0) bytes.push_back(0);
      if ((val >> i) & 1) {
        bytes.back() |= static_cast<uint8_t>(1 << (num_bits % 8));
      }
      ++num_bits;
    }
  };
  const auto put_simple1 = [&put](int sym) {
    put(1, 1);
    put(0, 1);
    put(0, 1);
    put(sym, 1);
  };
  const auto put_simple8 = [&put](int sym) {
    put(1, 1);
    put(0, 1);
    put(1, 1);
    put(sym, 8);
  };
  const auto put_flat8 = [&put]() {
    put(0, 1);
    put(8, 4);
    for (int i = 0; i < 11; ++i) put(0, 3);
    put(1, 3);
    put(1, 1);
    put(3, 3);
    put(254, 8);
  };

  put(0x2f, 8);
  put(511, 14);  // width = 512
  put(255, 14);  // height = 256
  put(0, 1);
  put(0, 3);
  put(0, 1);  // no transforms
  put(0, 1);  // no color cache
  put(1, 1);  // meta-Huffman
  put(0, 3);  // 4x4 tiles (128x64 meta-image = 8,192 groups)

  // 128x64 meta-Huffman sub-image with all 8,192 unique groups [0, 8192).
  put(0, 1);  // no color cache
  put_flat8();
  put_flat8();
  put_simple1(0);
  put_simple8(255);
  put_simple1(0);
  for (int g = 0; g < 8192; ++g) {
    put(ReverseBits8(static_cast<uint8_t>(g & 0xff)), 8);
    put(ReverseBits8(static_cast<uint8_t>((g >> 8) & 0xff)), 8);
  }

  for (int g = 0; g < 8192; ++g) {
    put_simple1(g & 1);
    put_simple1((g >> 1) & 1);
    put_simple1((g >> 2) & 1);
    put_simple1(1);
    put_simple1(0);
  }
  return bytes;
}

}  // namespace

// Verifies incremental decoding of a large meta-Huffman VP8L image (both
// RIFF-wrapped and raw headerless) in small chunks avoids quadratic header
// retry overhead and matches one-shot decoding.
TEST(IDecTest, LosslessLargeMetaHuffmanHeaderIncremental) {
  const std::vector<uint8_t> raw_vp8l = BuildLargeMetaHuffmanRawVp8l();
  const uint32_t vp8l_size = static_cast<uint32_t>(raw_vp8l.size());
  const uint32_t pad = vp8l_size & 1u;
  const uint32_t riff_size = 12u + vp8l_size + pad;
  std::vector<uint8_t> riff = {
      'R',
      'I',
      'F',
      'F',
      static_cast<uint8_t>(riff_size & 0xff),
      static_cast<uint8_t>((riff_size >> 8) & 0xff),
      static_cast<uint8_t>((riff_size >> 16) & 0xff),
      static_cast<uint8_t>((riff_size >> 24) & 0xff),
      'W',
      'E',
      'B',
      'P',
      'V',
      'P',
      '8',
      'L',
      static_cast<uint8_t>(vp8l_size & 0xff),
      static_cast<uint8_t>((vp8l_size >> 8) & 0xff),
      static_cast<uint8_t>((vp8l_size >> 16) & 0xff),
      static_cast<uint8_t>((vp8l_size >> 24) & 0xff),
  };
  riff.insert(riff.end(), raw_vp8l.begin(), raw_vp8l.end());
  if (pad) riff.push_back(0);

  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ASSERT_EQ(WebPDecode(riff.data(), riff.size(), &ref_config), VP8_STATUS_OK);

  // Feed both RIFF-wrapped and raw VP8L streams in small 16-byte chunks.
  for (bool use_raw : {false, true}) {
    const std::vector<uint8_t>& stream = use_raw ? raw_vp8l : riff;
    SCOPED_TRACE(::testing::Message() << "use_raw=" << use_raw);
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    VP8StatusCode status = VP8_STATUS_SUSPENDED;
    size_t pos = 0;
    while (pos < stream.size() && status == VP8_STATUS_SUSPENDED) {
      const size_t chunk = std::min<size_t>(16, stream.size() - pos);
      status = WebPIAppend(idec, stream.data() + pos, chunk);
      pos += chunk;
    }
    EXPECT_EQ(status, VP8_STATUS_OK);
    EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
    WebPIDelete(idec);
    WebPFreeDecBuffer(&config.output);
  }
  WebPFreeDecBuffer(&ref_config.output);
}

// Verifies that replacing an external output buffer mid-stream when
// options.flip = 1 neither inverts the replacement descriptor nor loses
// vertical flipping, and that reusing the returned config for a taller image
// (with flip = 0 or flip = 1, one-shot or incremental) stays valid.
TEST(AdvancedApi, IncrementalFlipExternalBufferReplacementAndTallerReuse) {
  constexpr int kWidth = 64;
  constexpr int kSmallHeight = 48;
  constexpr int kTallHeight = 96;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> small_webp =
        EncodeTestWebP(kWidth, kSmallHeight, lossless, /*with_alpha=*/true,
                       /*alpha_compression=*/1, /*alpha_filtering=*/0,
                       /*partitions=*/0);
    const std::vector<uint8_t> tall_webp =
        EncodeTestWebP(kWidth, kTallHeight, lossless, /*with_alpha=*/true,
                       /*alpha_compression=*/1, /*alpha_filtering=*/0,
                       /*partitions=*/0);

    for (WEBP_CSP_MODE mode : {MODE_ARGB, MODE_RGBA, MODE_YUVA, MODE_YUV}) {
      // Reference one-shot outputs for bit-exact pixel checks.
      WebPDecoderConfig ref_small_flip;
      ASSERT_TRUE(WebPInitDecoderConfig(&ref_small_flip));
      ref_small_flip.output.colorspace = mode;
      ref_small_flip.options.flip = 1;
      ASSERT_EQ(
          WebPDecode(small_webp.data(), small_webp.size(), &ref_small_flip),
          VP8_STATUS_OK);

      WebPDecoderConfig ref_tall_noflip;
      ASSERT_TRUE(WebPInitDecoderConfig(&ref_tall_noflip));
      ref_tall_noflip.output.colorspace = mode;
      ref_tall_noflip.options.flip = 0;
      ASSERT_EQ(
          WebPDecode(tall_webp.data(), tall_webp.size(), &ref_tall_noflip),
          VP8_STATUS_OK);

      WebPDecoderConfig ref_tall_flip;
      ASSERT_TRUE(WebPInitDecoderConfig(&ref_tall_flip));
      ref_tall_flip.output.colorspace = mode;
      ref_tall_flip.options.flip = 1;
      ASSERT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &ref_tall_flip),
                VP8_STATUS_OK);

      for (bool use_update : {false, true}) {
        SCOPED_TRACE(::testing::Message()
                     << "lossless=" << lossless << " mode=" << mode
                     << " use_update=" << use_update);
        ExternalDecBuffer buf_a;
        ASSERT_TRUE(buf_a.Init(kWidth, kTallHeight, mode, /*out=*/nullptr,
                               /*external_memory_mode=*/1, StridePadding{},
                               /*fill=*/0x11));
        ExternalDecBuffer buf_b;
        ASSERT_TRUE(buf_b.Init(
            kWidth, kTallHeight, mode, /*out=*/nullptr,
            /*external_memory_mode=*/1,
            StridePadding{/*y_or_rgba=*/12, /*u=*/8, /*v=*/8, /*a=*/12},
            /*fill=*/0x22));

        WebPDecoderConfig config;
        ASSERT_TRUE(WebPInitDecoderConfig(&config));
        config.options.flip = 1;
        buf_a.Bind(&config.output);

        WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
        ASSERT_NE(idec, nullptr);
        const size_t pos = FeedUntilOutputAllocated(idec, small_webp,
                                                    /*step=*/24, use_update);
        ASSERT_LT(pos, small_webp.size());
        EXPECT_TRUE(buf_a.DescriptorMatches(config.output));

        // Relocate output from A to B mid-stream (preserving already-decoded
        // rows so we can verify bit-exact flipped output in B).
        CopyDecBufferPixelsTo(config.output, &buf_b);
        buf_b.Bind(&config.output);

        ASSERT_EQ(FeedRemaining(idec, small_webp, pos, /*step=*/24, use_update),
                  VP8_STATUS_OK);
        EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
        EXPECT_TRUE(CompareDecBuffers(config.output, ref_small_flip.output));

        WebPIDelete(idec);
        EXPECT_TRUE(buf_b.DescriptorMatches(config.output));

        // Reuse the returned config unchanged for taller decodes: flip=0 and
        // flip=1, both one-shot and incremental.
        for (int second_flip : {0, 1}) {
          const WebPDecBuffer& expected =
              second_flip ? ref_tall_flip.output : ref_tall_noflip.output;
          config.options.flip = second_flip;

          // One-shot reuse.
          EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &config),
                    VP8_STATUS_OK);
          EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
          EXPECT_TRUE(CompareDecBuffers(config.output, expected));

          // Incremental reuse.
          WebPIDecoder* const idec2 = WebPIDecode(nullptr, 0, &config);
          ASSERT_NE(idec2, nullptr);
          EXPECT_EQ(FeedRemaining(idec2, tall_webp, /*pos=*/0, /*step=*/64,
                                  use_update),
                    VP8_STATUS_OK);
          EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
          EXPECT_TRUE(CompareDecBuffers(config.output, expected));
          WebPIDelete(idec2);
          EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
        }

        // Tightly-sized replacement (48 rows) must still reject taller reuse.
        ExternalDecBuffer buf_tight;
        ASSERT_TRUE(buf_tight.Init(
            kWidth, kSmallHeight, mode, &config.output,
            /*external_memory_mode=*/1,
            StridePadding{/*y_or_rgba=*/12, /*u=*/8, /*v=*/8, /*a=*/12}));
        config.options.flip = 0;
        EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &config),
                  VP8_STATUS_INVALID_PARAM);
        EXPECT_TRUE(buf_tight.DescriptorMatches(config.output));
        WebPFreeDecBuffer(&config.output);
      }

      WebPFreeDecBuffer(&ref_small_flip.output);
      WebPFreeDecBuffer(&ref_tall_noflip.output);
      WebPFreeDecBuffer(&ref_tall_flip.output);
    }
  }
}

// Verifies that replacing an external buffer (or a single YUVA plane)
// mid-stream under options.flip = 1 keeps the replacement descriptor intact on
// early cancel (WebPIDelete while suspended) and bitstream error, allowing safe
// taller reuse.
TEST(AdvancedApi, IncrementalFlipExternalBufferReplacementOnCancelAndError) {
  constexpr int kWidth = 64;
  constexpr int kSmallHeight = 48;
  constexpr int kTallHeight = 96;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> small_webp =
        EncodeOpaqueTestWebP(kWidth, kSmallHeight, lossless);
    const std::vector<uint8_t> truncated_webp =
        MakeTruncatedChunkWebP(small_webp, /*cut_bytes=*/32);
    const std::vector<uint8_t> tall_webp =
        EncodeOpaqueTestWebP(kWidth, kTallHeight, lossless);

    for (WEBP_CSP_MODE mode : {MODE_RGBA, MODE_YUVA}) {
      for (bool trigger_error : {false, true}) {
        SCOPED_TRACE(::testing::Message()
                     << "lossless=" << lossless << " mode=" << mode
                     << " trigger_error=" << trigger_error);
        ExternalDecBuffer buf_a, buf_b;
        ASSERT_TRUE(buf_a.Init(kWidth, kTallHeight, mode));
        ASSERT_TRUE(buf_b.Init(
            kWidth, kTallHeight, mode, /*out=*/nullptr,
            /*external_memory_mode=*/1,
            StridePadding{/*y_or_rgba=*/12, /*u=*/8, /*v=*/8, /*a=*/12}));

        WebPDecoderConfig config;
        ASSERT_TRUE(WebPInitDecoderConfig(&config));
        config.options.flip = 1;
        buf_a.Bind(&config.output);

        WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
        ASSERT_NE(idec, nullptr);

        const std::vector<uint8_t>& first_webp =
            trigger_error ? truncated_webp : small_webp;
        const size_t pos = FeedUntilOutputAllocated(idec, first_webp,
                                                    /*step=*/24,
                                                    /*use_update=*/false);
        ASSERT_LT(pos, first_webp.size());
        buf_b.Bind(&config.output);

        if (trigger_error) {
          EXPECT_EQ(FeedRemaining(idec, truncated_webp, pos, /*step=*/24,
                                  /*use_update=*/false),
                    VP8_STATUS_BITSTREAM_ERROR);
          EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
        }
        WebPIDelete(idec);
        EXPECT_TRUE(buf_b.DescriptorMatches(config.output));

        // Reuse for taller decode with both flip = 0 and flip = 1.
        for (int second_flip : {0, 1}) {
          config.options.flip = second_flip;
          EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &config),
                    VP8_STATUS_OK);
          EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
        }
        WebPFreeDecBuffer(&config.output);
      }
    }

    // Partial YUVA plane replacement: replace only the U plane mid-stream while
    // leaving Y, V, and A bound to the original buffers.
    {
      SCOPED_TRACE(::testing::Message()
                   << "partial YUVA rebind lossless=" << lossless);
      ExternalDecBuffer buf_a;
      ASSERT_TRUE(buf_a.Init(kWidth, kTallHeight, MODE_YUVA));
      const int uv_w = (kWidth + 1) / 2;
      const int uv_h = (kTallHeight + 1) / 2;
      const int new_u_stride = uv_w + 8;
      std::vector<uint8_t> new_u(static_cast<size_t>(new_u_stride) * uv_h, 0);

      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.options.flip = 1;
      buf_a.Bind(&config.output);

      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);
      const size_t pos = FeedUntilOutputAllocated(idec, small_webp, /*step=*/24,
                                                  /*use_update=*/false);
      ASSERT_LT(pos, small_webp.size());
      for (int y = 0; y < (kSmallHeight + 1) / 2; ++y) {
        std::copy_n(buf_a.u.data() + static_cast<size_t>(y) * buf_a.u_stride,
                    uv_w, new_u.data() + static_cast<size_t>(y) * new_u_stride);
      }
      buf_a.u = std::move(new_u);
      buf_a.u_stride = new_u_stride;
      config.output.u.YUVA.u = buf_a.u.data();
      config.output.u.YUVA.u_stride = buf_a.u_stride;
      config.output.u.YUVA.u_size = buf_a.u.size();

      EXPECT_EQ(FeedRemaining(idec, small_webp, pos, /*step=*/24,
                              /*use_update=*/false),
                VP8_STATUS_OK);
      WebPIDelete(idec);
      EXPECT_TRUE(buf_a.DescriptorMatches(config.output));

      // Reuse for taller decode with flip = 0 and flip = 1.
      for (int second_flip : {0, 1}) {
        config.options.flip = second_flip;
        EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &config),
                  VP8_STATUS_OK);
        EXPECT_TRUE(buf_a.DescriptorMatches(config.output));
      }
      WebPFreeDecBuffer(&config.output);
    }
  }
}

// Verifies that replacing an external buffer with invalid/undersized parameters
// mid-stream under options.flip = 1 is rejected cleanly before writing.
TEST(AdvancedApi, IncrementalFlipExternalBufferInvalidReplacementRejected) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 48;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> webp =
        EncodeOpaqueTestWebP(kWidth, kHeight, lossless);

    for (int invalid_kind = 0; invalid_kind < 3; ++invalid_kind) {
      SCOPED_TRACE(::testing::Message() << "lossless=" << lossless
                                        << " invalid_kind=" << invalid_kind);
      ExternalDecBuffer buf_a;
      ASSERT_TRUE(buf_a.Init(kWidth, kHeight, MODE_RGBA));

      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.options.flip = 1;
      buf_a.Bind(&config.output);

      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);
      const size_t pos = FeedUntilOutputAllocated(idec, webp, /*step=*/24,
                                                  /*use_update=*/false);
      ASSERT_LT(pos, webp.size());

      if (invalid_kind == 0) {
        config.output.u.RGBA.rgba = nullptr;
      } else if (invalid_kind == 1) {
        config.output.u.RGBA.size = 16;  // Too small for 64x48 RGBA.
      } else {
        config.output.u.RGBA.stride = std::numeric_limits<int>::min();
      }
      const WebPRGBABuffer saved = config.output.u.RGBA;

      EXPECT_EQ(
          FeedRemaining(idec, webp, pos, /*step=*/24, /*use_update=*/false),
          VP8_STATUS_INVALID_PARAM);
      // Invalid replacement descriptor must not be mutated.
      EXPECT_EQ(config.output.u.RGBA.rgba, saved.rgba);
      EXPECT_EQ(config.output.u.RGBA.stride, saved.stride);
      EXPECT_EQ(config.output.u.RGBA.size, saved.size);
      WebPIDelete(idec);
      EXPECT_EQ(config.output.u.RGBA.rgba, saved.rgba);
      EXPECT_EQ(config.output.u.RGBA.stride, saved.stride);
      EXPECT_EQ(config.output.u.RGBA.size, saved.size);
      WebPFreeDecBuffer(&config.output);
    }
  }
}

// Verifies mid-stream external YUVA buffer replacement combined with scaling
// and options.flip = 1: no writes leak to the old buffer, the new descriptor
// stays uninverted, and decoded pixels match one-shot flipped scaling.
TEST(AdvancedApi, IncrementalFlipExternalYUVABufferReplacementWithScaling) {
  constexpr int kWidth = 128;
  constexpr int kHeight = 128;
  constexpr int kOutWidth = 64;
  constexpr int kOutHeight = 64;

  const std::vector<uint8_t> webp =
      EncodeTestWebP(kWidth, kHeight, /*lossless=*/false, /*with_alpha=*/true,
                     /*alpha_compression=*/1, /*alpha_filtering=*/0,
                     /*partitions=*/0);

  WebPDecoderConfig ref_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
  ref_config.output.colorspace = MODE_YUVA;
  ref_config.options.use_scaling = 1;
  ref_config.options.scaled_width = kOutWidth;
  ref_config.options.scaled_height = kOutHeight;
  ref_config.options.flip = 1;
  ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &ref_config), VP8_STATUS_OK);

  ExternalDecBuffer buf_a, buf_b;
  ASSERT_TRUE(buf_a.Init(kOutWidth, kOutHeight, MODE_YUVA, /*out=*/nullptr,
                         /*external_memory_mode=*/1, StridePadding{},
                         /*fill=*/0x11));
  ASSERT_TRUE(
      buf_b.Init(kOutWidth, kOutHeight, MODE_YUVA, /*out=*/nullptr,
                 /*external_memory_mode=*/1,
                 StridePadding{/*y_or_rgba=*/7, /*u=*/5, /*v=*/9, /*a=*/11},
                 /*fill=*/0xa1));

  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  config.options = ref_config.options;
  buf_a.Bind(&config.output);

  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_NE(idec, nullptr);

  bool switched = false;
  size_t offset = 0;
  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  std::vector<uint8_t> ay_at_switch, au_at_switch, av_at_switch, aa_at_switch;

  while (offset < webp.size() && status == VP8_STATUS_SUSPENDED) {
    const size_t chunk = std::min<size_t>(64, webp.size() - offset);
    status = WebPIAppend(idec, webp.data() + offset, chunk);
    offset += chunk;
    ASSERT_TRUE(status == VP8_STATUS_OK || status == VP8_STATUS_SUSPENDED);

    if (!switched && status == VP8_STATUS_SUSPENDED) {
      int last_y = -1;
      uint8_t* const y =
          WebPIDecGetYUVA(idec, &last_y, nullptr, nullptr, nullptr, nullptr,
                          nullptr, nullptr, nullptr, nullptr);
      if (y != nullptr && last_y > 0) {
        ay_at_switch = buf_a.y;
        au_at_switch = buf_a.u;
        av_at_switch = buf_a.v;
        aa_at_switch = buf_a.a;
        CopyDecBufferPixelsTo(config.output, &buf_b);
        buf_b.Bind(&config.output);
        switched = true;
      }
    }
  }

  ASSERT_TRUE(switched);
  ASSERT_EQ(status, VP8_STATUS_OK);
  EXPECT_EQ(buf_a.y, ay_at_switch);
  EXPECT_EQ(buf_a.u, au_at_switch);
  EXPECT_EQ(buf_a.v, av_at_switch);
  EXPECT_EQ(buf_a.a, aa_at_switch);
  EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
  EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));

  WebPIDelete(idec);
  EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
  WebPFreeDecBuffer(&config.output);
  WebPFreeDecBuffer(&ref_config.output);
}

// Verifies repeated external buffer reallocations with options.flip = 1 across
// incremental calls produce bit-exact flipped output matching WebPDecode().
TEST(AdvancedApi, IncrementalFlipVolatileExternalBuffer) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 48;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> webp =
        EncodeTestWebP(kWidth, kHeight, lossless, /*with_alpha=*/true,
                       /*alpha_compression=*/1, /*alpha_filtering=*/0,
                       /*partitions=*/0);
    for (WEBP_CSP_MODE mode : {MODE_RGBA, MODE_YUVA}) {
      SCOPED_TRACE(::testing::Message()
                   << "lossless=" << lossless << " mode=" << mode);
      WebPDecoderConfig ref_config;
      ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
      ref_config.output.colorspace = mode;
      ref_config.options.flip = 1;
      ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &ref_config),
                VP8_STATUS_OK);

      ExternalDecBuffer cur;
      ASSERT_TRUE(cur.Init(kWidth, kHeight, mode));
      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.options.flip = 1;
      cur.Bind(&config.output);

      WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);

      size_t pos = 0;
      int step_idx = 0;
      VP8StatusCode status = VP8_STATUS_SUSPENDED;
      while (pos < webp.size() && status == VP8_STATUS_SUSPENDED) {
        if ((step_idx % 3) == 0) {
          ExternalDecBuffer next;
          const int pad = (step_idx % 5) * 4;
          ASSERT_TRUE(next.Init(
              kWidth, kHeight, mode, /*out=*/nullptr,
              /*external_memory_mode=*/1,
              StridePadding{/*y_or_rgba=*/pad, /*u=*/pad, /*v=*/pad + 4,
                            /*a=*/pad}));
          CopyDecBufferPixelsTo(config.output, &next);
          cur = std::move(next);
          cur.Bind(&config.output);
        }
        const size_t chunk = std::min<size_t>(32, webp.size() - pos);
        status = WebPIAppend(idec, webp.data() + pos, chunk);
        pos += chunk;
        ++step_idx;
      }
      ASSERT_EQ(status, VP8_STATUS_OK);
      EXPECT_TRUE(cur.DescriptorMatches(config.output));
      EXPECT_TRUE(CompareDecBuffers(config.output, ref_config.output));
      WebPIDelete(idec);
      EXPECT_TRUE(cur.DescriptorMatches(config.output));
      WebPFreeDecBuffer(&config.output);
      WebPFreeDecBuffer(&ref_config.output);
    }
  }
}

// Verifies multithreaded VP8 (width >= 512, mt_method == 2) and slow-memory
// (is_external_memory == 2, premultiplied alpha) mid-stream external buffer
// replacement under options.flip = 1.
TEST(AdvancedApi, IncrementalFlipExternalBufferReplacementMTAndSlowMemory) {
  // 1. Multithreaded lossy VP8: valid replacement + taller reuse, and invalid
  // replacement cleanly tearing down worker threads.
  {
    constexpr int kWidth = 512;
    constexpr int kSmallHeight = 32;
    constexpr int kTallHeight = 64;
    const std::vector<uint8_t> small_webp =
        EncodeOpaqueTestWebP(kWidth, kSmallHeight, /*lossless=*/false);
    const std::vector<uint8_t> tall_webp =
        EncodeOpaqueTestWebP(kWidth, kTallHeight, /*lossless=*/false);

    ExternalDecBuffer buf_a, buf_b;
    ASSERT_TRUE(buf_a.Init(kWidth, kTallHeight, MODE_RGBA));
    ASSERT_TRUE(buf_b.Init(kWidth, kTallHeight, MODE_RGBA, /*out=*/nullptr,
                           /*external_memory_mode=*/1,
                           StridePadding{/*y_or_rgba=*/16}));

    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.options.flip = 1;
    config.options.use_threads = 1;
    buf_a.Bind(&config.output);

    WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec, nullptr);
    const size_t pos = FeedUntilOutputAllocated(idec, small_webp, /*step=*/256,
                                                /*use_update=*/false);
    ASSERT_LT(pos, small_webp.size());
    buf_b.Bind(&config.output);
    EXPECT_EQ(FeedRemaining(idec, small_webp, pos, /*step=*/256,
                            /*use_update=*/false),
              VP8_STATUS_OK);
    WebPIDelete(idec);
    EXPECT_TRUE(buf_b.DescriptorMatches(config.output));

    config.options.flip = 0;
    EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &config),
              VP8_STATUS_OK);
    EXPECT_TRUE(buf_b.DescriptorMatches(config.output));

    // Invalid replacement mid-stream under MT must fail cleanly.
    config.options.flip = 1;
    buf_a.Bind(&config.output);
    WebPIDecoder* const idec_bad = WebPIDecode(nullptr, 0, &config);
    ASSERT_NE(idec_bad, nullptr);
    const size_t pos_bad = FeedUntilOutputAllocated(
        idec_bad, small_webp, /*step=*/256, /*use_update=*/false);
    ASSERT_LT(pos_bad, small_webp.size());
    config.output.u.RGBA.size = 16;
    EXPECT_EQ(FeedRemaining(idec_bad, small_webp, pos_bad, /*step=*/256,
                            /*use_update=*/false),
              VP8_STATUS_INVALID_PARAM);
    WebPIDelete(idec_bad);
    WebPFreeDecBuffer(&config.output);
  }

  // 2. Slow-memory (is_external_memory == 2) premultiplied RGBA with alpha,
  // both with and without pre-parsed features (exercising both slow-copy and
  // direct flipped-view paths).
  {
    constexpr int kWidth = 64;
    constexpr int kSmallHeight = 48;
    constexpr int kTallHeight = 96;
    const std::vector<uint8_t> small_webp =
        EncodeTestWebP(kWidth, kSmallHeight, /*lossless=*/true,
                       /*with_alpha=*/true, /*alpha_compression=*/1,
                       /*alpha_filtering=*/0, /*partitions=*/0);
    const std::vector<uint8_t> tall_webp =
        EncodeTestWebP(kWidth, kTallHeight, /*lossless=*/true,
                       /*with_alpha=*/true, /*alpha_compression=*/1,
                       /*alpha_filtering=*/0, /*partitions=*/0);

    WebPDecoderConfig ref_small;
    ASSERT_TRUE(WebPInitDecoderConfig(&ref_small));
    ref_small.output.colorspace = MODE_rgbA;
    ref_small.options.flip = 1;
    ASSERT_EQ(WebPDecode(small_webp.data(), small_webp.size(), &ref_small),
              VP8_STATUS_OK);

    for (bool preparse_features : {false, true}) {
      SCOPED_TRACE(::testing::Message()
                   << "preparse_features=" << preparse_features);
      ExternalDecBuffer buf_a, buf_b;
      ASSERT_TRUE(buf_a.Init(kWidth, kTallHeight, MODE_rgbA, /*out=*/nullptr,
                             /*external_memory_mode=*/2));
      ASSERT_TRUE(buf_b.Init(kWidth, kTallHeight, MODE_rgbA, /*out=*/nullptr,
                             /*external_memory_mode=*/2,
                             StridePadding{/*y_or_rgba=*/12}));

      WebPDecoderConfig config;
      ASSERT_TRUE(WebPInitDecoderConfig(&config));
      config.options.flip = 1;
      buf_a.Bind(&config.output);

      WebPIDecoder* const idec =
          preparse_features
              ? WebPIDecode(small_webp.data(), small_webp.size(), &config)
              : WebPIDecode(nullptr, 0, &config);
      ASSERT_NE(idec, nullptr);

      size_t pos = 0;
      VP8StatusCode status = VP8_STATUS_SUSPENDED;
      if (preparse_features) {
        // In slow-memory mode WebPIDecodedArea returns nullptr until done, so
        // feed half the stream and replace final_output while suspended.
        pos = small_webp.size() / 2;
        status = WebPIAppend(idec, small_webp.data(), pos);
        ASSERT_EQ(status, VP8_STATUS_SUSPENDED);
      } else {
        pos = FeedUntilOutputAllocated(idec, small_webp, /*step=*/24,
                                       /*use_update=*/false);
        ASSERT_LT(pos, small_webp.size());
        CopyDecBufferPixelsTo(config.output, &buf_b);
      }
      buf_b.Bind(&config.output);

      ASSERT_EQ(FeedRemaining(idec, small_webp, pos, /*step=*/24,
                              /*use_update=*/false),
                VP8_STATUS_OK);
      EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
      EXPECT_TRUE(CompareDecBuffers(config.output, ref_small.output));
      WebPIDelete(idec);
      EXPECT_TRUE(buf_b.DescriptorMatches(config.output));

      config.options.flip = 0;
      EXPECT_EQ(WebPDecode(tall_webp.data(), tall_webp.size(), &config),
                VP8_STATUS_OK);
      EXPECT_TRUE(buf_b.DescriptorMatches(config.output));
      WebPFreeDecBuffer(&config.output);
    }
    WebPFreeDecBuffer(&ref_small.output);
  }
}

// Verifies that mid-stream
// WebPIDecGetRGB()/WebPIDecGetYUVA()/WebPIDecodedArea() under options.flip = 1
// return the flipped working view pointing at the already-decoded rows [0,
// last_y) (no uninitialized reads for internal memory), keep external
// config.output unflipped while returning &config.output for internal memory,
// and return the unflipped descriptor upon completion.
TEST(AdvancedApi, IncrementalFlipMidStreamGettersPointToDecodedRows) {
  constexpr int kWidth = 64;
  constexpr int kHeight = 64;

  for (bool lossless : {false, true}) {
    const std::vector<uint8_t> webp =
        EncodeTestWebP(kWidth, kHeight, lossless, /*with_alpha=*/true,
                       /*alpha_compression=*/1, /*alpha_filtering=*/0,
                       /*partitions=*/0);
    for (WEBP_CSP_MODE mode : {MODE_RGBA, MODE_YUVA}) {
      WebPDecoderConfig ref_config;
      ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
      ref_config.output.colorspace = mode;
      ASSERT_EQ(WebPDecode(webp.data(), webp.size(), &ref_config),
                VP8_STATUS_OK);

      for (int is_external : {0, 1}) {
        SCOPED_TRACE(::testing::Message()
                     << "lossless=" << lossless << " mode=" << mode
                     << " is_external=" << is_external);
        ExternalDecBuffer ext_buf;
        WebPDecoderConfig config;
        ASSERT_TRUE(WebPInitDecoderConfig(&config));
        config.options.flip = 1;
        config.output.colorspace = mode;
        if (is_external) {
          ASSERT_TRUE(ext_buf.Init(kWidth, kHeight, mode, &config.output));
        }

        WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
        ASSERT_NE(idec, nullptr);

        bool checked_midstream = false;
        size_t pos = 0;
        VP8StatusCode status = VP8_STATUS_SUSPENDED;
        while (pos < webp.size() && status == VP8_STATUS_SUSPENDED) {
          const size_t chunk = std::min<size_t>(32, webp.size() - pos);
          status = WebPIAppend(idec, webp.data() + pos, chunk);
          pos += chunk;
          ASSERT_TRUE(status == VP8_STATUS_SUSPENDED ||
                      status == VP8_STATUS_OK);
          if (status != VP8_STATUS_SUSPENDED || checked_midstream) continue;

          int left = -1, top = -1, area_w = -1, area_h = -1;
          const WebPDecBuffer* const area =
              WebPIDecodedArea(idec, &left, &top, &area_w, &area_h);
          if (area == nullptr || area_h <= 0 || area_h >= kHeight) continue;

          EXPECT_EQ(left, 0);
          EXPECT_EQ(top, 0);
          EXPECT_EQ(area_w, kWidth);
          EXPECT_EQ(area->is_external_memory, is_external);
          // External config.output stays unflipped while suspended; internal
          // memory flips config.output in place so WebPIDecodedArea() still
          // returns &config.output.
          if (is_external) {
            EXPECT_TRUE(ext_buf.DescriptorMatches(config.output));
          } else {
            EXPECT_EQ(area, &config.output);
            if (WebPIsRGBMode(mode)) {
              EXPECT_LT(config.output.u.RGBA.stride, 0);
            } else {
              EXPECT_LT(config.output.u.YUVA.y_stride, 0);
            }
          }

          int last_y = -1, w = -1, h = -1, stride = 0;
          if (WebPIsRGBMode(mode)) {
            const uint8_t* const rgba =
                WebPIDecGetRGB(idec, &last_y, &w, &h, &stride);
            ASSERT_NE(rgba, nullptr);
            EXPECT_EQ(last_y, area_h);
            EXPECT_EQ(w, kWidth);
            EXPECT_EQ(h, kHeight);
            EXPECT_LT(stride, 0);
            EXPECT_TRUE(ComparePlane(ref_config.output.u.RGBA.rgba, rgba,
                                     ref_config.output.u.RGBA.stride, stride,
                                     kWidth * kModeBpp[mode], last_y));
          } else {
            uint8_t *u = nullptr, *v = nullptr, *a = nullptr;
            int uv_stride = 0, a_stride = 0;
            const uint8_t* const y =
                WebPIDecGetYUVA(idec, &last_y, &u, &v, &a, &w, &h, &stride,
                                &uv_stride, &a_stride);
            ASSERT_NE(y, nullptr);
            ASSERT_NE(u, nullptr);
            ASSERT_NE(v, nullptr);
            ASSERT_NE(a, nullptr);
            EXPECT_EQ(last_y, area_h);
            EXPECT_EQ(w, kWidth);
            EXPECT_EQ(h, kHeight);
            EXPECT_LT(stride, 0);
            EXPECT_LT(uv_stride, 0);
            EXPECT_LT(a_stride, 0);
            const WebPYUVABuffer& ref = ref_config.output.u.YUVA;
            EXPECT_TRUE(
                ComparePlane(ref.y, y, ref.y_stride, stride, kWidth, last_y));
            EXPECT_TRUE(ComparePlane(ref.u, u, ref.u_stride, uv_stride,
                                     (kWidth + 1) / 2, last_y / 2));
            EXPECT_TRUE(ComparePlane(ref.v, v, ref.v_stride, uv_stride,
                                     (kWidth + 1) / 2, last_y / 2));
            EXPECT_TRUE(
                ComparePlane(ref.a, a, ref.a_stride, a_stride, kWidth, last_y));
          }
          checked_midstream = true;
        }
        EXPECT_TRUE(checked_midstream);
        ASSERT_EQ(status, VP8_STATUS_OK);

        // On completion, getters must return the unflipped caller descriptor.
        int last_y = -1, w = -1, h = -1, stride = 0;
        if (WebPIsRGBMode(mode)) {
          const uint8_t* const rgba =
              WebPIDecGetRGB(idec, &last_y, &w, &h, &stride);
          EXPECT_EQ(rgba, config.output.u.RGBA.rgba);
          EXPECT_EQ(stride, config.output.u.RGBA.stride);
          EXPECT_GT(stride, 0);
          EXPECT_EQ(last_y, kHeight);
        } else {
          uint8_t *u = nullptr, *v = nullptr, *a = nullptr;
          int uv_stride = 0, a_stride = 0;
          const uint8_t* const y =
              WebPIDecGetYUVA(idec, &last_y, &u, &v, &a, &w, &h, &stride,
                              &uv_stride, &a_stride);
          EXPECT_EQ(y, config.output.u.YUVA.y);
          EXPECT_EQ(stride, config.output.u.YUVA.y_stride);
          EXPECT_GT(stride, 0);
          EXPECT_EQ(last_y, kHeight);
        }
        if (is_external) {
          EXPECT_TRUE(ext_buf.DescriptorMatches(config.output));
        }

        WebPIDelete(idec);
        WebPFreeDecBuffer(&config.output);
      }
      WebPFreeDecBuffer(&ref_config.output);
    }
  }
}
