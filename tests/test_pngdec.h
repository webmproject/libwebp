// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for PNG decoder unit tests.

#ifndef WEBP_TESTS_TEST_PNGDEC_H_
#define WEBP_TESTS_TEST_PNGDEC_H_

#include <cstddef>
#include <cstdint>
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

struct PngMetadataTestCase {
  const char* name;
  size_t expected_sizes[3];  // EXIF, ICCP, XMP
};

inline void RunPngMetadataExtractionTests(const PngMetadataTestCase files[],
                                          size_t num_files) {
  for (size_t i = 0; i < num_files; ++i) {
    const char* const basename = files[i].name;
    const std::string filename = testing::GetTestDataPath(basename);
    SCOPED_TRACE(absl::StrCat("PNG file: ", basename));
    WebPPicture picture;
    EXPECT_TRUE(WebPPictureInit(&picture));

    Metadata metadata;
    MetadataInit(&metadata);
    const uint8_t* data = nullptr;
    size_t data_size = 0;
    ASSERT_TRUE(ImgIoUtilReadFile(filename.c_str(), &data, &data_size));
    WebPImageReader reader = WebPGetImageReader(WEBP_PNG_FORMAT);
    EXPECT_TRUE(reader(data, data_size, &picture, 1, &metadata));
    WebPFree(reinterpret_cast<void*>(const_cast<uint8_t*>(data)));

    const MetadataPayload* payload = &metadata.exif;
    for (size_t j = 0; j < std::size(files[i].expected_sizes); ++j) {
      SCOPED_TRACE(absl::StrFormat("Expected size index: %zu", j));
      EXPECT_EQ(files[i].expected_sizes[j], payload->size);
      if (payload->size != 0) {
        EXPECT_NE(nullptr, payload->bytes);
      } else {
        EXPECT_EQ(nullptr, payload->bytes);
      }
      ++payload;
    }

    MetadataFree(&metadata);
    WebPPictureFree(&picture);
  }
}

#endif  // WEBP_TESTS_TEST_PNGDEC_H_
