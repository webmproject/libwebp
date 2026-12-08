// Copyright 2011 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Authors: vikasa@google.com (Vikas Arora)
//          urvang@google.com (Urvang Joshi)
//
//  unittest for WebP Lossless.

#include "tests/test_lossless.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "gtest/gtest.h"
#include "src/dec/vp8_dec.h"
#include "src/dec/vp8li_dec.h"  // internal functions
#include "src/dec/webpi_dec.h"  // ditto
#include "src/webp/decode.h"
#include "src/webp/format_constants.h"
#include "tests/file_utils.h"

ABSL_FLAG(int32_t, min_len, 1,
          "Minimum length of the buffer to be decoded next");
ABSL_FLAG(int32_t, max_len, 1000,
          "Maximum length of the buffer to be decoded next");

static constexpr LosslessTestCase kTestCases[] = {
    {"lossless_color_transform.webp", MODE_BGRA, "b3c231ad"},
    // This bitstream should decode the same on little and big endian systems.
    {"big_endian_bug_393.webp", MODE_YUVA, "4827903a"},
};

TEST(WebPLossless, TestAPIError) {  // test API errors
  VP8LDecoder* const dec = VP8LNew();
  CHECK(dec != NULL);
  VP8Io io;
  CHECK(VP8InitIo(NULL));  // shouldn't crash
  CHECK(VP8InitIo(&io));

  CHECK_EQ(VP8LDecodeHeader(NULL, NULL), 0);
  CHECK_EQ(VP8LDecodeHeader(dec, NULL), 0);
  CHECK_EQ(VP8LDecodeHeader(NULL, &io), 0);
  CHECK_EQ(VP8LDecodeImage(NULL), 0);
  VP8LDelete(dec);
}

namespace {

void TestBadHeader(const std::string& header) {
  WebPHeaderStructure webp_header = {
      reinterpret_cast<const uint8_t*>(header.data()), header.size(), 0};
  int w, h;
  CHECK(!WebPGetInfo(webp_header.data, webp_header.data_size, &w, &h));
  CHECK_NE(WebPParseHeaders(&webp_header), VP8_STATUS_OK);
}

void TestImageInfo(const std::string& header) {
  int w, h;
  VP8Io io;
  CHECK(VP8InitIo(&io));
  io.data = reinterpret_cast<const uint8_t*>(header.data());
  io.data_size = header.size();
  CHECK(WebPGetInfo(io.data, io.data_size, &w, &h));
}
}  // namespace

TEST(WebPLossless, TestBadHeaders) {
  const int kHeaderBytes = 32;

  static const uint8_t kBadHeader1[kHeaderBytes] =  // invalid chunk size
      {'R', 'I', 'F', 'F', 18,  0,   0,  0, 'W', 'E',
       'B', 'P', 'V', 'P', '8', 'L', 40, 0, 0,   0};
  static const uint8_t kBadHeader2[kHeaderBytes] =  // Invalid Lossless sig
      {'R', 'I', 'F', 'F', 18,  0, 0, 0, 'W', 'E', 'B',
       'P', 'V', 'P', '8', 'L', 8, 0, 0, 0,   0x65};
  static const uint8_t kBadHeader3[kHeaderBytes - 8] =  // Can't read ImageSize.
      {'R',  'I',  'F', 'F', 18,  0,   0,
       0,    'W',  'E', 'B', 'P', 'V', 'P',
       '8',  'L',  8,   0,   0,   0,   VP8L_MAGIC_BYTE,
       0x77, 0xc0, 0x09};
  static const uint8_t kBadHeader4[kHeaderBytes - 7] =  // Bad version
      {'R',  'I',  'F',  'F', 18,  0,   0,
       0,    'W',  'E',  'B', 'P', 'V', 'P',
       '8',  'L',  8,    0,   0,   0,   VP8L_MAGIC_BYTE,
       0x77, 0xc0, 0x09, 0x80};

  TestBadHeader(std::string(reinterpret_cast<const char*>(kBadHeader1),
                            sizeof(kBadHeader1)));
  TestBadHeader(std::string(reinterpret_cast<const char*>(kBadHeader2),
                            sizeof(kBadHeader2)));
  TestBadHeader(std::string(reinterpret_cast<const char*>(kBadHeader3),
                            sizeof(kBadHeader3)));
  TestBadHeader(std::string(reinterpret_cast<const char*>(kBadHeader4),
                            sizeof(kBadHeader4)));
}

TEST(WebPLossless, TestGoodImageInfo) {
  const int kHeaderBytes = 32;

  static const uint8_t kGoodHeader[kHeaderBytes] = {
      'R',  'I',  'F',  'F',  '0', 'Q', 0,
      0,    'W',  'E',  'B',  'P', 'V', 'P',
      '8',  'L',  '$',  'Q',  0,   0,   VP8L_MAGIC_BYTE,
      0xef, 0x80, 0x15, 0x10, 0x41};

  TestImageInfo(std::string(reinterpret_cast<const char*>(kGoodHeader),
                            sizeof(kGoodHeader)));
}

TEST(WebPLossless, Simple) {
  RunLosslessSimpleTests(kTestCases, std::size(kTestCases));
}

TEST(WebPLossless, SimpleInIncrementalMode) {
  RunLosslessSimpleIncrementalTests(kTestCases, std::size(kTestCases),
                                    absl::GetFlag(FLAGS_min_len),
                                    absl::GetFlag(FLAGS_max_len));
}

TEST(WebPLossless, TestGetInfo) {
  std::string webp;
  testing::ReadTestFileToStringOrDie("lossless_color_transform.webp", &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const int data_size = webp.size();

  int w, h;
  CHECK(WebPGetInfo(data, data_size, nullptr, nullptr));
  CHECK(WebPGetInfo(data, data_size, &w, &h));
  CHECK_EQ(w, 512);
  CHECK_EQ(h, 512);
}

namespace {

void DoBadCropParamsTest(const std::string& input_name, int crop_left,
                         int crop_top, int crop_width, int crop_height) {
  std::string webp;
  ReadImage(input_name, &webp);

  WebPDecoderConfig config;
  CHECK_EQ(WebPInitDecoderConfig(&config), 1);

  config.options.use_cropping = 1;
  config.options.crop_left = crop_left;
  config.options.crop_top = crop_top;
  config.options.crop_width = crop_width;
  config.options.crop_height = crop_height;

  VP8StatusCode status = WebPDecode(
      reinterpret_cast<const uint8_t*>(webp.data()), webp.size(), &config);
  const bool ok = (status == VP8_STATUS_INVALID_PARAM);
  CHECK(ok) << input_name << " " << crop_left << " " << crop_top << " "
            << crop_width << " " << crop_height;
  WebPFreeDecBuffer(&config.output);
}

}  // namespace

TEST(WebPLossless, TestBadCropParams) {
  static constexpr struct {
    int left;
    int top;
    int width;
    int height;
  } kBadCropParams[] = {
      {-1, 10, 10, 10}, {10, -1, 10, 10},  {10, 10, 0, 10},
      {10, 10, 10, 0},  {10, 10, 503, 10}, {10, 10, 10, 503},
  };
  for (size_t i = 0; i < std::size(kBadCropParams); i++) {
    DoBadCropParamsTest("lossless_color_transform.webp", kBadCropParams[i].left,
                        kBadCropParams[i].top, kBadCropParams[i].width,
                        kBadCropParams[i].height);
  }
}
