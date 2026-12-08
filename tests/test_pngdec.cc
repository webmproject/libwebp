// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include "tests/test_pngdec.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>

#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "gtest/gtest.h"
#include "imageio/image_dec.h"
#include "imageio/imageio_util.h"
#include "imageio/metadata.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"

#define WEBP_HAVE_PNG
#define ReadPNG TestInternalReadPNG
#define ReadPngDimensions TestInternalReadPngDimensions
#include "imageio/pngdec.c"  // for HexStringToBytes()
#undef ReadPNG
#undef ReadPngDimensions

using testing::GetTestDataPath;

namespace {

inline size_t ExpectedRawSize(const std::string& hexstring) {
  return hexstring.length() / 2;
}

// Attempts HexStringToBytes() with characters in the range [start, end).
void CheckRangeForFailure(int start, int end) {
  for (int i = start; i < end; ++i) {
    char buf[3];
    memset(buf, i, sizeof(buf) - sizeof(buf[0]));
    buf[std::size(buf) - 1] = '\0';
    EXPECT_EQ(NULL, HexStringToBytes(buf, std::size(buf) / 2))
        << i << "[" << start << "," << end << ")";
  }
}

TEST(PNGDec, HexStringToBytes_ValidNoNewlines) {
  std::string hexstring;
  for (int i = 0; i < 256; ++i) hexstring += absl::StrFormat("%.2x", i);
  const uint8_t* const raw_data =
      HexStringToBytes(hexstring.c_str(), ExpectedRawSize(hexstring));
  ASSERT_TRUE(raw_data != NULL);
  for (int i = 0; i < 256; ++i) EXPECT_EQ(i, raw_data[i]);
  free(const_cast<uint8_t*>(raw_data));
}

TEST(PNGDec, HexStringToBytes_ValidWithNewlines) {
  const int kNewlineFrequency = 16;
  const int kNumNewlines = 256 / kNewlineFrequency;
  std::string hexstring;
  for (int i = 0; i < 256; ++i) {
    hexstring += absl::StrFormat("%.2x", i);
    if (((i + 1) % kNewlineFrequency) == 0) hexstring += '\n';
  }
  const uint8_t* const raw_data = HexStringToBytes(
      hexstring.c_str(), ExpectedRawSize(hexstring) - kNumNewlines / 2);
  ASSERT_TRUE(raw_data != NULL);
  for (int i = 0; i < 256; ++i) EXPECT_EQ(i, raw_data[i]);
  free(const_cast<uint8_t*>(raw_data));

  // Check if consecutive newlines are handled.
  for (int i = 2; i < 4; ++i) {
    hexstring = "aa";
    hexstring.append(i, '\n');
    hexstring += "BB";
    const uint8_t* const raw_data2 =
        HexStringToBytes(hexstring.c_str(), ExpectedRawSize(hexstring) - i / 2);
    SCOPED_TRACE(absl::StrFormat("Num newlines: %d", i));
    ASSERT_TRUE(raw_data2 != NULL);
    EXPECT_EQ(0xaa, raw_data2[0]);
    EXPECT_EQ(0xbb, raw_data2[1]);
    free(const_cast<uint8_t*>(raw_data2));
  }
}

TEST(PNGDec, HexStringToBytes_Invalid) {
  const char* kEmpty = "";
  EXPECT_EQ(NULL, HexStringToBytes(kEmpty, 1));
  const char* kShort = "7";
  EXPECT_EQ(NULL, HexStringToBytes(kShort, ExpectedRawSize(kShort) + 1));
  const char* kShort2 = "7af";
  EXPECT_EQ(NULL, HexStringToBytes(kShort2, ExpectedRawSize(kShort2) + 1));
  const char* kShort3 = "aa";
  EXPECT_EQ(NULL, HexStringToBytes(kShort3, ExpectedRawSize(kShort3) * 2));
  CheckRangeForFailure(0, '0');
  CheckRangeForFailure('9' + 1, 'A');
  CheckRangeForFailure('Z' + 1, 'a');
  CheckRangeForFailure('z' + 1, 256);
}

TEST(PNGDec, ProcessRawProfileBounds) {
  MetadataPayload payload;
  memset(&payload, 0, sizeof(payload));

  // Valid raw profile with 2 bytes ("aabb").
  const char kValidProfile[] = "\nexif\n       2\naabb\n";
  EXPECT_EQ(1,
            ProcessRawProfile(kValidProfile, strlen(kValidProfile), &payload));
  EXPECT_EQ(2u, payload.size);
  ASSERT_NE(nullptr, payload.bytes);
  EXPECT_EQ(0xaa, payload.bytes[0]);
  EXPECT_EQ(0xbb, payload.bytes[1]);
  MetadataPayloadDelete(&payload);

  // Claimed length larger than remaining profile_len must be rejected.
  const char kOversizedProfile[] = "\nexif\n2147483647\naabb\n";
  EXPECT_EQ(0, ProcessRawProfile(kOversizedProfile, strlen(kOversizedProfile),
                                 &payload));
  EXPECT_EQ(nullptr, payload.bytes);

  // Non-positive length must be rejected.
  const char kZeroProfile[] = "\nexif\n       0\n\n";
  EXPECT_EQ(0, ProcessRawProfile(kZeroProfile, strlen(kZeroProfile), &payload));
  const char kNegProfile[] = "\nexif\n      -2\naabb\n";
  EXPECT_EQ(0, ProcessRawProfile(kNegProfile, strlen(kNegProfile), &payload));
}

TEST(PNGDec, MetadataExtraction) {
  static constexpr PngMetadataTestCase kFiles[] = {
      {"test_exif_xmp.png", {150, 0, 389}},
  };
  RunPngMetadataExtractionTests(kFiles, std::size(kFiles));
}

// The test image circle-trns-before-plte.png is of color type 2 and has a tRNS
// chunk before a PLTE chunk. The PNG specification version 1.2 says:
//   When present, the tRNS chunk must precede the first IDAT chunk, and must
//   follow the PLTE chunk, if any.
// So libpng 1.6.46 or older ignores the tRNS chunk and the decoded output has
// no alpha. The behavior changed starting with libpng 1.6.47 (the decoded image
// has alpha).
TEST(PNGDec, ColorType2TrnsBeforePlte) {
  const char* const basename = "circle-trns-before-plte.png";
  const std::string filename = GetTestDataPath(basename);
  SCOPED_TRACE(absl::StrCat("PNG file: ", basename));
  WebPPicture picture;
  EXPECT_TRUE(WebPPictureInit(&picture));
  ASSERT_EQ(picture.use_argb, 0);

  Metadata metadata;
  MetadataInit(&metadata);
  const uint8_t* data = nullptr;
  size_t data_size = 0;
  ASSERT_TRUE(ImgIoUtilReadFile(filename.c_str(), &data, &data_size));
  WebPImageReader reader = WebPGetImageReader(WEBP_PNG_FORMAT);
  EXPECT_TRUE(reader(data, data_size, &picture, 1, &metadata));
  WebPFree(reinterpret_cast<void*>(const_cast<uint8_t*>(data)));

  MetadataFree(&metadata);
  WebPPictureFree(&picture);
}

// The test image circle-trns-after-plte.png is of color type 2 and has a tRNS
// chunk after a PLTE chunk. It is a valid image.
TEST(PNGDec, ColorType2TrnsAfterPlte) {
  const char* const basename = "circle-trns-after-plte.png";
  const std::string filename = GetTestDataPath(basename);
  SCOPED_TRACE(absl::StrCat("PNG file: ", basename));
  WebPPicture picture;
  EXPECT_TRUE(WebPPictureInit(&picture));
  ASSERT_EQ(picture.use_argb, 0);

  Metadata metadata;
  MetadataInit(&metadata);
  const uint8_t* data = nullptr;
  size_t data_size = 0;
  ASSERT_TRUE(ImgIoUtilReadFile(filename.c_str(), &data, &data_size));
  WebPImageReader reader = WebPGetImageReader(WEBP_PNG_FORMAT);
  EXPECT_TRUE(reader(data, data_size, &picture, 1, &metadata));
  WebPFree(reinterpret_cast<void*>(const_cast<uint8_t*>(data)));
  // Make sure we imported alpha (from the tRNS chunk).
  EXPECT_NE(picture.a, nullptr);

  MetadataFree(&metadata);
  WebPPictureFree(&picture);
}

}  // namespace
