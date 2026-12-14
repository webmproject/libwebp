// Copyright 2011 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: urvang@google.com (Urvang Joshi)
//
//  Test WebP Mux API

#include "tests/test_mux.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/random/random.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "src/mux/muxi.h"
#include "src/webp/decode.h"
#include "src/webp/demux.h"
#include "src/webp/encode.h"
#include "src/webp/format_constants.h"
#include "src/webp/mux.h"
#include "src/webp/mux_types.h"
#include "src/webp/types.h"
#include "tests/fuzzer/img_alpha.h"
#include "tests/test_utils.h"

//-----------------------------------------------------------------------------
// Tests.

TEST(MuxAPITest, MuxIsUninitialized) {
  WebPMux* mux = NULL;
  WebPMuxAnimParams params = {0x0, 0};
  const uint32_t nth = 2;
  const WebPChunkId id = WEBP_CHUNK_IMAGE;
  WebPData image_out;
  WebPData dummy_assembled;
  int width, height;
  uint32_t flags;
  int num_elements;
  const WebPData dummy_data = StrToData(kDummyMuxStr);
  const WebPMuxFrameInfo dummy_info_in = {
      dummy_data, 100, 200, 150, id, WEBP_MUX_DISPOSE_NONE, WEBP_MUX_BLEND};
  WebPMuxFrameInfo dummy_info_out;

  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxSetChunk(mux, "EXIF", &dummy_data, 1));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetAnimationParams(mux, &params));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxPushFrame(mux, &dummy_info_in, 1));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxDeleteChunk(mux, "ICCP"));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxDeleteFrame(mux, nth));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &dummy_assembled));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetFeatures(mux, &flags));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxGetChunk(mux, "XMP ", &image_out));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetAnimationParams(mux, &params));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxGetFrame(mux, nth, &dummy_info_out));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxNumChunks(mux, id, &num_elements));
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
}

TEST(MuxAPITest, FourCCIsNull) {
  const WebPData dummy_data = StrToData(kDummyMuxStr);
  WebPMux* const mux = WebPMuxNew();
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxSetChunk(mux, NULL, &dummy_data, 0));
  WebPData out;
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetChunk(mux, NULL, &out));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxDeleteChunk(mux, NULL));
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
}

TEST(MuxAPITest, ChunkIdIsRandom) {
  WebPMux* mux;
  const WebPChunkId id = static_cast<WebPChunkId>(1000);
  int num_elements = -1;

  mux = WebPMuxNew();
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux, id, &num_elements));
  EXPECT_EQ(num_elements, 0);
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
}

TEST(MuxAPITest, MuxCreateBadHeaders) {
  for (int copy_data = 0; copy_data <= 1; ++copy_data) {
    {
      const uint8_t dummy_data_arr[][50] = {
          // Incorrect RIFF header.
          {'d', 'u', 'm', 'm', 'y', 'd', 'a', 't', 'a', 'f', 'o', 'b', 'a', 'r',
           'f', 'o', 'o'},
          // First chunk other than VP8, VP8L & VP8x.
          {'R', 'I', 'F', 'F', 0x0E, 0x00, 0x00, 0x00, 'W', 'E', 'B',
           'P', 'A', 'N', 'M', 'F',  'f',  'o',  'o',  'b', 'a', 'r'},
          // Size of a chunk larger than the RIFF size.
          {'R', 'I', 'F', 'F', 0x77, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
           'V', 'P', '8', ' ', 0xdd, 0x00, 0x00, 0x00, 'f', 'o', 'o'},
          // RIFF size > MAX_CHUNK_PAYLOAD.
          {'R', 'I', 'F', 'F', 0xff, 0xff, 0xff, 0xff, 'W', 'E', 'B', 'P',
           'V', 'P', '8', ' ', 0x77, 0x00, 0x00, 0x00, 'f', 'o', 'o'},
          // clang-format off
          // Truncated ANMF chunk (size < ANMF_CHUNK_SIZE) after VP8X.
          {'R', 'I', 'F', 'F', 0x22, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
           'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0x00, 0x00, 0x00,
           ANIMATION_FLAG, 0x00, 0x00, 0x00, 0x5A, 0x00, 0x00, 0x5A, 0x00, 0x00,
           'A', 'N', 'M', 'F', 0x04, 0x00, 0x00, 0x00, 'f', 'o', 'o', 'b'},
          // Empty ANMF chunk (size == 0 < ANMF_CHUNK_SIZE) after VP8X.
          {'R', 'I', 'F', 'F', 0x1e, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
           'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0x00, 0x00, 0x00,
           ANIMATION_FLAG, 0x00, 0x00, 0x00, 0x5A, 0x00, 0x00, 0x5A, 0x00, 0x00,
           'A', 'N', 'M', 'F', 0x00, 0x00, 0x00, 0x00}};
      // clang-format on
      const size_t sizes[] = {17, 22, 23, 23, 42, 38};

      for (int i = 0; i < std::size(dummy_data_arr); ++i) {
        const WebPData dummy_data = {dummy_data_arr[i], sizes[i]};
        EXPECT_EQ(NULL, WebPMuxCreate(&dummy_data, copy_data)) << "i = " << i;
      }
    }

    WebPMux* mux;
    {
      // CreateFrameFragmentData() returns WEBP_MUX_INVALID_ARGUMENT.
      const WebPData dummy_data = StrToData(kDummyMuxStr);
      const WebPMuxFrameInfo frgm_info_bad = {dummy_data,
                                              50,
                                              100,
                                              1,
                                              WEBP_CHUNK_DEPRECATED,
                                              WEBP_MUX_DISPOSE_NONE,
                                              WEBP_MUX_BLEND};
      mux = WebPMuxNew();
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxPushFrame(mux, &frgm_info_bad, copy_data));
      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
    }

    {
      // Get valid data into the same 'mux' object. Should work fine.
      WebPData bitstream;
      ReadData(SimpleWebPFile(), &bitstream);
      mux = WebPMuxCreate(&bitstream, copy_data);
      EXPECT_TRUE(mux != NULL) << SimpleWebPFile();
      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
      delete[] bitstream.bytes;
    }
  }
}

TEST(MuxAPITest, PartialData) {
  // clang-format off
  const uint8_t partial_data_arr[][50] = {
      // Data smaller than RIFF_HEADER_SIZE.
      {'t', 'o', 'o', ' ', 's', 'm', 'a', 'l', 'l'},
      // Data smaller than RIFF_HEADER_SIZE + TAG_SIZE.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P', 'f', 'o',
       'o'},
      // RIFF size > size + unpadded chunk.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', ' ', 0x03, 0x00, 0x00, 0x00, 'f', 'o', 'o'},
      // RIFF size > size
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', ' ', 0x03, 0x00, 0x00, 0x00, 'f', 'o', 'o', 0},
      // Incomplete VP8 chunk.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', ' ', 0x77, 0x00, 0x00, 0x00, 'f', 'o', 'o'},
      // Complete VP8X chunk, but incomplete ALPH chunk.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0x00, 0x00, 0x00, 0x12, 0x00, 0x00,
       0x00, 0x5A, 0x00, 0x00, 0x5A, 0x00, 0x00, 'A', 'L', 'P', 'H'}};
  // clang-format on
  const size_t partial_sizes[] = {9, 15, 23, 24, 23, 36};

  for (int i = 0; i < std::size(partial_data_arr); ++i) {
    const WebPData partial_data = {partial_data_arr[i], partial_sizes[i]};
    for (int copy_data = 0; copy_data <= 1; ++copy_data) {
      EXPECT_EQ(NULL, WebPMuxCreate(&partial_data, copy_data)) << "i = " << i;
    }
  }
}

TEST(MuxAPITest, WrongAPIUsage) {
  // Test that WebPMux***Chunk() APIs don't accept image-related chunks.
  const std::string test_files[] = {
      "anim_blend_test2.webp",
  };
  const char fourcc_list[][5] = {
      "ANMF",
      "VP8 ",
      "VP8L",
      "ALPH",
  };
  WebPMux* mux;
  for (size_t i = 0; i < std::size(test_files); ++i) {
    ReadFile(&mux, test_files[i], nullptr, 1);
    for (size_t j = 0; j < std::size(fourcc_list); ++j) {
      const WebPData dummy_data = StrToData(kDummyMuxStr);
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxSetChunk(mux, fourcc_list[j], &dummy_data, 1));
      WebPData dummy_out_data;
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxGetChunk(mux, fourcc_list[j], &dummy_out_data));
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxDeleteChunk(mux, fourcc_list[j]));
    }
    EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
  }
}

TEST(MuxAPITest, CreateInvalidData) {
  static constexpr const char* const kInvalidFiles[] = {
      "error_vp8_vp8x.webp",
      "invalid_anmf_chunk_size.webp",
      "crbug-310257-x_offset_overflow.webp",
      "invalid_truncated_riff.webp",
  };
  CheckCreateInvalidData(kInvalidFiles, std::size(kInvalidFiles));
}

// Some images have alpha, others don't.
TEST(MuxAPITest, OnlySomeImagesHaveAlpha) {
  WebPData data1, data2;
  ReadData(SimpleWebPFile(), &data1);     // No alpha.
  ReadData("lossy_alpha1.webp", &data2);  // Alpha.

  for (int copy_data = 0; copy_data <= 1; ++copy_data) {
    WebPMux* mux = WebPMuxNew();
    ASSERT_NE(mux, nullptr);
    WebPData assembled;

    // Frame case [Here only 2nd and 3rd frames have alpha].
    const WebPMuxFrameInfo frame1 = {
        data1,         0, 0, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
        WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame1, copy_data));
    const WebPMuxFrameInfo frame2 = {
        data2,         0, 0, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_BACKGROUND,
        WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame2, copy_data));
    const WebPMuxFrameInfo frame3 = {
        data2,         0, 0, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
        WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame3, copy_data));
    const WebPMuxAnimParams params = {0x0, 100};
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetAnimationParams(mux, &params));

    for (int i = 1; i <= 3; ++i) {
      WebPMuxFrameInfo frame_out;
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux, i, &frame_out));
      // Check the returned bitstream is valid by creating a new mux from it.
      WebPMux* const mux_single =
          WebPMuxCreate(&frame_out.bitstream, copy_data);
      EXPECT_NE(mux_single, nullptr) << "Frame#" << i;
      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux_single));
      WebPDataClear(&frame_out.bitstream);
    }

    EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &assembled));
    EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
    WebPDataClear(&assembled);
  }

  delete[] data1.bytes;
  delete[] data2.bytes;
}

TEST(MuxAPITest, MuxSingleImage) {
  DoSingleImageTest(SimpleWebPFile(), "90e1436b", 0);
  DoSingleImageTest("lossy_alpha1.webp", "c1b008b5", ALPHA_FLAG);
  DoSingleImageTest("lossless_vec_1_0.webp", "82573914", ALPHA_FLAG);
  DoSingleImageTest("lossless_vec_2_0.webp", "18d59ba2", 0);
  DoSingleImageTest("test.webp", "90e1436b", 0);
}

TEST(MuxAPITest, MuxChunks) {
  const std::string metadata_file = "test_exif_xmp.png";
  static constexpr struct {
    const char* fourcc;
    uint32_t flags;
  } kTestChunks[] = {
      {"XMP ", XMP_FLAG},
      {"EXIF", EXIF_FLAG},
      {"ICCP", ICCP_FLAG},
      {"XYZW", 0x0},
  };

  for (size_t i = 0; i < std::size(kTestChunks); ++i) {
    // Single image.
    DoChunkTest(SimpleWebPFile(), metadata_file, kTestChunks[i].flags,
                kTestChunks[i].fourcc);
    DoChunkTest("lossless_vec_1_0.webp", metadata_file,
                ALPHA_FLAG | kTestChunks[i].flags, kTestChunks[i].fourcc);
    // Animation image.
    DoChunkTest("anim_blend_test2.webp", metadata_file,
                ANIMATION_FLAG | ALPHA_FLAG | kTestChunks[i].flags,
                kTestChunks[i].fourcc);
    DoChunkTest("false_positive_vp8x_alpha_flag.webp", metadata_file,
                ANIMATION_FLAG | kTestChunks[i].flags, kTestChunks[i].fourcc);
  }
}

namespace {

void DoFrameFragmentTest(int count, const std::string* simple_webp_files,
                         WebPChunkId id, const int* x_offsets,
                         const int* y_offsets, const int* durations,
                         const WebPMuxAnimDispose* dispose_methods,
                         const WebPMuxAnimBlend* blend_methods,
                         const WebPMuxAnimParams* anim_params, int canvas_width,
                         int canvas_height, bool is_valid) {
  const int is_frame = (id == WEBP_CHUNK_ANMF);
  absl::BitGen rnd;
  const int create_params[] = {0, 1, 2};

  for (size_t k = 0; k < std::size(create_params); ++k) {
    std::string hash_val3;
    std::vector<const uint8_t*> data_ptr_vector;

    // Create Empty mux.
    WebPMux* mux = WebPMuxNew();

    // Delete frame (non-existent).
    EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxDeleteFrame(mux, 0));

    // Get frame (non-existent).
    WebPMuxFrameInfo info_out;
    EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxGetFrame(mux, 0, &info_out));

    for (int i = 0; i < count; ++i) {
      const int copy_data = (create_params[k] < 2)
                                ? create_params[k]
                                : absl::Uniform<int32_t>(rnd, 0, 2);
      const int duration = is_frame ? durations[i] : 1;
      const WebPMuxAnimDispose dispose =
          is_frame ? dispose_methods[i] : WEBP_MUX_DISPOSE_NONE;
      const WebPMuxAnimBlend blend =
          is_frame ? blend_methods[i] : WEBP_MUX_BLEND;

      // Read ith simple file.
      WebPData image_in;
      ReadData(simple_webp_files[i], &image_in);
      std::string hash_val1 = GetCRC32C(image_in);

      // Test some bad params.
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxPushFrame(mux, nullptr, copy_data));
      const WebPData data_bad = {image_in.bytes, MAX_CHUNK_PAYLOAD + 1};
      const WebPMuxFrameInfo info_bad = {
          data_bad, x_offsets[i], y_offsets[i], duration, id, dispose, blend};
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
                WebPMuxPushFrame(mux, &info_bad, copy_data));

      // Add frame.
      const WebPMuxFrameInfo info_in = {
          image_in, x_offsets[i], y_offsets[i], duration, id, dispose, blend};
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &info_in, copy_data));

      // Get frame.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux, i + 1, &info_out));
      // Sanity check.
      std::string hash_val2 = GetCRC32C(info_out.bitstream);
      EXPECT_EQ(hash_val1, hash_val2);
      WebPDataClear(&info_out.bitstream);
      EXPECT_EQ(x_offsets[i] & ~1, info_out.x_offset);
      EXPECT_EQ(y_offsets[i] & ~1, info_out.y_offset);
      EXPECT_EQ(duration, info_out.duration);
      EXPECT_EQ(id, info_out.id);
      EXPECT_EQ(dispose, info_out.dispose_method);
      EXPECT_EQ(blend, info_out.blend_method);

      // Test with a nullptr argument.
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetFrame(mux, 0, nullptr));

      // Delete frame.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxDeleteFrame(mux, i + 1));

      // Add frame again.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &info_in, copy_data));

      if (copy_data) {
        delete[] image_in.bytes;
      } else {
        data_ptr_vector.push_back(image_in.bytes);
      }

      // Get frame (with nth = 0).
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux, 0, &info_out));
      hash_val3 = GetCRC32C(info_out.bitstream);
      WebPDataClear(&info_out.bitstream);

      // Sanity check.
      EXPECT_EQ(hash_val2, hash_val3);
    }

    WebPData assembled;
    if (is_frame) {
      // Try assemble without ANIM chunk.
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &assembled));

      // Set animation parameters.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetAnimationParams(mux, anim_params));

      // Get animation parameters.
      WebPMuxAnimParams anim_params_out = {0x0, 0};
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetAnimationParams(mux, &anim_params_out));

      // Sanity check.
      EXPECT_EQ(anim_params->bgcolor, anim_params_out.bgcolor);
      EXPECT_EQ(anim_params->loop_count, anim_params_out.loop_count);
    }

    if (!is_valid) {
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &assembled));
      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
    } else {
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &assembled));

      // Check canvas size is as expected.
      int out_width, out_height;
      CHECK(WebPGetInfo(assembled.bytes, assembled.size, &out_width,
                        &out_height));
      EXPECT_EQ(canvas_width, out_width);
      EXPECT_EQ(canvas_height, out_height);

      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));

      const int copy_data = (create_params[k] < 2)
                                ? create_params[k]
                                : absl::Uniform<int32_t>(rnd, 0, 2);
      WebPMux* const mux2 = WebPMuxCreate(&assembled, copy_data);
      ASSERT_TRUE(mux2 != nullptr);

      if (copy_data == 1) {
        WebPDataClear(&assembled);
      }

      // Sanity checks.
      int frame_frgm_count;
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxNumChunks(mux2, id, &frame_frgm_count));
      EXPECT_EQ(count, frame_frgm_count);

      EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux2, 0, &info_out));
      std::string hash_val4 = GetCRC32C(info_out.bitstream);
      EXPECT_EQ(hash_val3, hash_val4);
      WebPDataClear(&info_out.bitstream);

      // Delete non-existent frame.
      EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxDeleteFrame(mux2, count + 2));

      // Delete 2nd last frame.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxDeleteFrame(mux2, count - 1));

      // Delete last frame.
      EXPECT_EQ(WEBP_MUX_OK, WebPMuxDeleteFrame(mux2, 0));

      // Delete rest of the frames.
      for (int l = 0; l < (count - 2); ++l) {
        EXPECT_EQ(WEBP_MUX_OK, WebPMuxDeleteFrame(mux2, 1));
      }

      // Assemble mux2.
      WebPData assembled2;
      EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux2, &assembled2));
      WebPDataClear(&assembled2);

      EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux2));

      if (copy_data == 0) {
        WebPDataClear(&assembled);
      }
    }

    for (size_t j = 0; j < data_ptr_vector.size(); ++j) {
      delete[] data_ptr_vector[j];
    }
  }
}

}  // namespace

TEST(MuxAPITest, MuxAnimation) {
  const std::string anim_file_list[] = {
      SimpleWebPFile(),
      "lossy_q0_f100.webp",
      "bug3.webp",
      "very_short.webp",
  };

  const int x_offsets[] = {0, 10, 15, 8};
  const int y_offsets[] = {0, 20, 5, 35};
  const int durations[] = {50, 150, 100, 175};
  const WebPMuxAnimDispose dispose_methods[] = {
      WEBP_MUX_DISPOSE_NONE, WEBP_MUX_DISPOSE_NONE, WEBP_MUX_DISPOSE_BACKGROUND,
      WEBP_MUX_DISPOSE_BACKGROUND};
  const WebPMuxAnimBlend blend_methods[] = {WEBP_MUX_BLEND, WEBP_MUX_NO_BLEND,
                                            WEBP_MUX_BLEND, WEBP_MUX_NO_BLEND};
  const WebPMuxAnimParams anim_params = {0xA0B0C0D0, 10};
  const int canvas_width = 138;  // As odd offsets will be snapped to even.
  const int canvas_height = 148;

  DoFrameFragmentTest(std::size(anim_file_list), anim_file_list,
                      WEBP_CHUNK_ANMF, x_offsets, y_offsets, durations,
                      dispose_methods, blend_methods, &anim_params,
                      canvas_width, canvas_height, true);
}

TEST(MuxAPITest, MuxInvalidOffsetOrDuration) {
  WebPData data;
  ReadData(SimpleWebPFile(), &data);
  WebPMux* const mux = WebPMuxNew();

  for (int copy_data = 0; copy_data <= 1; ++copy_data) {
    // Offset < 0.
    const WebPMuxFrameInfo frgm1 = {
        data,          -1, 71, 1, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
        WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
              WebPMuxPushFrame(mux, &frgm1, copy_data));

    // Offset >= MAX_POSITION_OFFSET.
    const WebPMuxFrameInfo frgm2 = {data,
                                    10,
                                    MAX_POSITION_OFFSET,
                                    1,
                                    WEBP_CHUNK_ANMF,
                                    WEBP_MUX_DISPOSE_NONE,
                                    WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
              WebPMuxPushFrame(mux, &frgm2, copy_data));

    // Duration < 0.
    const WebPMuxFrameInfo frame1 = {
        data,          10, 20, -1, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
        WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
              WebPMuxPushFrame(mux, &frame1, copy_data));

    // Duration >= MAX_DURATION.
    const WebPMuxFrameInfo frame2 = {data,
                                     10,
                                     20,
                                     MAX_DURATION,
                                     WEBP_CHUNK_ANMF,
                                     WEBP_MUX_DISPOSE_NONE,
                                     WEBP_MUX_BLEND};
    EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
              WebPMuxPushFrame(mux, &frame2, copy_data));

    // Loop count >= MAX_LOOP_COUNT.
    const WebPMuxAnimParams params = {0x0, MAX_LOOP_COUNT};
    EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
              WebPMuxSetAnimationParams(mux, &params));
  }

  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
  delete[] data.bytes;
}

TEST(MuxAPITest, MuxGetCanvasSize) {
  static constexpr MuxCanvasSizeTestCase kTestCases[] = {
      {"examples/test.webp", 128, 128, 1},
      {"test.webp", 128, 128, 1},
      {"icc_xmp_ex.webp", 500, 260, 1},
      {"lossy_alpha1.webp", 1000, 307, 1},
      {"lossless_vec_1_0.webp", 16, 16, 2},
      {"anim_blend_test2.webp", 624, 624, 0},
      {"anim_blend_test4.webp", 400, 400, 0},
  };
  for (size_t i = 0; i < std::size(kTestCases); ++i) {
    RunMuxGetCanvasSizeTest(kTestCases[i]);
  }
}

TEST(MuxAPITest, MuxSetCanvasSize) {
  WebPData output;
  WebPData data1, data2;
  ReadData("anim_blend_test4.webp", &data1);
  ReadData("lossless_color_transform.webp", &data2);
  static const int kOffsetX = 4, kOffsetY = 4;
  WebPMuxFrameInfo frame2 = {data2,           kOffsetX,
                             kOffsetY,        10,
                             WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
                             WEBP_MUX_BLEND};

  int width, height;
  WebPMux* mux;

  // 1st case: we force the canvas size to stay 400x400 by not
  // resetting after WebPMuxCreate(), thus making the insertion of
  // the extra larger frame impossible.
  mux = WebPMuxCreate(&data1, 0);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(400, width);
  EXPECT_EQ(400, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame2, 0));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(400, width);
  EXPECT_EQ(400, height);
  // fails because 2nd frame is larger than canvas size
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &output));
  WebPDataClear(&output);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(400, width);
  EXPECT_EQ(400, height);
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));

  // 2nd case: we reset after WebPMuxCreate(), making the addition of
  // the extra frame ok.
  mux = WebPMuxCreate(&data1, 0);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, 0, 0));  // reset
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(0, width);
  EXPECT_EQ(0, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame2, 0));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(0, width);
  EXPECT_EQ(0, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &output));
  WebPDataClear(&output);
  // canvas size is now tightly fit to 2nd frame
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(512 + kOffsetX, width);
  EXPECT_EQ(512 + kOffsetY, height);
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));

  // 3rd case: we set the canvas size to something large after
  // WebPMuxCreate(), making the addition of the extra frame ok.
  mux = WebPMuxCreate(&data1, 0);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, 600, 600));  // large size
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(600, width);
  EXPECT_EQ(600, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame2, 0));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(600, width);
  EXPECT_EQ(600, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &output));
  WebPDataClear(&output);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(600, width);
  EXPECT_EQ(600, height);
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));

  // 4th case: just some basic checks with only one frame.
  mux = WebPMuxNew();
  ASSERT_TRUE(mux != nullptr);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(0, width);
  EXPECT_EQ(0, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame2, 0));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(0, width);
  EXPECT_EQ(0, height);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &output));
  WebPDataClear(&output);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetCanvasSize(mux, &width, &height));
  EXPECT_EQ(512, width);
  EXPECT_EQ(512, height);
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));

  delete[] data1.bytes;
  delete[] data2.bytes;
}

TEST(MuxAPITest, WriteAndReadUnknownChunks) {
  const WebPData dummy_data = StrToData(kDummyMuxStr);
  const char* const fourcc = "PQRS";

  // Create a single image file with an unknown chunk.
  WebPMux* mux;
  ReadFile(&mux, SimpleWebPFile(), nullptr, 1);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetChunk(mux, fourcc, &dummy_data, 0));
  WebPData assembled;
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &assembled));
  WebPMuxDelete(mux);

  // Make sure that assembled data contains a VP8X chunk.
  EXPECT_EQ(0, memcmp("VP8X", assembled.bytes + RIFF_HEADER_SIZE, TAG_SIZE));

  // Make sure that demuxer can find the unknown chunk.
  WebPDemuxer* const demux = WebPDemux(&assembled);
  WebPChunkIterator chunk_iter;
  EXPECT_EQ(1, WebPDemuxGetChunk(demux, fourcc, 1, &chunk_iter));
  EXPECT_EQ(dummy_data.size, chunk_iter.chunk.size);
  EXPECT_EQ(0,
            memcmp(dummy_data.bytes, chunk_iter.chunk.bytes, dummy_data.size));
  WebPDemuxDelete(demux);
  WebPDataClear(&assembled);
}

TEST(MuxAPITest, NullArgs) {
  WebPMux* mux;
  ReadFile(&mux, SimpleWebPFile(), NULL, 1);
  int w, h;
  // Test NULL arguments handling.
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetCanvasSize(mux, NULL, &h));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetCanvasSize(mux, &w, NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetFeatures(mux, NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetCanvasSize(NULL, 1, 1));

  // We test invalid width/height parameters that are out of bounds.
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetCanvasSize(mux, 0, 1));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetCanvasSize(mux, 1, 0));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetCanvasSize(mux, 1 << 27, 1));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetCanvasSize(mux, 1, 1 << 27));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxSetCanvasSize(mux, 1 << 18, 1 << 18));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, 0, 0));  // reset is OK.

  const std::string chunk_str = "Random data";
  WebPData chunk = StrToData(chunk_str);
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetChunk(mux, "EXIF", NULL, 0));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetChunk(mux, NULL, &chunk, 0));
  WebPData chunk2;
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetChunk(mux, "XMP ", NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetChunk(mux, NULL, &chunk2));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxDeleteChunk(mux, NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxNumChunks(mux, WEBP_CHUNK_XMP, NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetAnimationParams(mux, NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxGetAnimationParams(mux, NULL));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, NULL));
  WebPMuxDelete(mux);
}

TEST(MuxTest, Crash1) {
  WebPMux* mux;
  WebPMuxFrameInfo frame_info;

  ReadFile(&mux, SimpleWebPFile(), NULL, 1);
  for (int frame_num = 0; frame_num <= 1; ++frame_num) {
    EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFrame(mux, frame_num, &frame_info));
    WebPDataClear(&frame_info.bitstream);
  }
  EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxGetFrame(mux, 2, &frame_info));
  EXPECT_EQ(WEBP_MUX_NOT_FOUND, WebPMuxGetFrame(mux, -1, &frame_info));
  EXPECT_NO_FATAL_FAILURE(WebPMuxDelete(mux));
}

TEST(MuxTest, GetVersion) {
  // Check that version is >= 0.1.0
  EXPECT_LE(0x000100, WebPGetMuxVersion()) << "Bad mux version number returned";
}

TEST(MuxTest, SetImageFailurePreservesOldImage) {
  WebPMux* mux;
  ReadFile(&mux, SimpleWebPFile(), NULL, 1);
  ASSERT_NE(mux, nullptr);

  const uint8_t bad_bytes[] = {'B', 'A', 'D', '!'};
  const WebPData bad_data = {bad_bytes, sizeof(bad_bytes)};
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxSetImage(mux, &bad_data, 1));

  // Existing image should still be intact and assemblable.
  WebPData out_data;
  WebPDataInit(&out_data);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &out_data));
  WebPDataClear(&out_data);
  WebPMuxDelete(mux);
}

TEST(MuxTest, NegativeLoopCountAndShortVP8X) {
  WebPMux* const mux = WebPMuxNew();
  ASSERT_NE(mux, nullptr);

  const WebPMuxAnimParams neg_params = {0x0, -1};
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT,
            WebPMuxSetAnimationParams(mux, &neg_params));

  // Short VP8X chunk (< 10 bytes payload) must be rejected by WebPMuxCreate.
  const uint8_t short_vp8x[] = {'R', 'I', 'F', 'F', 16,  0,   0,   0,
                                'W', 'E', 'B', 'P', 'V', 'P', '8', 'X',
                                4,   0,   0,   0,   0,   0,   0,   0};
  const WebPData short_vp8x_data = {short_vp8x, sizeof(short_vp8x)};
  EXPECT_EQ(nullptr, WebPMuxCreate(&short_vp8x_data, 1));

  WebPMuxDelete(mux);
}

TEST(MuxTest, NonFirstFrameAlphaFlag) {
  WebPData opaque_data, alpha_data;
  ReadData(SimpleWebPFile(), &opaque_data);
  ReadData("lossy_alpha1.webp", &alpha_data);

  WebPMux* const mux = WebPMuxNew();
  ASSERT_NE(mux, nullptr);

  const WebPMuxAnimParams anim_params = {0, 0};
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetAnimationParams(mux, &anim_params));

  const WebPMuxFrameInfo frame1 = {
      opaque_data,      0, 0, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
      WEBP_MUX_NO_BLEND};
  const WebPMuxFrameInfo frame2 = {
      alpha_data,    0, 0, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
      WEBP_MUX_BLEND};
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame1, 0));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame2, 0));

  WebPData assembled;
  WebPDataInit(&assembled);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &assembled));

  uint32_t flags = 0;
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetFeatures(mux, &flags));
  EXPECT_NE(0u, flags & ALPHA_FLAG);

  WebPDataClear(&assembled);
  WebPMuxDelete(mux);
  delete[] opaque_data.bytes;
  delete[] alpha_data.bytes;
}

TEST(MuxTest, SingleFrameAnimWithOffset) {
  WebPData frame_data, out_data;
  // lossy_alpha1.webp is 1000x307.
  ReadData("lossy_alpha1.webp", &frame_data);
  const WebPMuxFrameInfo frame = {
      frame_data,    10, 10, 100, WEBP_CHUNK_ANMF, WEBP_MUX_DISPOSE_NONE,
      WEBP_MUX_BLEND};
  const WebPMuxAnimParams anim_params = {0, 1};

  WebPMux* const mux = WebPMuxNew();
  ASSERT_NE(nullptr, mux);
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxPushFrame(mux, &frame, 0));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetAnimationParams(mux, &anim_params));

  // Canvas larger than the 1000x307 frame, but smaller than +10 offset.
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, 1004, 311));
  EXPECT_EQ(WEBP_MUX_INVALID_ARGUMENT, WebPMuxAssemble(mux, &out_data));
  WebPDataClear(&out_data);

  // Canvas large enough to fit the 1000x307 frame at offset (10, 10).
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxSetCanvasSize(mux, 1010, 317));
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxAssemble(mux, &out_data));
  WebPMuxAnimParams out_params = {0, 0};
  EXPECT_EQ(WEBP_MUX_OK, WebPMuxGetAnimationParams(mux, &out_params));
  EXPECT_EQ(anim_params.bgcolor, out_params.bgcolor);
  EXPECT_EQ(anim_params.loop_count, out_params.loop_count);

  WebPDataClear(&out_data);
  WebPMuxDelete(mux);
  delete[] frame_data.bytes;
}

// WebPMuxSetCanvasSize() multiplied 'width * height' as ints, which overflows
// for valid canvases whose area is in [2^31, 2^32).
TEST(MuxDemuxApi, SetCanvasSizeLargeArea) {
  WebPMux* const mux = WebPMuxNew();
  ASSERT_NE(mux, nullptr);
  EXPECT_EQ(WebPMuxSetCanvasSize(mux, 50000, 50000), WEBP_MUX_OK);
  EXPECT_EQ(WebPMuxSetCanvasSize(mux, 65535, 65537), WEBP_MUX_OK);
  EXPECT_EQ(WebPMuxSetCanvasSize(mux, 65536, 65536), WEBP_MUX_INVALID_ARGUMENT);
  EXPECT_EQ(WebPMuxSetCanvasSize(mux, 0, 5), WEBP_MUX_INVALID_ARGUMENT);
  EXPECT_EQ(WebPMuxSetCanvasSize(mux, 5, 0), WEBP_MUX_INVALID_ARGUMENT);
  EXPECT_EQ(WebPMuxSetCanvasSize(mux, 0, 0), WEBP_MUX_OK);
  WebPMuxDelete(mux);
}

// These size-only tests use null payloads and never allocate or emit RIFF data.
// Full assembly below uses small, fully backed chunk buffers.
TEST(MuxDemuxApi, RiffSizeAdditionBounds) {
  const size_t limit = MAX_RIFF_SIZE;
  EXPECT_EQ(MuxAddRiffSize(0, 0), 0u);
  EXPECT_EQ(MuxAddRiffSize(limit - 1, 1), limit);
  EXPECT_EQ(MuxAddRiffSize(limit, 0), limit);
  EXPECT_EQ(MuxAddRiffSize(limit, 1), limit + 1);
  EXPECT_EQ(MuxAddRiffSize(limit + 1, 0), limit + 1);
  EXPECT_EQ(MuxAddRiffSize(0, limit + 1), limit + 1);
  EXPECT_EQ(MuxAddRiffSize(std::numeric_limits<size_t>::max(), 1), limit + 1);
  EXPECT_EQ(MuxAddRiffSize(1, std::numeric_limits<size_t>::max()), limit + 1);
}

TEST(MuxDemuxApi, ChunkListRiffSizeBounds) {
  std::array<WebPChunk, 3> chunks = {};
  for (size_t i = 0; i < chunks.size(); ++i) {
    chunks[i].data.size = MAX_CHUNK_PAYLOAD / 3;
    if (i + 1 < chunks.size()) chunks[i].next = &chunks[i + 1];
  }
  EXPECT_EQ(ChunkListDiskSize(nullptr), 0u);
  EXPECT_EQ(ChunkListDiskSize(&chunks[2]), ChunkDiskSize(&chunks[2]));
  EXPECT_EQ(ChunkListDiskSize(chunks.data()), MAX_RIFF_SIZE + 1);
  WebPMux mux = {};
  size_t size = 1;
  EXPECT_EQ(MuxGetRiffSize(nullptr, &size), WEBP_MUX_INVALID_ARGUMENT);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(MuxGetRiffSize(&mux, nullptr), WEBP_MUX_INVALID_ARGUMENT);
  mux.unknown = chunks.data();
  size = 1;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
}

TEST(MuxDemuxApi, ImageRiffSizeBounds) {
  std::array<WebPChunk, 3> chunks = {};
  for (auto& chunk : chunks) chunk.data.size = MAX_CHUNK_PAYLOAD / 3;
  EXPECT_EQ(MuxImageDiskSize(nullptr), 0u);
  WebPMuxImage image = {};
  EXPECT_EQ(MuxImageDiskSize(&image), 0u);
  image.header = &chunks[0];
  image.alpha = &chunks[1];
  image.img = &chunks[2];
  EXPECT_EQ(MuxImageDiskSize(&image), MAX_RIFF_SIZE + 1);
  // Include per-image unknown chunks in the same bounded accumulation.
  image.img = nullptr;
  image.unknown = &chunks[2];
  EXPECT_EQ(MuxImageDiskSize(&image), MAX_RIFF_SIZE + 1);
  image.header = nullptr;
  image.alpha = nullptr;
  chunks[2].next = &chunks[0];
  chunks[0].next = &chunks[1];
  EXPECT_EQ(MuxImageDiskSize(&image), MAX_RIFF_SIZE + 1);
}

TEST(MuxDemuxApi, ImageListRiffSizeBounds) {
  std::array<WebPChunk, 3> chunks = {};
  std::array<WebPMuxImage, 3> images = {};
  for (size_t i = 0; i < images.size(); ++i) {
    chunks[i].data.size = MAX_CHUNK_PAYLOAD / 3;
    images[i].img = &chunks[i];
    if (i + 1 < images.size()) images[i].next = &images[i + 1];
  }
  WebPMux mux = {};
  mux.images = images.data();
  size_t size = 1;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
}

TEST(MuxDemuxApi, CrossListRiffSizeBounds) {
  WebPChunk iccp = {};
  WebPChunk exif = {};
  iccp.data.size = MAX_CHUNK_PAYLOAD / 2;
  exif.data.size = MAX_CHUNK_PAYLOAD / 2;
  WebPMux mux = {};
  mux.iccp = &iccp;
  mux.exif = &exif;
  size_t size = 1;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
}

TEST(MuxDemuxApi, RiffSizeIncludesHeaderAndPadding) {
  WebPMux mux = {};
  WebPChunk chunk = {};
  size_t size = 0;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_OK);
  EXPECT_EQ(size, static_cast<size_t>(RIFF_HEADER_SIZE));
  mux.unknown = &chunk;
  chunk.data.size = MAX_RIFF_SIZE - RIFF_HEADER_SIZE - CHUNK_HEADER_SIZE;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_OK);
  EXPECT_EQ(size, MAX_RIFF_SIZE);
  --chunk.data.size;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_OK);
  EXPECT_EQ(size, MAX_RIFF_SIZE);
  chunk.data.size += 2;
  EXPECT_EQ(MuxGetRiffSize(&mux, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
}

TEST(MuxDemuxApi, SynthesizedBitstreamRiffSizeBounds) {
  WebPMuxImage image = {};
  WebPChunk alpha = {};
  WebPChunk img = {};
  WebPChunk extra = {};
  size_t size = 1;
  EXPECT_EQ(MuxGetSynthesizedSize(nullptr, &size), WEBP_MUX_INVALID_ARGUMENT);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(MuxGetSynthesizedSize(&image, nullptr), WEBP_MUX_INVALID_ARGUMENT);
  size = 1;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);

  image.img = &img;
  img.next = &extra;
  size = 1;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
  img.next = nullptr;

  image.alpha = &alpha;
  alpha.next = &extra;
  size = 1;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
  alpha.next = nullptr;
  image.alpha = nullptr;

  img.data.size = MAX_RIFF_SIZE - RIFF_HEADER_SIZE - CHUNK_HEADER_SIZE;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_OK);
  EXPECT_EQ(size, MAX_RIFF_SIZE);
  --img.data.size;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_OK);
  EXPECT_EQ(size, MAX_RIFF_SIZE);
  img.data.size += 2;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
  img.data.size = MAX_CHUNK_PAYLOAD;
  size = 1;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);

  image.alpha = &alpha;
  alpha.data.size = 2;
  img.data.size = MAX_RIFF_SIZE - RIFF_HEADER_SIZE -
                  (CHUNK_HEADER_SIZE + VP8X_CHUNK_SIZE) -
                  ChunkDiskSize(&alpha) - CHUNK_HEADER_SIZE;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_OK);
  EXPECT_EQ(size, MAX_RIFF_SIZE);
  ++img.data.size;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
  alpha.data.size = MAX_CHUNK_PAYLOAD / 2;
  img.data.size = MAX_CHUNK_PAYLOAD / 2;
  size = 1;
  EXPECT_EQ(MuxGetSynthesizedSize(&image, &size), WEBP_MUX_BAD_DATA);
  EXPECT_EQ(size, 0u);
}

TEST(MuxDemuxApi, AssembleMultipleChunksAndFrames) {
  uint8_t* encoded = nullptr;
  const size_t encoded_size =
      WebPEncodeLosslessRGBA(kImgAlphaData, kImgAlphaWidth, kImgAlphaHeight,
                             kImgAlphaWidth * 4, &encoded);
  const std::unique_ptr<uint8_t, decltype(&WebPFree)> encoded_owner(encoded,
                                                                    WebPFree);
  ASSERT_NE(encoded, nullptr);
  ASSERT_GT(encoded_size, 0u);
  const WebPData image = {encoded, encoded_size};
  for (const bool animation : {false, true}) {
    SCOPED_TRACE(animation);
    const std::unique_ptr<WebPMux, decltype(&WebPMuxDelete)> mux(WebPMuxNew(),
                                                                 WebPMuxDelete);
    ASSERT_NE(mux, nullptr);
    if (animation) {
      const WebPMuxAnimParams params = {0, 0};
      ASSERT_EQ(WebPMuxSetAnimationParams(mux.get(), &params), WEBP_MUX_OK);
      WebPMuxFrameInfo frame = {};
      frame.bitstream = image;
      frame.id = WEBP_CHUNK_ANMF;
      frame.duration = 10;
      for (int i = 0; i < 3; ++i) {
        ASSERT_EQ(WebPMuxPushFrame(mux.get(), &frame, 1), WEBP_MUX_OK);
      }
    } else {
      ASSERT_EQ(WebPMuxSetImage(mux.get(), &image, 1), WEBP_MUX_OK);
    }
    // Different unknown tags coexist in one list. Setting the same tag replaces
    // its prior value. Exercise both odd and even payload sizes.
    const std::array<const char*, 5> tags = {"ICCP", "EXIF", "UNK1", "UNK2",
                                             "UNK3"};
    const uint8_t payload[] = {1, 2, 3, 4, 5};
    for (size_t i = 0; i < tags.size(); ++i) {
      const WebPData chunk = {payload, i + 1};
      ASSERT_EQ(WebPMuxSetChunk(mux.get(), tags[i], &chunk, 1), WEBP_MUX_OK);
    }
    int num_unknown = 0;
    ASSERT_EQ(WebPMuxNumChunks(mux.get(), WEBP_CHUNK_UNKNOWN, &num_unknown),
              WEBP_MUX_OK);
    EXPECT_EQ(num_unknown, 3);
    WebPMuxFrameInfo extracted = {};
    ASSERT_EQ(WebPMuxGetFrame(mux.get(), 1, &extracted), WEBP_MUX_OK);
    const std::unique_ptr<WebPData, decltype(&WebPDataClear)> extracted_owner(
        &extracted.bitstream, WebPDataClear);
    size_t expected_synth_size = 0;
    ASSERT_EQ(MuxGetSynthesizedSize(mux->images, &expected_synth_size),
              WEBP_MUX_OK);
    EXPECT_EQ(extracted.bitstream.size, expected_synth_size);
    WebPData assembled = {};
    const WebPMuxError err = WebPMuxAssemble(mux.get(), &assembled);
    const std::unique_ptr<WebPData, decltype(&WebPDataClear)> assembled_owner(
        &assembled, WebPDataClear);
    ASSERT_EQ(err, WEBP_MUX_OK);
    size_t expected_size = 0;
    ASSERT_EQ(MuxGetRiffSize(mux.get(), &expected_size), WEBP_MUX_OK);
    EXPECT_EQ(assembled.size, expected_size);
    const std::unique_ptr<WebPDemuxer, decltype(&WebPDemuxDelete)> demux(
        WebPDemux(&assembled), WebPDemuxDelete);
    ASSERT_NE(demux, nullptr);
    EXPECT_EQ(WebPDemuxGetI(demux.get(), WEBP_FF_FRAME_COUNT),
              animation ? 3u : 1u);
    for (size_t i = 0; i < tags.size(); ++i) {
      WebPChunkIterator iter = {};
      ASSERT_TRUE(WebPDemuxGetChunk(demux.get(), tags[i], 1, &iter));
      EXPECT_EQ(iter.chunk.size, i + 1);
      EXPECT_EQ(
          absl::string_view(reinterpret_cast<const char*>(iter.chunk.bytes),
                            iter.chunk.size),
          absl::string_view(reinterpret_cast<const char*>(payload), i + 1));
      WebPDemuxReleaseChunkIterator(&iter);
    }
  }
}

TEST(MuxDemuxApi, MkFourCCNonAsciiBytesNoSignExtension) {
  EXPECT_EQ(MKFOURCC('\x80', 'A', 'B', 'C'), 0x43424180u);
  EXPECT_EQ(MKFOURCC('A', '\x80', 'B', 'C'), 0x43428041u);
  EXPECT_EQ(MKFOURCC('A', 'B', '\x80', 'C'), 0x43804241u);
  EXPECT_EQ(MKFOURCC('A', 'B', 'C', '\x80'), 0x80434241u);
  EXPECT_EQ(MKFOURCC('\xff', '\xfe', '\xfd', '\xfc'), 0xfcfdfeffu);
}

TEST(MuxDemuxApi, MuxChunkNonAsciiFourCCRoundTrip) {
  static const uint8_t kImg1x1[] = {0x52, 0x49, 0x46, 0x46, 0x14, 0x00, 0x00,
                                    0x00, 0x57, 0x45, 0x42, 0x50, 0x56, 0x50,
                                    0x38, 0x4c, 0x08, 0x00, 0x00, 0x00, 0x2f,
                                    0x00, 0x00, 0x00, 0x10, 0x88, 0x88, 0x08};
  const WebPData img = {kImg1x1, sizeof(kImg1x1)};
  const uint8_t payload[4] = {1, 2, 3, 4};
  const WebPData chunk = {payload, sizeof(payload)};

  const char kCases[][4] = {
      {'\x80', 'A', 'B', 'C'},          {'A', '\x80', 'B', 'C'},
      {'A', 'B', '\x80', 'C'},          {'A', 'B', 'C', '\x80'},
      {'\xfe', '\x81', '\x90', '\xff'},
  };

  for (const auto& fourcc : kCases) {
    std::unique_ptr<WebPMux, decltype(&WebPMuxDelete)> mux(WebPMuxNew(),
                                                           WebPMuxDelete);
    ASSERT_NE(mux, nullptr);
    ASSERT_EQ(WebPMuxSetImage(mux.get(), &img, /*copy_data=*/1), WEBP_MUX_OK);
    ASSERT_EQ(WebPMuxSetChunk(mux.get(), fourcc, &chunk, /*copy_data=*/1),
              WEBP_MUX_OK);

    WebPData assembled;
    WebPDataInit(&assembled);
    ASSERT_EQ(WebPMuxAssemble(mux.get(), &assembled), WEBP_MUX_OK);
    ASSERT_GE(assembled.size, 12u);

    // Verify exact raw FourCC bytes at the trailing chunk header.
    const uint8_t* const tag_bytes = assembled.bytes + assembled.size - 12;
    EXPECT_EQ(tag_bytes[0], static_cast<uint8_t>(fourcc[0]));
    EXPECT_EQ(tag_bytes[1], static_cast<uint8_t>(fourcc[1]));
    EXPECT_EQ(tag_bytes[2], static_cast<uint8_t>(fourcc[2]));
    EXPECT_EQ(tag_bytes[3], static_cast<uint8_t>(fourcc[3]));

    // Round-trip via WebPMuxCreate + WebPMuxGetChunk + WebPMuxDeleteChunk.
    std::unique_ptr<WebPMux, decltype(&WebPMuxDelete)> parsed(
        WebPMuxCreate(&assembled, /*copy_data=*/1), WebPMuxDelete);
    ASSERT_NE(parsed, nullptr);
    WebPData got;
    WebPDataInit(&got);
    ASSERT_EQ(WebPMuxGetChunk(parsed.get(), fourcc, &got), WEBP_MUX_OK);
    ASSERT_EQ(got.size, sizeof(payload));
    EXPECT_EQ(std::memcmp(got.bytes, payload, sizeof(payload)), 0);
    EXPECT_EQ(WebPMuxDeleteChunk(parsed.get(), fourcc), WEBP_MUX_OK);
    EXPECT_EQ(WebPMuxGetChunk(parsed.get(), fourcc, &got), WEBP_MUX_NOT_FOUND);

    WebPDataClear(&assembled);
  }
}
