// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for TIFF decoding, metadata extraction, and alpha handling.

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "imageio/image_dec.h"
#include "imageio/metadata.h"
#include "src/webp/encode.h"

namespace {

bool HasTiffSupport() {
  const char* const val = std::getenv("WEBP_HAVE_TIFF");
  return val == nullptr || std::string(val) != "0";
}

void PutLE16(std::vector<uint8_t>* buf, uint16_t v) {
  buf->push_back(static_cast<uint8_t>(v & 0xff));
  buf->push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

void PutLE32(std::vector<uint8_t>* buf, uint32_t v) {
  buf->push_back(static_cast<uint8_t>(v & 0xff));
  buf->push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  buf->push_back(static_cast<uint8_t>((v >> 16) & 0xff));
  buf->push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

void PutIFDEntry(std::vector<uint8_t>* buf, uint16_t tag, uint16_t type,
                 uint32_t count, uint32_t value_or_offset) {
  PutLE16(buf, tag);
  PutLE16(buf, type);
  PutLE32(buf, count);
  PutLE32(buf, value_or_offset);
}

// Builds an uncompressed little-endian RGB or RGBA TIFF in memory with
// optional XMP (tag 700) and ICC (tag 34675) metadata payloads.
std::vector<uint8_t> BuildSyntheticTiff(uint32_t width, uint32_t height,
                                        bool has_alpha, uint16_t extra_sample,
                                        const std::vector<uint8_t>& pixels,
                                        absl::string_view icc,
                                        absl::string_view xmp) {
  const uint16_t samples_per_px = has_alpha ? 4 : 3;
  uint16_t num_entries = 10;
  if (has_alpha) ++num_entries;
  if (!xmp.empty()) ++num_entries;
  if (!icc.empty()) ++num_entries;

  const uint32_t ifd_offset = 8;
  const uint32_t extra_offset = ifd_offset + 2 + num_entries * 12 + 4;
  const uint32_t bps_offset = extra_offset;
  const uint32_t bps_bytes = samples_per_px * 2;
  const uint32_t xmp_offset = bps_offset + bps_bytes;
  const uint32_t icc_offset = xmp_offset + static_cast<uint32_t>(xmp.size());
  const uint32_t pixel_offset = icc_offset + static_cast<uint32_t>(icc.size());

  std::vector<uint8_t> tiff;
  tiff.reserve(pixel_offset + pixels.size());
  tiff.push_back('I');
  tiff.push_back('I');
  PutLE16(&tiff, 42);
  PutLE32(&tiff, ifd_offset);

  PutLE16(&tiff, num_entries);
  PutIFDEntry(&tiff, 256, 4, 1, width);                    // ImageWidth
  PutIFDEntry(&tiff, 257, 4, 1, height);                   // ImageLength
  PutIFDEntry(&tiff, 258, 3, samples_per_px, bps_offset);  // BitsPerSample
  PutIFDEntry(&tiff, 259, 3, 1, 1);                        // Compression=NONE
  PutIFDEntry(&tiff, 262, 3, 1, 2);                        // Photometric=RGB
  PutIFDEntry(&tiff, 273, 4, 1, pixel_offset);             // StripOffsets
  PutIFDEntry(&tiff, 277, 3, 1, samples_per_px);           // SamplesPerPixel
  PutIFDEntry(&tiff, 278, 4, 1, height);                   // RowsPerStrip
  PutIFDEntry(&tiff, 279, 4, 1,
              static_cast<uint32_t>(pixels.size()));  // StripByteCounts
  PutIFDEntry(&tiff, 284, 3, 1, 1);                   // PlanarConfig=1
  if (has_alpha) {
    PutIFDEntry(&tiff, 338, 3, 1, extra_sample);  // ExtraSamples
  }
  if (!xmp.empty()) {
    const uint32_t xmp_val =
        (xmp.size() <= 4) ? 0 : xmp_offset;  // Always > 4 below
    PutIFDEntry(&tiff, 700, 1, static_cast<uint32_t>(xmp.size()), xmp_val);
  }
  if (!icc.empty()) {
    const uint32_t icc_val =
        (icc.size() <= 4) ? 0 : icc_offset;  // Always > 4 below
    PutIFDEntry(&tiff, 34675, 7, static_cast<uint32_t>(icc.size()), icc_val);
  }
  PutLE32(&tiff, 0);  // Next IFD = 0

  for (uint16_t i = 0; i < samples_per_px; ++i) {
    PutLE16(&tiff, 8);
  }
  tiff.insert(tiff.end(), xmp.begin(), xmp.end());
  tiff.insert(tiff.end(), icc.begin(), icc.end());
  tiff.insert(tiff.end(), pixels.begin(), pixels.end());
  return tiff;
}

TEST(TIFFDec, MetadataExtraction) {
  if (!HasTiffSupport()) GTEST_SKIP() << "TIFF support disabled.";

  const std::vector<uint8_t> rgb_2x2 = {
      255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255,
  };
  const std::string icc_payload = "Synthetic-ICC-Profile-Payload";
  const std::string xmp_payload = "<x:xmpmeta>Synthetic-XMP</x:xmpmeta>";

  const struct {
    std::string icc;
    std::string xmp;
  } cases[] = {
      {"", ""},
      {icc_payload, ""},
      {icc_payload, xmp_payload},
  };

  WebPImageReader const reader = WebPGetImageReader(WEBP_TIFF_FORMAT);
  ASSERT_NE(reader, nullptr);

  for (const auto& tc : cases) {
    const std::vector<uint8_t> tiff = BuildSyntheticTiff(
        2, 2, /*has_alpha=*/false, 0, rgb_2x2, tc.icc, tc.xmp);
    WebPPicture picture;
    ASSERT_TRUE(WebPPictureInit(&picture));
    Metadata metadata;
    MetadataInit(&metadata);

    ASSERT_TRUE(reader(tiff.data(), tiff.size(), &picture, 1, &metadata));
    EXPECT_EQ(picture.width, 2);
    EXPECT_EQ(picture.height, 2);
    EXPECT_EQ(metadata.exif.size, 0u);
    EXPECT_EQ(metadata.exif.bytes, nullptr);

    ASSERT_EQ(metadata.iccp.size, tc.icc.size());
    if (!tc.icc.empty()) {
      EXPECT_EQ(std::memcmp(metadata.iccp.bytes, tc.icc.data(), tc.icc.size()),
                0);
    } else {
      EXPECT_EQ(metadata.iccp.bytes, nullptr);
    }

    ASSERT_EQ(metadata.xmp.size, tc.xmp.size());
    if (!tc.xmp.empty()) {
      EXPECT_EQ(std::memcmp(metadata.xmp.bytes, tc.xmp.data(), tc.xmp.size()),
                0);
    } else {
      EXPECT_EQ(metadata.xmp.bytes, nullptr);
    }

    MetadataFree(&metadata);
    WebPPictureFree(&picture);
  }
}

TEST(TIFFDec, AssociatedAlphaUnmultiply) {
  if (!HasTiffSupport()) GTEST_SKIP() << "TIFF support disabled.";

  // EXTRASAMPLE_ASSOCALPHA = 1: premultiplied (60, 40, 20, 85) with
  // 255 / 85 == 3 unmultiplies cleanly to (180, 120, 60, 85).
  const std::vector<uint8_t> rgba_1x1 = {60, 40, 20, 85};
  const std::vector<uint8_t> tiff = BuildSyntheticTiff(
      1, 1, /*has_alpha=*/true, /*extra_sample=*/1, rgba_1x1, "", "");

  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  picture.use_argb = 1;
  WebPImageReader const reader = WebPGetImageReader(WEBP_TIFF_FORMAT);
  ASSERT_NE(reader, nullptr);
  ASSERT_TRUE(reader(tiff.data(), tiff.size(), &picture, /*keep_alpha=*/1,
                     /*metadata=*/nullptr));
  EXPECT_EQ(picture.width, 1);
  EXPECT_EQ(picture.height, 1);
  EXPECT_EQ(picture.argb[0], (85u << 24) | (180u << 16) | (120u << 8) | 60u);
  WebPPictureFree(&picture);
}

TEST(TIFFDec, UnassociatedAlphaKeepsColors) {
  if (!HasTiffSupport()) GTEST_SKIP() << "TIFF support disabled.";

  // EXTRASAMPLE_UNASSALPHA = 2: the colors are not premultiplied and must come
  // out unchanged.
  const std::vector<uint8_t> rgba_2x1 = {200, 100, 50, 128, 255, 7, 90, 3};
  const std::vector<uint8_t> tiff = BuildSyntheticTiff(
      2, 1, /*has_alpha=*/true, /*extra_sample=*/2, rgba_2x1, "", "");

  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  picture.use_argb = 1;
  WebPImageReader const reader = WebPGetImageReader(WEBP_TIFF_FORMAT);
  ASSERT_NE(reader, nullptr);
  ASSERT_TRUE(reader(tiff.data(), tiff.size(), &picture, /*keep_alpha=*/1,
                     /*metadata=*/nullptr));
  ASSERT_EQ(picture.width, 2);
  ASSERT_EQ(picture.height, 1);
  EXPECT_EQ(picture.argb[0], (128u << 24) | (200u << 16) | (100u << 8) | 50u);
  EXPECT_EQ(picture.argb[1], (3u << 24) | (255u << 16) | (7u << 8) | 90u);
  WebPPictureFree(&picture);
}

}  // namespace
