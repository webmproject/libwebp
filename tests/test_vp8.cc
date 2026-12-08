// Copyright 2010 Google Inc.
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
//  unittest for vp8 decoding.

#include "tests/test_vp8.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dec/vp8_dec.h"
#include "src/dec/vp8i_dec.h"
#include "src/dsp/cpu.h"
#include "src/dsp/dsp.h"
#include "src/webp/decode.h"
#include "src/webp/format_constants.h"
#include "tests/file_utils.h"

ABSL_FLAG(int32_t, num_tests, 10,
          "how many corruption tests should be performed.");

TEST(VP8, TestAPIError) {  // test API errors
  VP8Decoder* const dec = VP8New();
  VP8Io io;
  CHECK(VP8InitIo(NULL));               // shouldn't crash
  CHECK(!VP8InitIoInternal(&io, -32));  // bad version
  CHECK(VP8InitIo(&io));

  CHECK(!strcmp(VP8StatusMessage(NULL), "no object"));
  CHECK(!strcmp(VP8StatusMessage(dec), "OK"));
  CHECK_EQ(VP8GetHeaders(NULL, NULL), 0);
  CHECK_EQ(VP8GetHeaders(dec, NULL), 0);
  CHECK_EQ(VP8Decode(NULL, NULL), 0);
  CHECK_EQ(VP8Decode(dec, NULL), 0);
  CHECK_EQ(VP8Decode(NULL, &io), 0);
  CHECK_EQ(VP8Status(NULL), VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(VP8GetHeaders(dec, &io), 0);
  CHECK_EQ(VP8Decode(dec, NULL), 0);
  EXPECT_NO_FATAL_FAILURE(VP8Clear(NULL));   // shouldn't crash
  EXPECT_NO_FATAL_FAILURE(VP8Delete(NULL));  // shouldn't crash
  VP8Delete(dec);
  // Test version number
  EXPECT_EQ(WebPGetDecoderVersion(),
            (DEC_MAJ_VERSION << 16) | (DEC_MIN_VERSION << 8) | DEC_REV_VERSION)
      << "Bad version number returned";
}

namespace {

void TestHeader(const uint8_t* header, size_t size, bool info_ok) {
  int w, h;
  VP8Io io;
  CHECK(VP8InitIo(&io));
  io.data = header;
  io.data_size = size;
  CHECK_EQ(WebPGetInfo(io.data, io.data_size, &w, &h), info_ok);
  VP8Decoder* const dec = VP8New();
  CHECK(!ParseWebPAndVP8Headers(dec, &io, 0));
  VP8Delete(dec);
}

}  // namespace

TEST(VP8, TestBadHeaders) {  // test wrong headers
  // Test bad headers (they need to be 30 bytes at least, note)
  const int kHeader = 32;  // 30 bytes header + 2 bytes for the boolean decoder.
  const int kHeaderVp8x = 62;  // 60 bytes header + 2 bytes for boolean decoder.
  static const uint8_t kBadHeader1[kHeader] =  // bad signature #1
      {'R', 'I', 'F', 'G'};
  static const uint8_t kBadHeader2[kHeader - 10] =  // header too short
      {'R', 'I', 'F', 'F'};
  static const uint8_t kBadHeader3[kHeader] =  // bad signature #2
      {'R', 'I', 'F', 'F', 30, 0, 0, 0, 'W', 'E', 'B', 'B'};
  static const uint8_t kBadHeader4[kHeader] =  // bad riff size (11)
      {'R', 'I', 'F', 'F', 11, 0, 0, 0, 'W', 'E', 'B', 'P'};
  static const uint8_t kBadHeader5[kHeader] =  // bad compression tag
      {'R', 'I', 'F', 'F', 12, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'Q', '8', ' '};
  static const uint8_t kBadHeader6[kHeader] =  // invalid chunk size
      {'R', 'I', 'F', 'F', 30,  0,   0,   0, 'W', 'E',
       'B', 'P', 'V', 'P', '8', ' ', 128, 0, 0,   0};
  static const uint8_t kBadHeader7[kHeader] =  // not a keyframe
      {'R', 'I', 'F',          'F',  32,   0,    0,    0,   'W',
       'E', 'B', 'P',          'V',  'P',  '8',  ' ',  8,   0,
       0,   0,   1 | (1 << 4), 0x00, 0x00, 0x9d, 0x01, 0x2a};
  static const uint8_t kBadHeader8[kHeader] =  // invalid profile (4)
      {'R',  'I',  'F',  'F',  32,  0,   0,
       0,    'W',  'E',  'B',  'P', 'V', 'P',
       '8',  ' ',  8,    0,    0,   0,   (4 << 1) | (1 << 4),
       0x00, 0x00, 0x9d, 0x01, 0x2a};
  static const uint8_t kBadHeader9[kHeader] =  // invisible frame
      {'R', 'I', 'F', 'F', 32, 0, 0, 0,        'W',  'E',  'B',  'P',  'V',
       'P', '8', ' ', 8,   0,  0, 0, (0 << 4), 0x00, 0x00, 0x9d, 0x01, 0x2a};
  static const uint8_t kBadHeader10[kHeader] =  // Bad sync code
      {'R', 'I', 'F', 'F', 32, 0, 0, 0,        'W',  'E',  'B',  'P',  'V',
       'P', '8', ' ', 8,   0,  0, 0, (1 << 4), 0x00, 0x00, 0x9d, 0x80, 0x2a};
  static const uint8_t kBadHeader11[kHeader] =  // overflow partition #0
      {'R', 'I', 'F', 'F', 32, 0, 0, 0,        'W',  'E',  'B',  'P',  'V',
       'P', '8', ' ', 8,   0,  0, 0, (1 << 4), 0xff, 0x00, 0x9d, 0x01, 0x2a};
  static const uint8_t kBadHeader12[kHeader] =  // header too short
      {'R',  'I',  'F',  'F',  32,   0,    0,
       0,    'W',  'E',  'B',  'P',  'V',  'P',
       '8',  ' ',  8,    0,    0,    0,    (3 << 5) | (1 << 4),
       0x00, 0x00, 0x9d, 0x01, 0x2a, 0x40, 0x00,
       0x20, 0x00};

  // clang-format off
  static const uint8_t kBadHeader13[kHeaderVp8x] =  // Valid Header.
      {'R', 'I', 'F', 'F', 60, 0, 0, 0, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0, 0, 0, 12, 0, 0, 0, 0x3f, 0, 0,
       0x1f, 0, 0,
       'I', 'C', 'C', 'P', 4, 0, 0, 0, 0xde, 0xad, 0xbe, 0xaf,
       'V', 'P', '8', ' ', 8, 0, 0, 0, (3 << 5) | (1 << 4), 0x00, 0x00, 0x9d,
       0x01, 0x2a, 0x40, 0x00, 0x20, 0x00};

  static const uint8_t kBadHeader14[kHeaderVp8x - 12] =  // Valid VP8X Header.
      {'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0, 0, 0, 12, 0, 0, 0, 0x3f, 0, 0,
       0x1f, 0, 0,
       'I', 'C', 'C', 'P', 4, 0, 0, 0, 0xde, 0xad, 0xbe, 0xaf,
       'V', 'P', '8', ' ', 8, 0, 0, 0, (3 << 5) | (1 << 4), 0x00, 0x00, 0x9d,
       0x01, 0x2a, 0x40, 0x00, 0x20, 0x00};

  static const uint8_t kBadHeader15[kHeaderVp8x] =  // Wrong VP8X Chunk size.
      {'R', 'I', 'F', 'F', 32, 0, 0, 0, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE - 4, 0, 0, 0, 12, 0, 0, 0, 0x3f, 0,
       0, 0x1f, 0, 0,
       'I', 'C', 'C', 'P', 4, 0, 0, 0, 0xde, 0xad, 0xbe, 0xaf,
       'V', 'P', '8', ' ', 8, 0, 0, 0, (3 << 5) | (1 << 4), 0x00, 0x00, 0x9d,
       0x01, 0x2a, 0x40, 0x00, 0x20, 0x00};

  static const uint8_t kBadHeader16[kHeaderVp8x - 38] =  // Partial VP8X Header.
      {'R', 'I', 'F', 'F', 32, 0, 0, 0, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0, 0, 0, 12, 0, 0, 0};

  static const uint8_t kBadHeader17[] =  // VP8X dimension overflow.
      {'R', 'I', 'F', 'F', 6, 2, 0, 0, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0, 0, 0, 12, 0, 0, 0,
       0, 0, 1, 0, 0, 1,  // super-large area
       'V', 'P', '8', ' ', 8, 0, 0, 0, (3 << 5) | (1 << 4), 0x00, 0x00, 0x9d,
       0x01, 0x2a, 0x40, 0x00, 0x20, 0x00};

  static const uint8_t kBadHeader18[] =  // Canvas width mismatch
      {'R', 'I', 'F', 'F', 6, 2, 0, 0, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0, 0, 0, 12, 0, 0, 0,
       99, 0, 0, 99, 0, 0,  // <- 100 x 100 canvas
       'V', 'P', '8', ' ', 8, 0, 0, 0, (3 << 5) | (1 << 4), 0x00, 0x00, 0x9d,
       0x01, 0x2a, 99, 0, 100, 0};  // 99 x 100 image

  static const uint8_t kBadHeader19[] =  // Canvas height mismatch
      {'R', 'I', 'F', 'F', 6, 2, 0, 0, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0, 0, 0, 12, 0, 0, 0,
       99, 0, 0, 99, 0, 0,  // <- 100 x 100 canvas
       'V', 'P', '8', ' ', 8, 0, 0, 0, (3 << 5) | (1 << 4), 0x00, 0x00, 0x9d,
       0x01, 0x2a, 100, 0, 99, 0};  // 100 x 99 image
  // clang-format on

  TestHeader(kBadHeader1, sizeof(kBadHeader1), false);
  TestHeader(kBadHeader2, sizeof(kBadHeader2), false);
  TestHeader(kBadHeader3, sizeof(kBadHeader3), false);
  TestHeader(kBadHeader4, sizeof(kBadHeader4), false);
  TestHeader(kBadHeader5, sizeof(kBadHeader5), false);
  TestHeader(kBadHeader6, sizeof(kBadHeader6), false);
  TestHeader(kBadHeader7, sizeof(kBadHeader7), false);
  TestHeader(kBadHeader8, sizeof(kBadHeader8), false);
  TestHeader(kBadHeader9, sizeof(kBadHeader9), false);
  TestHeader(kBadHeader10, sizeof(kBadHeader10), false);
  TestHeader(kBadHeader11, sizeof(kBadHeader11), false);
  TestHeader(kBadHeader12, sizeof(kBadHeader12), true);
  TestHeader(kBadHeader13, sizeof(kBadHeader13), true);
  TestHeader(kBadHeader14, sizeof(kBadHeader14), false);
  TestHeader(kBadHeader15, sizeof(kBadHeader15), false);
  TestHeader(kBadHeader16, sizeof(kBadHeader16), false);
  TestHeader(kBadHeader17, sizeof(kBadHeader17), false);
  TestHeader(kBadHeader18, sizeof(kBadHeader18), false);
  TestHeader(kBadHeader19, sizeof(kBadHeader19), false);
}

TEST(VP8, TestBogusHeader) {
  std::string webp;
  testing::ReadTestFileToStringOrDie("small_31x13.webp", &webp);
  uint8_t* const data = reinterpret_cast<uint8_t*>(&webp[0]);
  const int size0 = (data[20] >> 5) | (data[21] << 3) | (data[22] << 11);
  const int max_chunk_size = webp.size() - 20;
  for (int size = 0; size <= webp.size(); ++size) {
    // fabricate a bogus shortened header
    data[20] = ((size & 7) << 5) | (1 << 4);
    data[21] = ((size >> 3) & 0xff);
    data[22] = ((size >> 11) & 0xff);
    int w, h;
    VP8Io io;
    CHECK(VP8InitIo(&io));
    io.data = data;
    io.data_size = webp.size();
    CHECK_EQ(WebPGetInfo(io.data, io.data_size, &w, &h),
             (size < max_chunk_size))
        << "GetInfo should fail if size >= max_chunk_size";
    VP8Decoder* const dec = VP8New();
    // size0 is the only acceptable value for partition#0 size.
    // Anything else should trigger a decoding error.
    CHECK_EQ(ParseWebPAndVP8Headers(dec, &io, 1), (size == size0));
    VP8Clear(dec);
    CHECK_EQ(VP8Decode(dec, &io), (size == size0));
    VP8Delete(dec);
  }
}

//-----------------------------------------------------------------------------

static constexpr DecodingTestCase kDecodingTestCases[] = {
    {"bug3.webp", 95, 95},
    {"very_short.webp", 63, 66},

    {"lossy_extreme_probabilities.webp", 800, 534},
    {"lossy_q0_f100.webp", 128, 128},

    {"small_31x13.webp", 31, 13},
    {"small_13x1.webp", 13, 1},
    {"small_1x1.webp", 1, 1},
    {"small_1x13.webp", 1, 13},

    {"examples/test.webp", 128, 128},
    {"test.webp", 128, 128},
    {"icc_xmp_ex.webp", 500, 260},

    {"vp80-00-comprehensive-001.webp", 176, 144},
    {"vp80-00-comprehensive-002.webp", 176, 144},
    {"vp80-00-comprehensive-003.webp", 176, 144},
    {"vp80-00-comprehensive-004.webp", 176, 144},
    {"vp80-00-comprehensive-005.webp", 176, 144},
    {"vp80-00-comprehensive-006.webp", 175, 143},
    {"vp80-00-comprehensive-007.webp", 176, 144},
    {"vp80-00-comprehensive-008.webp", 1432, 888},
    {"vp80-00-comprehensive-009.webp", 176, 144},
    {"vp80-00-comprehensive-010.webp", 320, 240},
    {"vp80-00-comprehensive-011.webp", 176, 144},
    {"vp80-00-comprehensive-012.webp", 176, 144},
    {"vp80-00-comprehensive-013.webp", 176, 144},
    {"vp80-00-comprehensive-014.webp", 175, 143},
    {"vp80-00-comprehensive-015.webp", 320, 240},
    {"vp80-00-comprehensive-016.webp", 176, 144},
    {"vp80-00-comprehensive-017.webp", 176, 144},
    {"vp80-01-intra-1400.webp", 176, 144},
    {"vp80-01-intra-1411.webp", 96, 96},
    {"vp80-01-intra-1416.webp", 176, 144},
    {"vp80-01-intra-1417.webp", 176, 144},
    {"vp80-02-inter-1402.webp", 176, 144},
    {"vp80-02-inter-1412.webp", 96, 96},
    {"vp80-02-inter-1418.webp", 200, 200},
    {"vp80-02-inter-1424.webp", 176, 144},
    {"vp80-03-segmentation-1401.webp", 176, 144},
    {"vp80-03-segmentation-1403.webp", 176, 144},
    {"vp80-03-segmentation-1407.webp", 352, 288},
    {"vp80-03-segmentation-1408.webp", 352, 288},
    {"vp80-03-segmentation-1409.webp", 352, 288},
    {"vp80-03-segmentation-1410.webp", 352, 288},
    {"vp80-03-segmentation-1413.webp", 96, 96},
    {"vp80-03-segmentation-1414.webp", 320, 240},
    {"vp80-03-segmentation-1415.webp", 320, 240},
    {"vp80-03-segmentation-1425.webp", 176, 144},
    {"vp80-03-segmentation-1426.webp", 352, 288},
    {"vp80-03-segmentation-1427.webp", 352, 288},
    {"vp80-03-segmentation-1432.webp", 352, 288},
    {"vp80-03-segmentation-1435.webp", 352, 288},
    {"vp80-03-segmentation-1436.webp", 352, 288},
    {"vp80-03-segmentation-1437.webp", 352, 288},
    {"vp80-03-segmentation-1441.webp", 352, 288},
    {"vp80-03-segmentation-1442.webp", 352, 288},
    {"vp80-04-partitions-1404.webp", 176, 144},
    {"vp80-04-partitions-1405.webp", 176, 144},
    {"vp80-04-partitions-1406.webp", 176, 144},
    {"vp80-05-sharpness-1428.webp", 352, 288},
    {"vp80-05-sharpness-1429.webp", 352, 288},
    {"vp80-05-sharpness-1430.webp", 352, 288},
    {"vp80-05-sharpness-1431.webp", 352, 288},
    {"vp80-05-sharpness-1433.webp", 352, 288},
    {"vp80-05-sharpness-1434.webp", 352, 288},
    {"vp80-05-sharpness-1438.webp", 352, 288},
    {"vp80-05-sharpness-1439.webp", 352, 288},
    {"vp80-05-sharpness-1440.webp", 352, 288},
    {"vp80-05-sharpness-1443.webp", 1920, 96}};

TEST_P(DecodingTest, TestDecoding) { RunDecodingTest(GetParam()); }

INSTANTIATE_TEST_SUITE_P(DecodingTestInstantiation, DecodingTest,
                         ::testing::ValuesIn(kDecodingTestCases));

//-----------------------------------------------------------------------------

static constexpr CorruptionTestCase kCorruptionTestCases[] = {
    {"bug3.webp"},
    {"lossy_extreme_probabilities.webp"},
    {"lossy_q0_f100.webp"},
    {"small_31x13.webp"},
    {"small_1x13.webp"},
    {"small_13x1.webp"},
    {"small_1x1.webp"},
    {"very_short.webp"},

    {"examples/test.webp"},
    {"test.webp"},
    {"icc_xmp_ex.webp"},

    {"vp80-00-comprehensive-001.webp"},
    {"vp80-00-comprehensive-002.webp"},
    {"vp80-00-comprehensive-003.webp"},
    {"vp80-00-comprehensive-004.webp"},
    {"vp80-00-comprehensive-005.webp"},
    {"vp80-00-comprehensive-006.webp"},
    {"vp80-00-comprehensive-007.webp"},
    {"vp80-00-comprehensive-008.webp"},
    {"vp80-00-comprehensive-009.webp"},
    {"vp80-00-comprehensive-010.webp"},
    {"vp80-00-comprehensive-011.webp"},
    {"vp80-00-comprehensive-012.webp"},
    {"vp80-00-comprehensive-013.webp"},
    {"vp80-00-comprehensive-014.webp"},
    {"vp80-00-comprehensive-015.webp"},
    {"vp80-00-comprehensive-016.webp"},
    {"vp80-00-comprehensive-017.webp"},
    {"vp80-01-intra-1400.webp"},
    {"vp80-01-intra-1411.webp"},
    {"vp80-01-intra-1416.webp"},
    {"vp80-01-intra-1417.webp"},
    {"vp80-02-inter-1402.webp"},
    {"vp80-02-inter-1412.webp"},
    {"vp80-02-inter-1418.webp"},
    {"vp80-02-inter-1424.webp"},
    {"vp80-03-segmentation-1401.webp"},
    {"vp80-03-segmentation-1403.webp"},
    {"vp80-03-segmentation-1407.webp"},
    {"vp80-03-segmentation-1408.webp"},
    {"vp80-03-segmentation-1409.webp"},
    {"vp80-03-segmentation-1410.webp"},
    {"vp80-03-segmentation-1413.webp"},
    {"vp80-03-segmentation-1414.webp"},
    {"vp80-03-segmentation-1415.webp"},
    {"vp80-03-segmentation-1425.webp"},
    {"vp80-03-segmentation-1426.webp"},
    {"vp80-03-segmentation-1427.webp"},
    {"vp80-03-segmentation-1432.webp"},
    {"vp80-03-segmentation-1435.webp"},
    {"vp80-03-segmentation-1436.webp"},
    {"vp80-03-segmentation-1437.webp"},
    {"vp80-03-segmentation-1441.webp"},
    {"vp80-03-segmentation-1442.webp"},
    {"vp80-04-partitions-1404.webp"},
    {"vp80-04-partitions-1405.webp"},
    {"vp80-04-partitions-1406.webp"},
    {"vp80-05-sharpness-1428.webp"},
    {"vp80-05-sharpness-1429.webp"},
    {"vp80-05-sharpness-1430.webp"},
    {"vp80-05-sharpness-1431.webp"},
    {"vp80-05-sharpness-1433.webp"},
    {"vp80-05-sharpness-1434.webp"},
    {"vp80-05-sharpness-1438.webp"},
    {"vp80-05-sharpness-1439.webp"},
    {"vp80-05-sharpness-1440.webp"},
    {"vp80-05-sharpness-1443.webp"}};

TEST_P(CorruptionTest, TestCorruption) {
  RunCorruptionTest(dec_, GetParam(), absl::GetFlag(FLAGS_num_tests));
}

INSTANTIATE_TEST_SUITE_P(CorruptionTestInstantiation, CorruptionTest,
                         ::testing::ValuesIn(kCorruptionTestCases));

//-----------------------------------------------------------------------------

TEST(VP8, TestBug383) {
  // repro code from https://bugs.chromium.org/p/webp/issues/detail?id=383
  const uint8_t data[] = {0x2f, 0xff, 0xff, 0x00, 0x00, 0xc8,
                          0xc8, 0x32, 0x2e, 0x49, 0x2f, 0x43};
  const size_t size = sizeof(data);
  int w, h;
  CHECK(WebPGetInfo(data, size, &w, &h));
  const int stride = 3 * w;
  const size_t buf_size = stride * h - 1;  // too short!
  std::unique_ptr<uint8_t[]> buf(new uint8_t[buf_size]);
  CHECK(!WebPDecodeRGBInto(data, size, buf.get(), buf_size, stride));
}

//-----------------------------------------------------------------------------

extern "C" VP8CPUInfo VP8GetCPUInfo;

TEST(VP8, TestIDCT) {
  const int16_t test1[16] = {-1968, 0, 393, -131, 131, 393, -131, 131,
                             -262,  0, 0,   0,    0,   0,   0,    131};
  uint8_t dst[4 * BPS];
  const VP8CPUInfo saved_cpu_info = VP8GetCPUInfo;
  for (VP8CPUInfo cpu_info : {saved_cpu_info, static_cast<VP8CPUInfo>(NULL)}) {
    VP8GetCPUInfo = cpu_info;
    VP8DspInit();
    memset(dst, 131, sizeof(dst));
    VP8Transform(test1, dst, 0);

    for (int16_t val :
         {static_cast<int16_t>(-0x8000), static_cast<int16_t>(0x7fff)}) {
      int16_t coeffs[32];
      for (int i = 0; i < 32; ++i) coeffs[i] = val;
      memset(dst, 128, sizeof(dst));
      VP8Transform(coeffs, dst, 0);
      VP8Transform(coeffs, dst, 1);
    }

    absl::BitGen rnd;
    for (int n = 0; n < absl::GetFlag(FLAGS_num_tests) * 100; ++n) {
      int16_t coeffs[32];
      for (int i = 0; i < 32; ++i) {
        coeffs[i] = absl::Uniform<int32_t>(rnd, 0, 1) ? -2048 : 2047;
      }
      for (int i = 0; i < 4 * BPS; ++i) {
        dst[i] = (n & 1) ? 0 : 255;  // try extremal values alternately
      }
      // we should still be alive after this call
      VP8Transform(coeffs, dst, !!(n & 1));
    }
  }
  VP8GetCPUInfo = saved_cpu_info;
  VP8DspInit();
}

TEST(VP8, DecodeCorruptedLossyLargeCoeffs) {
  static constexpr uint8_t kCorruptedVp8[] = {
      0x50, 0x05, 0x00, 0x9d, 0x01, 0x2a, 0x35, 0x40, 0x60, 0x02, 0x59,
      0xb0, 0xf8, 0x5d, 0x2e, 0x20, 0x9d, 0xa2, 0x67, 0x61, 0x61, 0x61,
      0x61, 0x50, 0x05, 0x00, 0x9d, 0x01, 0x2a, 0x03, 0x40, 0x60, 0x73,
      0x65, 0x63, 0x74, 0x69, 0x6f, 0x6e, 0x5f, 0x58, 0x4d, 0x50, 0x3d,
      0x22, 0x58, 0x4d, 0x50, 0x20, 0x22, 0x02, 0x59, 0xb0, 0xf8, 0x5d,
      0x2e, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff,
      0xff, 0x00, 0x0d, 0x0d, 0x45, 0x58, 0x49, 0x46, 0x0d, 0x0d, 0x0d,
      0x0d, 0x0d, 0x0d, 0x29, 0xd2, 0x02, 0xf8, 0x42, 0x50, 0x17, 0x5d,
      0x00, 0x00, 0xf7, 0x00, 0x00, 0xff, 0xff, 0xff, 0xe4, 0x00, 0x61,
      0x20, 0x61, 0x00, 0x65, 0x5b, 0x17, 0x00, 0x65, 0x5b, 0x17,
  };
  const VP8CPUInfo saved_cpu_info = VP8GetCPUInfo;
  for (VP8CPUInfo cpu_info : {saved_cpu_info, static_cast<VP8CPUInfo>(NULL)}) {
    VP8GetCPUInfo = cpu_info;
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.options.no_fancy_upsampling = 1;
    config.options.use_cropping = 1;
    config.options.crop_left = 9;
    config.options.crop_top = 6;
    config.options.crop_width = 10;
    config.options.crop_height = 7;
    config.options.use_threads = 1;
    config.options.dithering_strength = 84;
    config.options.alpha_dithering_strength = 33;
    EXPECT_EQ(WebPDecode(kCorruptedVp8, sizeof(kCorruptedVp8), &config),
              VP8_STATUS_OK);
    WebPFreeDecBuffer(&config.output);
  }
  VP8GetCPUInfo = saved_cpu_info;
  VP8DspInit();
}

//-----------------------------------------------------------------------------

static constexpr CrasherTestCase kCrasherTestCases[] = {
    {"very_short.webp", true, false},
    {"invalid_truncated_riff.webp", false, false},
};

TEST_P(CrasherTest, TestCrasher) { RunCrasherTest(dec_, GetParam()); }

INSTANTIATE_TEST_SUITE_P(CrasherTestInstantiation, CrasherTest,
                         ::testing::ValuesIn(kCrasherTestCases));

//-----------------------------------------------------------------------------

static constexpr TruncationTestCase kTruncationTestCases[] = {
    {"small_31x13.webp", true},
    {"bug3.webp", true},
    {"very_short.webp", true},
    {"icc_xmp_ex.webp", false},
};

TEST_P(TruncationTest, TestTruncation) { RunTruncationTest(dec_, GetParam()); }

INSTANTIATE_TEST_SUITE_P(TruncationTestInstantiation, TruncationTest,
                         ::testing::ValuesIn(kTruncationTestCases));

//-----------------------------------------------------------------------------

static constexpr PutAbortTestCase kPutAbortTestCases[] = {
    {"examples/test.webp"},
    {"test.webp"},
    {"icc_xmp_ex.webp"},
    {"vp80-00-comprehensive-001.webp"},
};

TEST_P(PutAbortTest, TestPutAbort) { RunPutAbortTest(dec_, GetParam()); }

INSTANTIATE_TEST_SUITE_P(PutAbortTestInstantiation, PutAbortTest,
                         ::testing::ValuesIn(kPutAbortTestCases));

//-----------------------------------------------------------------------------

namespace {

struct CompareEquivalentTestCase {
  const char* input_name;
  const char* ref_input_name;
};

static constexpr CompareEquivalentTestCase kCompareEquivalentTestCases[] = {
    {"test.webp", "examples/test.webp"},
    {"vp80-00-comprehensive-004.webp", "vp80-00-comprehensive-001.webp"},
    {"vp80-00-comprehensive-011.webp", "vp80-00-comprehensive-001.webp"},
    {"vp80-00-comprehensive-017.webp", "vp80-00-comprehensive-016.webp"},
    {"vp80-02-inter-1402.webp", "vp80-01-intra-1400.webp"},
    {"vp80-03-segmentation-1401.webp", "vp80-01-intra-1400.webp"},
    {"vp80-03-segmentation-1403.webp", "vp80-01-intra-1400.webp"},
    {"vp80-04-partitions-1404.webp", "vp80-01-intra-1400.webp"},
    {"vp80-04-partitions-1405.webp", "vp80-01-intra-1400.webp"},
    {"vp80-04-partitions-1406.webp", "vp80-01-intra-1400.webp"},
    {"vp80-02-inter-1412.webp", "vp80-01-intra-1411.webp"},
    {"vp80-03-segmentation-1413.webp", "vp80-01-intra-1411.webp"},
    {"vp80-03-segmentation-1408.webp", "vp80-03-segmentation-1407.webp"},
    {"vp80-03-segmentation-1409.webp", "vp80-03-segmentation-1407.webp"},
    {"vp80-03-segmentation-1410.webp", "vp80-03-segmentation-1407.webp"},
    {"vp80-03-segmentation-1415.webp", "vp80-03-segmentation-1414.webp"},
    {"vp80-05-sharpness-1433.webp", "vp80-03-segmentation-1436.webp"},
    {"vp80-05-sharpness-1440.webp", "vp80-03-segmentation-1436.webp"},
};

class CompareEquivalentTest
    : public ::testing::TestWithParam<CompareEquivalentTestCase> {
 public:
  static VP8Decoder* dec_;
  static void SetUpTestSuite() { dec_ = VP8New(); }
  static void TearDownTestSuite() {
    VP8Delete(dec_);
    dec_ = nullptr;
  }
};
VP8Decoder* CompareEquivalentTest::dec_ = nullptr;

TEST_P(CompareEquivalentTest, TestCompareEquivalent) {
  const CompareEquivalentTestCase& test_case = GetParam();
  VP8Io io, ref_io;
  Params p, ref_p;
  DecodeVP8WithCustomIo(dec_, test_case.input_name, /*omit_filtering=*/false,
                        &io, &p);
  DecodeVP8WithCustomIo(dec_, test_case.ref_input_name,
                        /*omit_filtering=*/false, &ref_io, &ref_p);
  ASSERT_EQ(io.width, ref_io.width);
  ASSERT_EQ(io.height, ref_io.height);
  EXPECT_EQ(p.out, ref_p.out)
      << "Decoded YUV output for " << test_case.input_name << " doesn't match "
      << test_case.ref_input_name;
}

INSTANTIATE_TEST_SUITE_P(CompareEquivalentTestInstantiation,
                         CompareEquivalentTest,
                         ::testing::ValuesIn(kCompareEquivalentTestCases));

}  // namespace
