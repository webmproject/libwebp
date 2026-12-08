// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for WebPMux API unit tests.

#ifndef WEBP_TESTS_TEST_MUX_H_
#define WEBP_TESTS_TEST_MUX_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/format_constants.h"
#include "src/webp/mux.h"
#include "src/webp/mux_types.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

inline constexpr absl::string_view kDummyMuxStr =
    "Don't make this dummy string start with 0x2f";

inline std::string SimpleWebPFile() { return "examples/test.webp"; }

inline WebPData StrToData(absl::string_view in) {
  WebPData data = {reinterpret_cast<const uint8_t*>(in.data()), in.length()};
  return data;
}

inline void ReadFile(WebPMux** mux, const std::string& filename,
                     std::string* data, int copy_data) {
  CHECK(mux != nullptr);
  std::string tmp_data;
  if (data == nullptr) {
    // If data == nullptr && copy_data == 0, then the data read would be lost.
    CHECK_EQ(copy_data, 1);
    data = &tmp_data;
  }

  testing::ReadTestFileToStringOrDie(filename, data);
  const WebPData bitstream = StrToData(*data);
  *mux = WebPMuxCreate(&bitstream, copy_data);
  ASSERT_TRUE(*mux != nullptr) << filename;
}

inline void DoSingleImageTest(const std::string& webp_filename,
                              const std::string& expected_hash,
                              uint32_t expected_flags) {
  WebPData image_in;
  ReadData(webp_filename, &image_in);

  for (int copy_data = 0; copy_data <= 1; ++copy_data) {
    int num_images = 0;
    uint32_t flags = 0;
    WebPMuxFrameInfo image_out;
    std::string data_hash2;

    LOG(INFO) << " Testing file : " << webp_filename << " copy: " << copy_data;
    {
      WebPMux* const mux = WebPMuxNew();
      ASSERT_TRUE(mux != nullptr);

      // Set image.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetImage(mux, &image_in, copy_data));
      EXPECT_EQ(WEBP_MUX_OK,
                WebPMuxNumChunks(mux, WEBP_CHUNK_IMAGE, &num_images));
      EXPECT_EQ(1, num_images);

      // Set image (again).
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetImage(mux, &image_in, copy_data));
      EXPECT_EQ(WEBP_MUX_OK,
                WebPMuxNumChunks(mux, WEBP_CHUNK_IMAGE, &num_images));
      EXPECT_EQ(1, num_images);

      // Test nullptr parameters.
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxGetFrame(nullptr, 1, &image_out));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetFrame(mux, 1, nullptr));

      // Get image.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux, 1, &image_out));

      // Sanity check.
      data_hash2 = GetCRC32C(image_out.bitstream);
      EXPECT_EQ(expected_hash, data_hash2);
      WebPDataClear(&image_out.bitstream);

      // Assemble.
      WebPData assembled;
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &assembled));
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFeatures(mux, &flags));
      EXPECT_EQ(expected_flags, flags);
      WebPDataClear(&assembled);

      // Delete image.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxDeleteFrame(mux, 1));
      EXPECT_EQ(WEBP_MUX_OK,
                WebPMuxNumChunks(mux, WEBP_CHUNK_IMAGE, &num_images));
      EXPECT_EQ(0, num_images);

      // Delete image (again).
      EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxDeleteFrame(mux, 1));

      // Get image.
      EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxGetFrame(mux, 1, &image_out));
      // Assemble.
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &assembled));
      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
    }

    // Test by adding a frame before setting image.
    {
      WebPMuxFrameInfo frame = {
          image_in,      0, 0, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
          WEBP_MUX_BLEND};
      WebPMux* mux = WebPMuxNew();
      ASSERT_TRUE(mux != nullptr);
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame, copy_data));
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetImage(mux, &image_in, copy_data));
      // Sanity check 1.
      EXPECT_EQ(WEBP_MUX_OK,
                WebPMuxNumChunks(mux, WEBP_CHUNK_IMAGE, &num_images));
      EXPECT_EQ(1, num_images);
      // Sanity check 2.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux, 1, &image_out));
      data_hash2 = GetCRC32C(image_out.bitstream);
      EXPECT_EQ(expected_hash, data_hash2);
      WebPDataClear(&image_out.bitstream);
      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
    }
  }

  delete[] image_in.bytes;
}

struct MuxCanvasSizeTestCase {
  const char* name;
  int width, height;
  int format;
};

inline void RunMuxGetCanvasSizeTest(const MuxCanvasSizeTestCase& test_case) {
  WebPMux* mux;
  int width, height, tmp_width, tmp_height;
  std::string data_str;
  ReadFile(&mux, test_case.name, &data_str, 1);

  // Verify canvas size.
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height))
      << test_case.name;
  EXPECT_EQ(test_case.width, width) << test_case.name;
  EXPECT_EQ(test_case.height, height) << test_case.name;

  // Try to augment the canvas size:
  width += 1;
  height += 1;
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, width, height))
      << test_case.name;
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &tmp_width, &tmp_height))
      << test_case.name;
  EXPECT_EQ(width, tmp_width) << test_case.name;
  EXPECT_EQ(height, tmp_height) << test_case.name;

  // Set an unrealistic low canvas size.
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, 1, 3)) << test_case.name;
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height))
      << test_case.name;
  EXPECT_EQ(1, width) << test_case.name;
  EXPECT_EQ(3, height) << test_case.name;

  // canvas size is smaller than individual images -> assemble will fail
  WebPData assembled;
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &assembled))
      << test_case.name;
  WebPDataClear(&assembled);  // Won't crash even if WebPMuxAssemble() failed.
  WebPMuxDelete(mux);

  WebPBitstreamFeatures features;
  WebPData data = StrToData(data_str);
  EXPECT_EQ(VP8_STATUS_OK, WebPGetFeatures(data.bytes, data.size, &features))
      << test_case.name;
  EXPECT_EQ(test_case.width, features.width) << test_case.name;
  EXPECT_EQ(test_case.height, features.height) << test_case.name;
  EXPECT_EQ(test_case.format, features.format) << test_case.name;
}

inline void CheckCreateInvalidData(const char* const invalid_files[],
                                   size_t num_files) {
  for (size_t i = 0; i < num_files; ++i) {
    WebPData data;
    ReadData(invalid_files[i], &data);
    for (int copy_data = 0; copy_data <= 1; ++copy_data) {
      EXPECT_EQ(nullptr, WebPMuxCreate(&data, copy_data)) << invalid_files[i];
    }
    delete[] data.bytes;
  }
}

inline void DoChunkTest(const std::string& webp_filename,
                        const std::string& data_filename,
                        uint32_t expected_flags, const char fourcc[4]) {
  const WebPData dummy_data = StrToData(kDummyMuxStr);
  const WebPChunkId id = (!strcmp(fourcc, "ICCP"))   ? WEBP_CHUNK_ICCP
                         : (!strcmp(fourcc, "EXIF")) ? WEBP_CHUNK_EXIF
                         : (!strcmp(fourcc, "XMP ")) ? WEBP_CHUNK_XMP
                                                     : WEBP_CHUNK_UNKNOWN;
  for (int copy_data = 0; copy_data <= 1; ++copy_data) {
    std::string persistent_data;
    WebPMux* mux;

    // Read a webp file.
    ReadFile(&mux, webp_filename, copy_data ? nullptr : &persistent_data,
             copy_data);

    LOG(INFO) << " Testing file : " << webp_filename << " copy: " << copy_data;

    // Verify num_chunks = 0.
    int num_chunks = -1;
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux, id, &num_chunks));
    EXPECT_EQ(0, num_chunks);

    // Set the named chunk in mux (with size > MAX_CHUNK_PAYLOAD).
    const WebPData data_bad = {dummy_data.bytes, MAX_CHUNK_PAYLOAD + 1};
    EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
              WebPMuxSetChunk(mux, fourcc, &data_bad, copy_data));

    // Set the named chunk in mux (with dummy data).
    EXPECT_EQ(WEBP_MUX_OK,
              WebPMuxSetChunk(mux, fourcc, &dummy_data, copy_data));

    // Verify num_chunks = 1.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux, id, &num_chunks));
    EXPECT_EQ(1, num_chunks);

    // Read a data file (color profile or metadata).
    WebPData data;
    ReadData(data_filename, &data);

    std::string hash_val1 = GetCRC32C(data);

    // Set the named chunk in mux (again, with actual data).
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetChunk(mux, fourcc, &data, copy_data));

    // Verify num_chunks = 1.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux, id, &num_chunks));
    EXPECT_EQ(1, num_chunks);

    // Delete the named chunk from mux.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxDeleteChunk(mux, fourcc));

    // Verify num_chunks = 0.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux, id, &num_chunks));
    EXPECT_EQ(0, num_chunks);

    // Delete the named chunk from mux (again).
    EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxDeleteChunk(mux, fourcc));

    // Verify num_chunks = 0.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux, id, &num_chunks));
    EXPECT_EQ(0, num_chunks);

    // Set the named chunk in mux (yet again, with actual data).
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetChunk(mux, fourcc, &data, copy_data));

    // Assemble.
    WebPData assembled;
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &assembled));

    // Check flags.
    uint32_t flags = 0;
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFeatures(mux, &flags));
    EXPECT_EQ(flags, expected_flags);

    // Sanity Check.
    WebPData webpdata;
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetChunk(mux, fourcc, &webpdata));
    std::string hash_val2 = GetCRC32C(webpdata);
    EXPECT_EQ(hash_val1, hash_val2);

    // Delete mux.
    EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));

    // Create mux2 from output_data.
    WebPMux* const mux2 = WebPMuxCreate(&assembled, copy_data);
    ASSERT_TRUE(mux2 != nullptr)
        << "WebP file: " << webp_filename << " Data file:" << data_filename;

    // Sanity check2.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetChunk(mux2, fourcc, &webpdata));
    std::string hash_val3 = GetCRC32C(webpdata);
    EXPECT_EQ(hash_val2, hash_val3);
    WebPDataInit(&webpdata);

    // Sanity check3.
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetChunk(mux2, fourcc, &webpdata));
    std::string hash_val4 = GetCRC32C(webpdata);
    EXPECT_EQ(hash_val3, hash_val4);

    // Delete mux2.
    EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux2));

    delete[] data.bytes;
    WebPDataClear(&assembled);
  }
}

#endif  // WEBP_TESTS_TEST_MUX_H_
