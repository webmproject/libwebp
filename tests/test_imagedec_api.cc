// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for imageio/dec API.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "imageio/image_dec.h"
#include "imageio/imageio_util.h"
#include "imageio/metadata.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"

namespace {

#ifndef __has_attribute
#define __has_attribute(x) 0
#endif

#if defined(__clang__) && __has_attribute(no_sanitize)
// The invalid load is intentional to test the behavior of WebPGetImageReader().
#define WEBP_NO_INVALID_ENUM_LOAD_CHECK __attribute__((no_sanitize("enum")))
#else
#define WEBP_NO_INVALID_ENUM_LOAD_CHECK
#endif

// Valid 16x16 baseline RGB JPEG image.
constexpr uint8_t kMinimalJpeg[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01,
    0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0xff, 0xdb, 0x00, 0x43,
    0x00, 0x08, 0x06, 0x06, 0x07, 0x06, 0x05, 0x08, 0x07, 0x07, 0x07, 0x09,
    0x09, 0x08, 0x0a, 0x0c, 0x14, 0x0d, 0x0c, 0x0b, 0x0b, 0x0c, 0x19, 0x12,
    0x13, 0x0f, 0x14, 0x1d, 0x1a, 0x1f, 0x1e, 0x1d, 0x1a, 0x1c, 0x1c, 0x20,
    0x24, 0x2e, 0x27, 0x20, 0x22, 0x2c, 0x23, 0x1c, 0x1c, 0x28, 0x37, 0x29,
    0x2c, 0x30, 0x31, 0x34, 0x34, 0x34, 0x1f, 0x27, 0x39, 0x3d, 0x38, 0x32,
    0x3c, 0x2e, 0x33, 0x34, 0x32, 0xff, 0xdb, 0x00, 0x43, 0x01, 0x09, 0x09,
    0x09, 0x0c, 0x0b, 0x0c, 0x18, 0x0d, 0x0d, 0x18, 0x32, 0x21, 0x1c, 0x21,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x10, 0x00, 0x10, 0x03,
    0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xc4, 0x00,
    0x15, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x07, 0xff, 0xc4, 0x00, 0x18,
    0x10, 0x01, 0x00, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x22, 0x31, 0xa1, 0xff, 0xc4,
    0x00, 0x14, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xc4, 0x00, 0x18,
    0x11, 0x00, 0x03, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x05, 0x21, 0x31, 0xff, 0xda,
    0x00, 0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00,
    0x9b, 0x9c, 0x06, 0x52, 0x2e, 0x38, 0x0c, 0xa7, 0x22, 0x43, 0x80, 0xca,
    0x72, 0x2e, 0x38, 0x0c, 0xa4, 0x29, 0xa2, 0x0d, 0xee, 0x69, 0xff, 0xd9,
};

// Valid 2x2 uncompressed RGB little-endian TIFF image.
constexpr uint8_t kMinimalTiff[] = {
    0x49, 0x49, 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00,  // Header, IFD @ 8
    0x0a, 0x00,                                      // 10 IFD entries
    0x00, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x01, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x02, 0x01, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x86, 0x00, 0x00, 0x00,
    0x03, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x06, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x11, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x8c, 0x00, 0x00, 0x00,
    0x15, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x16, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x17, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00,
    0x1c, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,              // Next IFD = 0
    0x08, 0x00, 0x08, 0x00, 0x08, 0x00,  // BitsPerSample @ 0x86
    0xff, 0x00, 0x00, 0x00, 0xff, 0x00,  // 2x2 RGB pixels @ 0x8c
    0x00, 0x00, 0xff, 0xff, 0xff, 0xff,
};

bool IsFormatEnabled(const char* env_name) {
  const char* const val = std::getenv(env_name);
  return val == nullptr || std::string(val) != "0";
}

WEBP_NO_INVALID_ENUM_LOAD_CHECK void CheckReaderBehavior(
    WebPInputFileFormat format, absl::string_view label, const uint8_t* data,
    size_t data_size) {
  WebPImageReader reader = WebPGetImageReader(format);
  ASSERT_NE(reader, nullptr);

  for (int keep_alpha : {-1, 0, 1}) {
    WebPPicture picture;
    EXPECT_TRUE(WebPPictureInit(&picture));
    Metadata metadata;
    MetadataInit(&metadata);

    SCOPED_TRACE(absl::StrFormat("format: %d label: %s keep_alpha: %d",
                                 static_cast<int>(format), label, keep_alpha));

    EXPECT_FALSE(reader(nullptr, data_size, &picture, keep_alpha, &metadata));
    EXPECT_FALSE(reader(data, 0, &picture, keep_alpha, &metadata));
    EXPECT_FALSE(reader(data, data_size, nullptr, keep_alpha, &metadata));
    EXPECT_FALSE(reader(nullptr, 0, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(data, 0, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(nullptr, data_size, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(data, data_size, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(nullptr, 0, nullptr, keep_alpha, &metadata));
    EXPECT_FALSE(reader(nullptr, 0, &picture, keep_alpha, nullptr));
    EXPECT_FALSE(reader(nullptr, 0, &picture, keep_alpha, &metadata));

    switch (format) {
      case WEBP_JPEG_FORMAT:
      case WEBP_PNG_FORMAT:
      case WEBP_TIFF_FORMAT:
      case WEBP_WEBP_FORMAT:
      case WEBP_PNM_FORMAT:
        EXPECT_TRUE(reader(data, data_size, &picture, keep_alpha, &metadata));
        EXPECT_TRUE(reader(data, data_size, &picture, keep_alpha, nullptr));
        break;
      default:
        EXPECT_FALSE(reader(data, data_size, &picture, keep_alpha, &metadata));
        EXPECT_FALSE(reader(data, data_size, &picture, keep_alpha, nullptr));
        break;
    }

    MetadataFree(&metadata);
    WebPPictureFree(&picture);
  }
}

WEBP_NO_INVALID_ENUM_LOAD_CHECK void TestAPI() {
  const bool have_jpeg = IsFormatEnabled("WEBP_HAVE_JPEG");
  const bool have_png = IsFormatEnabled("WEBP_HAVE_PNG");
  const bool have_tiff = IsFormatEnabled("WEBP_HAVE_TIFF");

  if (have_jpeg) {
    CheckReaderBehavior(WEBP_JPEG_FORMAT, "synthetic.jpg", kMinimalJpeg,
                        sizeof(kMinimalJpeg));
  }
  if (have_tiff) {
    CheckReaderBehavior(WEBP_TIFF_FORMAT, "synthetic.tiff", kMinimalTiff,
                        sizeof(kMinimalTiff));
  }

  const struct {
    WebPInputFileFormat format;
    const char* file;
  } test_cases[] = {
      {WEBP_PNG_FORMAT, "test_exif_xmp.png"},
      {WEBP_WEBP_FORMAT, "icc_xmp_ex.webp"},
      {WEBP_PNM_FORMAT, "peak.pam"},
      {WEBP_PNM_FORMAT, "grid.pam"},
      {WEBP_UNSUPPORTED_FORMAT, "icc_xmp_ex.webp"},
      {static_cast<WebPInputFileFormat>(-10), "icc_xmp_ex.webp"},
  };

  for (const auto& test_case : test_cases) {
    if (test_case.format == WEBP_PNG_FORMAT && !have_png) continue;
    const std::string filename = testing::GetTestDataPath(test_case.file);
    const uint8_t* data = nullptr;
    size_t data_size = 0;
    ASSERT_TRUE(ImgIoUtilReadFile(filename.c_str(), &data, &data_size));
    CheckReaderBehavior(test_case.format, test_case.file, data, data_size);
    WebPFree(const_cast<uint8_t*>(data));
  }
}

TEST(ImageDec, TestAPI) { TestAPI(); }

TEST(ImageDec, PNMCommentHandling) {
  WebPImageReader reader = WebPGetImageReader(WEBP_PNM_FORMAT);
  ASSERT_NE(reader, nullptr);

  // A valid 1x1 binary PGM with a comment longer than MAX_LINE_SIZE (1024).
  std::string long_comment =
      absl::StrCat("# ", std::string(1500, 'x'), " WIDTH 999\n");
  std::string pnm = absl::StrCat("P5\n", long_comment, "1 1\n255\n\x80");
  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  EXPECT_TRUE(reader(reinterpret_cast<const uint8_t*>(pnm.data()), pnm.size(),
                     &picture, /*keep_alpha=*/1, /*metadata=*/nullptr));
  EXPECT_EQ(picture.width, 1);
  EXPECT_EQ(picture.height, 1);
  WebPPictureFree(&picture);

  // Truncated PNM ending inside a comment without newline must fail cleanly.
  std::string truncated_comment = "P7\nWIDTH 1\n# comment without newline";
  ASSERT_TRUE(WebPPictureInit(&picture));
  EXPECT_FALSE(
      reader(reinterpret_cast<const uint8_t*>(truncated_comment.data()),
             truncated_comment.size(), &picture, /*keep_alpha=*/1,
             /*metadata=*/nullptr));
  WebPPictureFree(&picture);
}

TEST(ImageDec, ReadImage) {
  std::string webp;
  testing::ReadTestFileToStringOrDie("icc_xmp_ex.webp", &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();
  WebPPicture picture;
  EXPECT_FALSE(WebPReadImage(nullptr, data_size, &picture, /*keep_alpha=*/1,
                             /*use_argb=*/1, /*metadata=*/nullptr));
  EXPECT_FALSE(WebPReadImage(data, 0, &picture, /*keep_alpha=*/1,
                             /*use_argb=*/1, /*metadata=*/nullptr));
  EXPECT_FALSE(WebPReadImage(data, data_size, nullptr, /*keep_alpha=*/1,
                             /*use_argb=*/1, /*metadata=*/nullptr));
  const uint8_t invalid_data[16] = {0};
  EXPECT_FALSE(WebPReadImage(invalid_data, sizeof(invalid_data), &picture,
                             /*keep_alpha=*/1, /*use_argb=*/1,
                             /*metadata=*/nullptr));

  Metadata metadata;
  MetadataInit(&metadata);
  EXPECT_TRUE(WebPReadImage(data, data_size, &picture, /*keep_alpha=*/1,
                            /*use_argb=*/1, &metadata));
  EXPECT_EQ(picture.use_argb, 1);
  EXPECT_GT(picture.width, 0);
  EXPECT_GT(picture.height, 0);
  EXPECT_GT(metadata.iccp.size, 0u);
  MetadataFree(&metadata);
  WebPPictureFree(&picture);

  const bool have_png = IsFormatEnabled("WEBP_HAVE_PNG");
  for (const char* file :
       {"icc_xmp_ex.webp", "test_exif_xmp.png", "peak.pam"}) {
    if (std::string(file) == "test_exif_xmp.png" && !have_png) continue;
    std::string file_data;
    testing::ReadTestFileToStringOrDie(file, &file_data);
    for (int use_argb : {0, 1}) {
      SCOPED_TRACE(absl::StrFormat("file: %s use_argb: %d", file, use_argb));
      EXPECT_TRUE(WebPReadImage(
          reinterpret_cast<const uint8_t*>(file_data.data()), file_data.size(),
          &picture, /*keep_alpha=*/1, use_argb, /*metadata=*/nullptr));
      EXPECT_EQ(picture.use_argb, use_argb);
      EXPECT_GT(picture.width, 0);
      EXPECT_GT(picture.height, 0);
      WebPPictureFree(&picture);
    }
  }
}

}  // namespace
