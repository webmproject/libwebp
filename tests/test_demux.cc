// Copyright 2012 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: jzern@google.com (James Zern)

#include "tests/test_demux.h"

#include <cstddef>
#include <cstdint>
#include <iterator>

#include "absl/log/check.h"
#include "gtest/gtest.h"
#include "src/webp/demux.h"
#include "src/webp/format_constants.h"
#include "src/webp/mux_types.h"

namespace {

const char* valid_files[] = {
    "examples/test.webp",
    "test.webp",
    "lossless_color_transform.webp",
    "lossy_alpha1.webp",
    "icc_xmp_ex.webp",
    "anim_blend_test2.webp",
    "false_positive_vp8x_alpha_flag.webp",
};

const char* invalid_files[] = {
    "error_vp8_vp8x.webp",
    "invalid_anmf_chunk_size.webp",
    "crbug-310257-x_offset_overflow.webp",
    "invalid_truncated_riff.webp",
};

}  // namespace

TEST(DemuxAPITest, ParseValid) {
  CheckParseValid(valid_files, std::size(valid_files));
}

TEST(DemuxAPITest, ParseInvalid) {
  CheckParseInvalid(invalid_files, std::size(invalid_files));
}

TEST(DemuxAPITest, ParsePartial) {
  // clang-format off
  const uint8_t partial_data_arr[][50] = {
      // Incomplete VP8 chunk.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', ' ', 0x77, 0x00, 0x00, 0x00, 'f', 'o', 'o'},
      // Incomplete VP8L chunk.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'L', 0x77, 0x00, 0x00, 0x00, 'f', 'o', 'o'},
      // Incomplete VP8X chunk.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
       'V', 'P', '8', 'X', VP8X_CHUNK_SIZE, 0x00, 0x00, 0x00, 0x10, 0x00,
       0x00, 0x5A, 0x00},
      // Incomplete header.
      {'R', 'I', 'F', 'F', 0xFF, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P', 'V', 'P',
       '8', ' ', 0x77, 0x00, 0x00}};
  // clang-format on
  const size_t partial_sizes[] = {23, 23, 27, 19};
  for (size_t i = 0; i < std::size(partial_data_arr); ++i) {
    const WebPData partial_data = {partial_data_arr[i], partial_sizes[i]};
    WebPDemuxState state;
    WebPDemuxer* const dmux = WebPDemuxPartial(&partial_data, &state);
    const size_t min_size = RIFF_HEADER_SIZE + CHUNK_HEADER_SIZE;
    if (partial_data.size >= min_size) {
      EXPECT_TRUE(dmux != nullptr) << i;
    } else {
      EXPECT_EQ(nullptr, dmux) << i;
    }
    CHECK_EQ(WEBP_DEMUX_PARSING_HEADER, state);
    WebPDemuxDelete(dmux);

    // Check that a full demux fails.
    EXPECT_EQ(nullptr, WebPDemux(&partial_data)) << i;
  }

  CheckParsePartialFiles(valid_files, std::size(valid_files));
}

TEST(DemuxAPITest, ParseHeaderlessSimple) {
  const char* files[] = {
      "examples/test.webp",
      "test.webp",
      "lossless_color_transform.webp",
  };
  const DataOffset valid_offsets[] = {
      {12, 12},
      {20, 20},
      {0, -10},
  };
  const DataOffset invalid_offsets[] = {
      {1, 1},   {1, -10}, {4, 4},   {8, 8},   {16, 16},
      {24, 24}, {28, 28}, {31, 31}, {34, 34},
  };
  CheckHeaderlessDemux(true, files, std::size(files), valid_offsets,
                       std::size(valid_offsets));
  CheckHeaderlessDemux(false, files, std::size(files), invalid_offsets,
                       std::size(invalid_offsets));
}

TEST(DemuxAPITest, ParseHeaderlessExt) {
  const char* files[] = {
      "lossy_alpha1.webp",
  };
  const DataOffset valid_offsets[] = {
      {30, 30},
      {0, -10},
  };
  const DataOffset invalid_offsets[] = {
      {1, 1},   {1, -10}, {4, 4},   {8, 8},   {12, 12},
      {16, 16}, {28, 28}, {31, 31}, {34, 34},
  };
  CheckHeaderlessDemux(true, files, std::size(files), valid_offsets,
                       std::size(valid_offsets));
  CheckHeaderlessDemux(false, files, std::size(files), invalid_offsets,
                       std::size(invalid_offsets));
}

TEST(DemuxAPITest, ParseHeaderlessInvalid) {
  const char* files[] = {
      "icc_xmp_ex.webp",
      "anim_blend_test2.webp",
  };
  const DataOffset invalid_offsets[] = {
      {12, 12},
      {20, 20},
      {30, 30},
  };
  CheckHeaderlessDemux(false, files, std::size(files), invalid_offsets,
                       std::size(invalid_offsets));
}

TEST(DemuxAPITest, GetI) {
  const uint32_t bgcolor_def = 0xFFFFFFFF;  // White background by default.
  const DemuxGetIFileInfo files[] = {
      {"examples/test.webp", 0x00, 128, 128, 1, bgcolor_def, 1, 1},
      {"test.webp", 0x00, 128, 128, 1, bgcolor_def, 1, 1},
      {"icc_xmp_ex.webp", 0x24, 500, 260, 1, bgcolor_def, 1, 0},
      {"false_positive_vp8x_alpha_flag.webp", 0x12, 11, 29, 0, 0xffff0000, 3,
       0},
      {"anim_blend_test2.webp", 0x12, 624, 624, 1, bgcolor_def, 4, 0},
      {"lossless_vec_1_0.webp", 0x10, 16, 16, 1, bgcolor_def, 1, 1},
      {nullptr, 0x00, 0, 0, 0, 0x0, 0, 0},
  };
  CheckDemuxGetI(files);
}

TEST(DemuxAPITest, FrameIteration) {
  const DemuxFrameIterFileInfo info[] = {
      {"examples/test.webp", 1, {{0, 0, 128, 128, 0, 0}}},
      {"test.webp", 1, {{0, 0, 128, 128, 0, 0}}},
      {"lossless_vec_1_0.webp", 1, {{0, 0, 16, 16, 1, 0}}},
      {"lossy_alpha1.webp", 1, {{0, 0, 1000, 307, 1, 0}}},
      {nullptr, 0, {{0, 0, 0, 0, 0, 0}}},
  };
  CheckDemuxFrameIteration(info);
}

TEST(DemuxAPITest, FrameIteration_Partial) {
  const char* const file = "anim_blend_test2.webp";
  WebPData data;
  ReadDemuxData(file, &data);
  data.size /= 4;
  WebPDemuxState state;
  WebPDemuxer* const dmux = WebPDemuxPartial(&data, &state);
  EXPECT_TRUE(dmux != nullptr) << file;
  EXPECT_EQ(WEBP_DEMUX_PARSED_HEADER, state);

  // This file has 4 frames. Check that in the partial case the count is 1.
  const uint32_t num_frames = 1;
  EXPECT_EQ(num_frames, WebPDemuxGetI(dmux, WEBP_FF_FRAME_COUNT));

  for (uint32_t i = 0; i <= num_frames; ++i) {
    const int frame = 1;
    WebPIterator iter;
    EXPECT_EQ(1, WebPDemuxGetFrame(dmux, i, &iter));
    EXPECT_EQ(static_cast<int>(num_frames), iter.num_frames);
    EXPECT_EQ(frame, iter.frame_num);
    EXPECT_EQ(0, iter.x_offset);
    EXPECT_EQ(0, iter.y_offset);
    EXPECT_EQ(624, iter.width);
    EXPECT_EQ(624, iter.height);
    EXPECT_EQ(1, iter.has_alpha);
    EXPECT_EQ(500, iter.duration);
    EXPECT_EQ(1, iter.complete);
    WebPDemuxReleaseIterator(&iter);
  }

  WebPDemuxDelete(dmux);
  delete[] data.bytes;
}

TEST(DemuxAPITest, ChunkIteration) { CheckChunkIteration("icc_xmp_ex.webp"); }

// -----------------------------------------------------------------------------
// Invalid parameter testing.

TEST(DemuxAPITest, InvalidParams_Demux_Delete) {
  const WebPData null_data = {nullptr, 0};
  const WebPData null_data2 = {nullptr, 10};
  const WebPData zero_sized_data = {reinterpret_cast<uint8_t*>(0xaa), 0};

  EXPECT_EQ(nullptr, WebPDemux(nullptr));
  EXPECT_EQ(nullptr, WebPDemux(&null_data));
  EXPECT_EQ(nullptr, WebPDemux(&null_data2));
  EXPECT_EQ(nullptr, WebPDemux(&zero_sized_data));

  WebPDemuxState state;
  EXPECT_EQ(nullptr, WebPDemuxPartial(nullptr, nullptr));
  EXPECT_EQ(nullptr, WebPDemuxPartial(nullptr, &state));
  EXPECT_EQ(nullptr, WebPDemuxPartial(&null_data, &state));
  EXPECT_EQ(nullptr, WebPDemuxPartial(&null_data2, &state));
  EXPECT_EQ(nullptr, WebPDemuxPartial(&zero_sized_data, &state));

  WebPDemuxDelete(nullptr);

  const char* const file = valid_files[0];
  WebPData data;
  ReadDemuxData(file, &data);
  WebPDemuxer* const dmux = WebPDemux(&data);
  EXPECT_TRUE(dmux != nullptr) << file;

  delete[] data.bytes;
  // Delete should not touch 'data.bytes_'.
  WebPDemuxDelete(dmux);
}

TEST(DemuxAPITest, InvalidParams_GetI) {
  const char* const file = valid_files[0];
  WebPData data;
  ReadDemuxData(file, &data);

  WebPDemuxer* const dmux = WebPDemux(&data);
  EXPECT_TRUE(dmux != nullptr) << file;

  const WebPFormatFeature feature =
      static_cast<WebPFormatFeature>(WEBP_FF_CANVAS_WIDTH + 100);
  const WebPFormatFeature feature2 = static_cast<WebPFormatFeature>(-feature);
  EXPECT_EQ(0u, WebPDemuxGetI(nullptr, WEBP_FF_CANVAS_WIDTH));
  EXPECT_EQ(0u, WebPDemuxGetI(dmux, feature));
  EXPECT_EQ(0u, WebPDemuxGetI(dmux, feature2));

  WebPDemuxDelete(dmux);

  data.size = RIFF_HEADER_SIZE + CHUNK_HEADER_SIZE;
  WebPDemuxState state;
  WebPDemuxer* const dmux_partial = WebPDemuxPartial(&data, &state);
  EXPECT_TRUE(dmux_partial != nullptr) << file;
  EXPECT_EQ(WEBP_DEMUX_PARSING_HEADER, state) << file;
  EXPECT_EQ(static_cast<uint32_t>(-1),
            WebPDemuxGetI(dmux_partial, WEBP_FF_CANVAS_WIDTH));
  WebPDemuxDelete(dmux_partial);

  delete[] data.bytes;
}

TEST(DemuxAPITest, InvalidParams_FrameIteration) {
  WebPIterator iter;
  EXPECT_EQ(0, WebPDemuxGetFrame(nullptr, 0, nullptr));
  EXPECT_EQ(0, WebPDemuxGetFrame(nullptr, 0, &iter));
  EXPECT_EQ(0, WebPDemuxNextFrame(nullptr));
  EXPECT_EQ(0, WebPDemuxNextFrame(&iter));
  WebPDemuxReleaseIterator(nullptr);
  WebPDemuxReleaseIterator(&iter);

  const char* const file = valid_files[0];
  WebPData data;
  ReadDemuxData(file, &data);
  WebPDemuxer* const dmux = WebPDemux(&data);
  ASSERT_TRUE(dmux != nullptr) << file;

  EXPECT_EQ(0, WebPDemuxGetFrame(dmux, -1, nullptr));
  EXPECT_EQ(0, WebPDemuxGetFrame(dmux, -1, &iter));
  EXPECT_EQ(0, WebPDemuxGetFrame(dmux, 2, nullptr));
  EXPECT_EQ(0, WebPDemuxGetFrame(dmux, 2, &iter));

  EXPECT_EQ(1, WebPDemuxGetFrame(dmux, 1, &iter)) << file;
  EXPECT_EQ(0, WebPDemuxPrevFrame(&iter));
  EXPECT_EQ(0, WebPDemuxNextFrame(&iter));

  iter.private_ = nullptr;
  EXPECT_EQ(0, WebPDemuxNextFrame(&iter));

  WebPDemuxReleaseIterator(&iter);
  WebPDemuxDelete(dmux);
  delete[] data.bytes;
}

TEST(DemuxAPITest, InvalidParams_ChunkIteration) {
  WebPChunkIterator iter;
  EXPECT_EQ(0, WebPDemuxGetChunk(nullptr, nullptr, 0, nullptr));
  EXPECT_EQ(0, WebPDemuxGetChunk(nullptr, "ICCP", 0, nullptr));
  EXPECT_EQ(0, WebPDemuxGetChunk(nullptr, "ICCP", 1, nullptr));
  EXPECT_EQ(0, WebPDemuxGetChunk(nullptr, "ICCP", 0, &iter));
  EXPECT_EQ(0, WebPDemuxGetChunk(nullptr, "ICCP", 1, &iter));
  EXPECT_EQ(0, WebPDemuxNextChunk(nullptr));
  WebPDemuxReleaseChunkIterator(nullptr);
  WebPDemuxReleaseChunkIterator(&iter);

  const char* const no_aux_chunks_file = valid_files[0];
  WebPData data;
  ReadDemuxData(no_aux_chunks_file, &data);
  WebPDemuxer* const dmux_no_aux = WebPDemux(&data);
  ASSERT_TRUE(dmux_no_aux != nullptr) << no_aux_chunks_file;
  EXPECT_EQ(0, WebPDemuxGetChunk(dmux_no_aux, "ICCP", 0, &iter))
      << no_aux_chunks_file;
  WebPDemuxReleaseChunkIterator(&iter);
  WebPDemuxDelete(dmux_no_aux);
  delete[] data.bytes;

  const char* const icc_xmp_file = "icc_xmp_ex.webp";
  ReadDemuxData(icc_xmp_file, &data);
  WebPDemuxer* const dmux = WebPDemux(&data);
  ASSERT_TRUE(dmux != nullptr) << icc_xmp_file;

  EXPECT_EQ(0, WebPDemuxGetChunk(dmux, nullptr, 0, nullptr));
  EXPECT_EQ(0, WebPDemuxGetChunk(dmux, nullptr, 0, &iter));
  EXPECT_EQ(0, WebPDemuxGetChunk(dmux, "ICCP", -1, nullptr));
  EXPECT_EQ(0, WebPDemuxGetChunk(dmux, "ICCP", -1, &iter));
  EXPECT_EQ(0, WebPDemuxGetChunk(dmux, "ICCP", 2, nullptr));
  EXPECT_EQ(0, WebPDemuxGetChunk(dmux, "ICCP", 2, &iter));

  WebPChunkIterator citer;
  EXPECT_EQ(1, WebPDemuxGetChunk(dmux, "ICCP", 1, &citer)) << icc_xmp_file;
  EXPECT_EQ(0, WebPDemuxNextChunk(&citer));
  EXPECT_EQ(0, WebPDemuxPrevChunk(&citer));
  citer.private_ = nullptr;
  EXPECT_EQ(0, WebPDemuxNextChunk(&citer));

  WebPDemuxReleaseChunkIterator(&citer);
  WebPDemuxDelete(dmux);
  delete[] data.bytes;
}

TEST(DemuxAPITest, GetVersion) {
  // Check that version is >= 0.1.0
  EXPECT_LE(0x000100, WebPGetDemuxVersion())
      << "Bad demux version number returned";
}

TEST(WebPGetInfo, PartialData) {
  static const WebPFileInfo kFiles[] = {
      {"examples/test.webp", 128, 128, 0, false},     // lossy
      {"test.webp", 128, 128, 0, false},              // lossy + unknown chunks
      {"lossy_alpha1.webp", 1000, 307, 1, false},     // lossy + alpha
      {"lossless_vec_1_0.webp", 16, 16, 1, false},    // lossless + alpha
      {"anim_blend_test2.webp", 624, 624, 1, false},  // animated + alpha
      {"icc_xmp_ex.webp", 500, 260, 0, false},        // lossy + ICCP + XMP
  };

  for (size_t i = 0; i < std::size(kFiles); ++i) {
    CheckPartialWebPGetInfo(kFiles[i]);
  }
}

TEST(DemuxAPITest, DuplicateAlphChunkRejected) {
  // RIFF WEBP with VP8X (alpha flag set) followed by two ALPH chunks.
  const uint8_t dup_alph[] = {'R',  'I', 'F', 'F', 38,  0,   0,  0, 'W', 'E',
                              'B',  'P', 'V', 'P', '8', 'X', 10, 0, 0,   0,
                              0x10, 0,   0,   0,   0,   0,   0,  0, 0,   0,
                              'A',  'L', 'P', 'H', 2,   0,   0,  0, 0,   0,
                              'A',  'L', 'P', 'H', 2,   0,   0,  0, 0,   0};
  const WebPData data = {dup_alph, sizeof(dup_alph)};
  EXPECT_EQ(nullptr, WebPDemux(&data));
}

// WebPDemuxNextChunk() and WebPDemuxPrevChunk() must not dereference
// iter->chunk.bytes - CHUNK_HEADER_SIZE when iter->chunk.bytes is NULL (e.g.
// after a failed WebPDemuxGetChunk() on a demuxer with other chunks).
TEST(DemuxAPITest, ChunkIteratorAfterFailedGetChunk) {
  const uint8_t webp_with_xmp[] = {
      'R', 'I', 'F', 'F', 48,  0,   0,    0, 'W', 'E', 'B',  'P', 'V', 'P',
      '8', 'X', 10,  0,   0,   0,   0x04, 0, 0,   0,   0,    0,   0,   0,
      0,   0,   'V', 'P', '8', 'L', 5,    0, 0,   0,   0x2f, 0,   0,   0,
      0,   0,   'X', 'M', 'P', ' ', 4,    0, 0,   0,   't',  'e', 's', 't'};
  const WebPData data = {webp_with_xmp, sizeof(webp_with_xmp)};
  WebPDemuxer* const demux = WebPDemux(&data);
  ASSERT_NE(demux, nullptr);

  WebPChunkIterator chunk_iter;
  ASSERT_EQ(WebPDemuxGetChunk(demux, "EXIF", 1, &chunk_iter), 0);
  EXPECT_EQ(WebPDemuxNextChunk(&chunk_iter), 0);
  EXPECT_EQ(WebPDemuxPrevChunk(&chunk_iter), 0);

  // Also cover WebPDemuxPrevChunk() when chunk_num > 1 with NULL chunk.bytes.
  chunk_iter.chunk_num = 2;
  EXPECT_EQ(WebPDemuxPrevChunk(&chunk_iter), 0);
  WebPDemuxReleaseChunkIterator(&chunk_iter);
  WebPDemuxDelete(demux);
}
