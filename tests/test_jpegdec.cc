// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for JPEG decoding and metadata extraction.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "imageio/image_dec.h"
#include "imageio/metadata.h"
#include "src/webp/encode.h"

namespace {

// Valid 16x16 baseline RGB JPEG image.
constexpr uint8_t kBaseJpeg[] = {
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

bool HasJpegSupport() {
  const char* const val = std::getenv("WEBP_HAVE_JPEG");
  return val == nullptr || std::string(val) != "0";
}

void AppendMarker(uint8_t marker_code, absl::string_view body,
                  std::vector<uint8_t>* out) {
  const size_t seg_len = body.size() + 2;
  out->push_back(0xff);
  out->push_back(marker_code);
  out->push_back(static_cast<uint8_t>((seg_len >> 8) & 0xff));
  out->push_back(static_cast<uint8_t>(seg_len & 0xff));
  out->insert(out->end(), body.begin(), body.end());
}

std::vector<uint8_t> BuildJpegWithMarkers(
    const std::vector<std::pair<uint8_t, std::string>>& markers) {
  std::vector<uint8_t> jpeg(kBaseJpeg, kBaseJpeg + 2);  // SOI (0xff 0xd8)
  for (const auto& [code, body] : markers) {
    AppendMarker(code, body, &jpeg);
  }
  jpeg.insert(jpeg.end(), kBaseJpeg + 2, kBaseJpeg + sizeof(kBaseJpeg));
  return jpeg;
}

TEST(JPEGDec, NoMetadata) {
  if (!HasJpegSupport()) GTEST_SKIP() << "JPEG support disabled.";

  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  Metadata metadata;
  MetadataInit(&metadata);

  WebPImageReader const reader = WebPGetImageReader(WEBP_JPEG_FORMAT);
  ASSERT_NE(reader, nullptr);
  EXPECT_TRUE(reader(kBaseJpeg, sizeof(kBaseJpeg), &picture, 0, &metadata));
  EXPECT_EQ(picture.width, 16);
  EXPECT_EQ(picture.height, 16);
  EXPECT_EQ(metadata.exif.size, 0u);
  EXPECT_EQ(metadata.exif.bytes, nullptr);
  EXPECT_EQ(metadata.iccp.size, 0u);
  EXPECT_EQ(metadata.iccp.bytes, nullptr);
  EXPECT_EQ(metadata.xmp.size, 0u);
  EXPECT_EQ(metadata.xmp.bytes, nullptr);

  MetadataFree(&metadata);
  WebPPictureFree(&picture);
}

TEST(JPEGDec, MetadataExtractionAndReassembly) {
  if (!HasJpegSupport()) GTEST_SKIP() << "JPEG support disabled.";

  const std::string exif_payload("II*\x00\x08\x00\x00\x00\x00\x00", 10);
  const std::string icc_part1 = "ICC-Part-One-";
  const std::string icc_part2 = "Part-Two-Odd!";
  const std::string icc_part3 = "Z";  // Total ICC = 27 bytes (odd)
  const std::string expected_icc = icc_part1 + icc_part2 + icc_part3;
  const std::string xmp_payload = "<x:xmpmeta>test</x:xmpmeta>";

  const std::string exif_sig("Exif\0\0", 6);
  const std::string xmp_sig("http://ns.adobe.com/xap/1.0/\0", 29);
  const std::string icc_sig("ICC_PROFILE\0", 12);

  // Place ICC segments out of order (2, 3, 1) to test segment sorting.
  const std::vector<uint8_t> jpeg = BuildJpegWithMarkers({
      {0xe1, exif_sig + exif_payload},
      {0xe2, icc_sig + "\x02\x03" + icc_part2},
      {0xe2, icc_sig + "\x03\x03" + icc_part3},
      {0xe2, icc_sig + "\x01\x03" + icc_part1},
      {0xe1, xmp_sig + xmp_payload},
  });

  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  Metadata metadata;
  MetadataInit(&metadata);

  WebPImageReader const reader = WebPGetImageReader(WEBP_JPEG_FORMAT);
  ASSERT_NE(reader, nullptr);
  ASSERT_TRUE(reader(jpeg.data(), jpeg.size(), &picture, 0, &metadata));
  EXPECT_EQ(picture.width, 16);
  EXPECT_EQ(picture.height, 16);

  ASSERT_EQ(metadata.exif.size, exif_payload.size());
  EXPECT_EQ(std::memcmp(metadata.exif.bytes, exif_payload.data(),
                        exif_payload.size()),
            0);
  ASSERT_EQ(metadata.iccp.size, expected_icc.size());
  EXPECT_EQ(std::memcmp(metadata.iccp.bytes, expected_icc.data(),
                        expected_icc.size()),
            0);
  ASSERT_EQ(metadata.xmp.size, xmp_payload.size());
  EXPECT_EQ(
      std::memcmp(metadata.xmp.bytes, xmp_payload.data(), xmp_payload.size()),
      0);

  MetadataFree(&metadata);
  WebPPictureFree(&picture);
}

TEST(JPEGDec, RejectInvalidICCP) {
  if (!HasJpegSupport()) GTEST_SKIP() << "JPEG support disabled.";

  const std::string icc_sig("ICC_PROFILE\0", 12);
  // Missing segment 1 of 2 -> discontinuous segments must fail cleanly.
  const std::vector<uint8_t> bad_jpeg = BuildJpegWithMarkers({
      {0xe2, icc_sig + "\x02\x02"
                       "only-part-2"},
  });

  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  Metadata metadata;
  MetadataInit(&metadata);

  WebPImageReader const reader = WebPGetImageReader(WEBP_JPEG_FORMAT);
  ASSERT_NE(reader, nullptr);
  EXPECT_FALSE(
      reader(bad_jpeg.data(), bad_jpeg.size(), &picture, 0, &metadata));

  MetadataFree(&metadata);
  WebPPictureFree(&picture);
}

}  // namespace
