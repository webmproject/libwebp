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
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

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

namespace {

void AppendLE24(uint32_t value, std::vector<uint8_t>* out) {
  out->push_back(static_cast<uint8_t>(value & 0xff));
  out->push_back(static_cast<uint8_t>((value >> 8) & 0xff));
  out->push_back(static_cast<uint8_t>((value >> 16) & 0xff));
}

void AppendLE32(uint32_t value, std::vector<uint8_t>* out) {
  out->push_back(static_cast<uint8_t>(value & 0xff));
  out->push_back(static_cast<uint8_t>((value >> 8) & 0xff));
  out->push_back(static_cast<uint8_t>((value >> 16) & 0xff));
  out->push_back(static_cast<uint8_t>((value >> 24) & 0xff));
}

void AppendChunkHeader(const char fourcc[4], uint32_t payload_size,
                       std::vector<uint8_t>* out) {
  out->insert(out->end(), fourcc, fourcc + 4);
  AppendLE32(payload_size, out);
}

void AppendChunk(const char fourcc[4], const std::vector<uint8_t>& payload,
                 std::vector<uint8_t>* out) {
  AppendChunkHeader(fourcc, static_cast<uint32_t>(payload.size()), out);
  out->insert(out->end(), payload.begin(), payload.end());
  if (payload.size() & 1) out->push_back(0);
}

void AppendChunkStr(const char fourcc[4], const std::string& payload,
                    std::vector<uint8_t>* out) {
  AppendChunk(fourcc, std::vector<uint8_t>(payload.begin(), payload.end()),
              out);
}

// Builds a valid 1x1 ANMF payload consisting of the 16-byte ANMF header, a
// minimal 1x1 VP8L image sub-chunk, and optional trailing bytes inside ANMF.
std::vector<uint8_t> MakeAnmfPayload(const std::vector<uint8_t>& trailing) {
  std::vector<uint8_t> payload;
  AppendLE24(0, &payload);   // x_offset = 0
  AppendLE24(0, &payload);   // y_offset = 0
  AppendLE24(0, &payload);   // width = 1
  AppendLE24(0, &payload);   // height = 1
  AppendLE24(10, &payload);  // duration = 10ms
  payload.push_back(0);      // blend + dispose flags
  // Minimal 1x1 lossless bitstream header (5 bytes, padded to 6).
  const std::vector<uint8_t> vp8l = {0x2f, 0x00, 0x00, 0x00, 0x00};
  AppendChunk("VP8L", vp8l, &payload);
  payload.insert(payload.end(), trailing.begin(), trailing.end());
  return payload;
}

std::vector<uint8_t> BuildAnimatedWebP(
    uint8_t vp8x_flags, const std::vector<uint8_t>& frame1_trailing,
    const std::vector<uint8_t>& top_level_trailing) {
  std::vector<uint8_t> body = {'W', 'E', 'B', 'P'};
  const std::vector<uint8_t> vp8x = {vp8x_flags, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  AppendChunk("VP8X", vp8x, &body);
  const std::vector<uint8_t> anim(ANIM_CHUNK_SIZE, 0);
  AppendChunk("ANIM", anim, &body);
  AppendChunk("ANMF", MakeAnmfPayload(frame1_trailing), &body);
  AppendChunk("ANMF", MakeAnmfPayload({}), &body);
  body.insert(body.end(), top_level_trailing.begin(), top_level_trailing.end());

  std::vector<uint8_t> riff;
  AppendChunk("RIFF", body, &riff);
  return riff;
}

}  // namespace

TEST(DemuxAPITest, AnmfTrailingUnknownChunksIgnoredAtTopLevel) {
  std::vector<uint8_t> frame1_trailing;
  AppendChunkStr("UNKN", "abc", &frame1_trailing);  // odd size
  AppendChunkStr("ZERO", "", &frame1_trailing);     // empty payload
  AppendChunkStr("FOO2", "1234", &frame1_trailing);

  std::vector<uint8_t> top_level;
  AppendChunkStr("EXIF", "real_exif", &top_level);
  AppendChunkStr("TOP1", "top_unknown", &top_level);

  const std::vector<uint8_t> webp =
      BuildAnimatedWebP(ANIMATION_FLAG | EXIF_FLAG, frame1_trailing, top_level);
  const WebPData data = {webp.data(), webp.size()};

  WebPDemuxer* const dmux = WebPDemux(&data);
  ASSERT_NE(dmux, nullptr);
  EXPECT_EQ(WebPDemuxGetI(dmux, WEBP_FF_FRAME_COUNT), 2u);

  // Frame-local unknown chunks inside ANMF must not appear at top level.
  WebPChunkIterator iter;
  EXPECT_EQ(WebPDemuxGetChunk(dmux, "UNKN", 1, &iter), 0);
  EXPECT_EQ(WebPDemuxGetChunk(dmux, "ZERO", 1, &iter), 0);
  EXPECT_EQ(WebPDemuxGetChunk(dmux, "FOO2", 1, &iter), 0);

  // Real top-level metadata and unknown chunks remain accessible.
  ASSERT_EQ(WebPDemuxGetChunk(dmux, "EXIF", 1, &iter), 1);
  EXPECT_EQ(iter.num_chunks, 1);
  EXPECT_EQ(iter.chunk.size, 9u);
  EXPECT_EQ(memcmp(iter.chunk.bytes, "real_exif", 9), 0);
  WebPDemuxReleaseChunkIterator(&iter);

  ASSERT_EQ(WebPDemuxGetChunk(dmux, "TOP1", 1, &iter), 1);
  EXPECT_EQ(iter.num_chunks, 1);
  EXPECT_EQ(iter.chunk.size, 11u);
  EXPECT_EQ(memcmp(iter.chunk.bytes, "top_unknown", 11), 0);
  WebPDemuxReleaseChunkIterator(&iter);

  WebPDemuxDelete(dmux);

  // Partial demuxing should succeed across all prefix sizes >= RIFF+chunk hdr.
  const size_t min_size = RIFF_HEADER_SIZE + CHUNK_HEADER_SIZE;
  for (size_t prefix = min_size; prefix <= webp.size(); ++prefix) {
    const WebPData partial_data = {webp.data(), prefix};
    WebPDemuxState state = WEBP_DEMUX_PARSE_ERROR;
    WebPDemuxer* const partial = WebPDemuxPartial(&partial_data, &state);
    ASSERT_NE(partial, nullptr) << "prefix=" << prefix;
    EXPECT_NE(state, WEBP_DEMUX_PARSE_ERROR) << "prefix=" << prefix;
    WebPDemuxDelete(partial);
  }
}

TEST(DemuxAPITest, AnmfTrailingKnownChunksRejected) {
  // Known chunks (EXIF, XMP , ICCP, nested ANMF, ANIM, VP8X, VP8L, VP8 , ALPH)
  // are forbidden inside ANMF after the image sub-chunk.
  const struct {
    const char* fourcc;
    uint8_t extra_vp8x_flag;
    std::string payload;
  } kForbiddenSubchunks[] = {
      {"EXIF", EXIF_FLAG, "hidden_exif"},
      {"EXIF", 0, "hidden_exif"},
      {"XMP ", XMP_FLAG, "hidden_xmp"},
      {"ICCP", ICCP_FLAG, "hidden_iccp"},
      {"ANIM", 0, std::string(ANIM_CHUNK_SIZE, '\0')},
      {"VP8X", 0, std::string(VP8X_CHUNK_SIZE, '\0')},
      {"VP8L", 0, std::string("\x2f\x00\x00\x00\x00", 5)},
      {"VP8 ", 0, std::string("\x10\x00\x00\x9d\x01\x2a\x01\x00\x01\x00", 10)},
      {"ALPH", ALPHA_FLAG, std::string("\x00\x00", 2)},
  };

  for (const auto& tc : kForbiddenSubchunks) {
    SCOPED_TRACE(tc.fourcc);
    std::vector<uint8_t> frame1_trailing;
    AppendChunkStr(tc.fourcc, tc.payload, &frame1_trailing);

    std::vector<uint8_t> top_level;
    if (tc.extra_vp8x_flag == EXIF_FLAG) {
      AppendChunkStr("EXIF", "real_exif", &top_level);
    }

    const std::vector<uint8_t> webp = BuildAnimatedWebP(
        ANIMATION_FLAG | tc.extra_vp8x_flag, frame1_trailing, top_level);
    const WebPData data = {webp.data(), webp.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);

    WebPDemuxState state = WEBP_DEMUX_DONE;
    EXPECT_EQ(WebPDemuxPartial(&data, &state), nullptr);
    EXPECT_EQ(state, WEBP_DEMUX_PARSE_ERROR);
  }

  // Duplicate ALPH after ALPH + VP8 inside ANMF must also be rejected.
  {
    std::vector<uint8_t> anmf;
    AppendLE24(0, &anmf);
    AppendLE24(0, &anmf);
    AppendLE24(0, &anmf);
    AppendLE24(0, &anmf);
    AppendLE24(10, &anmf);
    anmf.push_back(0);
    AppendChunkStr("ALPH", std::string("\x00\x00", 2), &anmf);
    AppendChunkStr("VP8 ",
                   std::string("\x10\x00\x00\x9d\x01\x2a\x01\x00\x01\x00", 10),
                   &anmf);
    AppendChunkStr("ALPH", std::string("\x00\x00", 2), &anmf);

    std::vector<uint8_t> body = {'W', 'E', 'B', 'P'};
    const std::vector<uint8_t> vp8x = {
        ANIMATION_FLAG | ALPHA_FLAG, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    AppendChunk("VP8X", vp8x, &body);
    AppendChunk("ANIM", std::vector<uint8_t>(ANIM_CHUNK_SIZE, 0), &body);
    AppendChunk("ANMF", anmf, &body);
    std::vector<uint8_t> riff;
    AppendChunk("RIFF", body, &riff);
    const WebPData data = {riff.data(), riff.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);
  }

  // Known chunk hidden after a valid unknown chunk inside ANMF is also
  // rejected.
  {
    std::vector<uint8_t> frame1_trailing;
    AppendChunkStr("UNKN", "ok", &frame1_trailing);
    AppendChunkStr("EXIF", "hidden", &frame1_trailing);
    const std::vector<uint8_t> webp =
        BuildAnimatedWebP(ANIMATION_FLAG | EXIF_FLAG, frame1_trailing, {});
    const WebPData data = {webp.data(), webp.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);
  }

  // Nested ANMF inside ANMF must be rejected rather than counted as a frame.
  {
    std::vector<uint8_t> frame1_trailing;
    AppendChunk("ANMF", MakeAnmfPayload({}), &frame1_trailing);
    const std::vector<uint8_t> webp =
        BuildAnimatedWebP(ANIMATION_FLAG, frame1_trailing, {});
    const WebPData data = {webp.data(), webp.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);

    WebPDemuxState state = WEBP_DEMUX_DONE;
    EXPECT_EQ(WebPDemuxPartial(&data, &state), nullptr);
    EXPECT_EQ(state, WEBP_DEMUX_PARSE_ERROR);
  }
}

TEST(DemuxAPITest, AnmfTrailingOversizedOrTruncatedChunkRejected) {
  // Trailing chunk header whose declared size extends past the ANMF end (into
  // the following real ANMF frame) must be rejected.
  for (const char* fourcc : {"EXIF", "UNKN"}) {
    SCOPED_TRACE(fourcc);
    std::vector<uint8_t> frame1_trailing;
    // Frame 2 is 38 bytes (8 header + 16 ANMF hdr + 14 VP8L); declare a size
    // that would swallow frame 2 while staying inside the RIFF size.
    AppendChunkHeader(fourcc, 38, &frame1_trailing);

    const std::vector<uint8_t> webp =
        BuildAnimatedWebP(ANIMATION_FLAG | EXIF_FLAG, frame1_trailing, {});
    const WebPData data = {webp.data(), webp.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);
  }

  // Oversized unknown chunk following a valid unknown chunk inside ANMF.
  {
    std::vector<uint8_t> frame1_trailing;
    AppendChunkStr("UNKN", "ok", &frame1_trailing);
    AppendChunkHeader("UNK2", 38, &frame1_trailing);
    const std::vector<uint8_t> webp =
        BuildAnimatedWebP(ANIMATION_FLAG, frame1_trailing, {});
    const WebPData data = {webp.data(), webp.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);
  }

  // Truncated trailing bytes (< CHUNK_HEADER_SIZE) inside ANMF must be
  // rejected in both full and partial demux modes.
  for (const bool after_unknown : {false, true}) {
    std::vector<uint8_t> frame1_trailing;
    if (after_unknown) AppendChunkStr("UNKN", "ok", &frame1_trailing);
    frame1_trailing.insert(frame1_trailing.end(), {'J', 'U', 'N', 'K'});
    const std::vector<uint8_t> webp =
        BuildAnimatedWebP(ANIMATION_FLAG, frame1_trailing, {});
    const WebPData data = {webp.data(), webp.size()};
    EXPECT_EQ(WebPDemux(&data), nullptr);

    // Truncate inside frame 2 so partial == 1 while frame 1 is complete.
    const WebPData partial_data = {webp.data(), webp.size() - 10};
    WebPDemuxState state = WEBP_DEMUX_DONE;
    EXPECT_EQ(WebPDemuxPartial(&partial_data, &state), nullptr);
    EXPECT_EQ(state, WEBP_DEMUX_PARSE_ERROR);
  }

  // Zero-payload ANMF (chunk_size == ANMF_CHUNK_SIZE) must fail with
  // PARSE_ERROR even when followed by fewer than CHUNK_HEADER_SIZE bytes in a
  // partial buffer.
  {
    std::vector<uint8_t> body = {'W', 'E', 'B', 'P'};
    const std::vector<uint8_t> vp8x = {
        ANIMATION_FLAG, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    AppendChunk("VP8X", vp8x, &body);
    AppendChunk("ANIM", std::vector<uint8_t>(ANIM_CHUNK_SIZE, 0), &body);
    AppendChunk("ANMF", std::vector<uint8_t>(ANMF_CHUNK_SIZE, 0), &body);
    // Add a dummy trailing chunk so RIFF size exceeds the partial prefix.
    AppendChunkStr("UNKN", "0123456789", &body);
    std::vector<uint8_t> riff;
    AppendChunk("RIFF", body, &riff);

    // Provide through ANMF header plus 4 bytes (< CHUNK_HEADER_SIZE) of the
    // following chunk.
    const size_t prefix = riff.size() - 14;
    const WebPData partial_data = {riff.data(), prefix};
    WebPDemuxState state = WEBP_DEMUX_DONE;
    EXPECT_EQ(WebPDemuxPartial(&partial_data, &state), nullptr);
    EXPECT_EQ(state, WEBP_DEMUX_PARSE_ERROR);
  }
}

TEST(DemuxAPITest, DuplicateSingletonChunksIgnored) {
  struct ChunkCase {
    const char* fourcc;
    uint8_t flag;
  };
  struct Variant {
    uint8_t flags;
    int count;
    int stored;
  };
  for (const ChunkCase& tc :
       {ChunkCase{"ICCP", ICCP_FLAG}, ChunkCase{"EXIF", EXIF_FLAG},
        ChunkCase{"XMP ", XMP_FLAG}}) {
    SCOPED_TRACE(tc.fourcc);
    // RFC 9649: readers MAY ignore all except the first 'ICCP', 'EXIF', or
    // 'XMP ' chunk. A chunk without its flag is ignored, and a flag without
    // its chunk is not fatal.
    for (const Variant& variant :
         {Variant{tc.flag, 2, 1}, Variant{0, 1, 0}, Variant{tc.flag, 0, 0}}) {
      std::vector<uint8_t> body = {'W', 'E', 'B', 'P'};
      const std::vector<uint8_t> vp8x = {
          variant.flags, 0, 0, 0, 0, 0, 0, 0, 0, 0};
      AppendChunk("VP8X", vp8x, &body);
      if (variant.count > 0) AppendChunkStr(tc.fourcc, "first", &body);
      if (variant.count > 1) AppendChunkStr(tc.fourcc, "second", &body);
      AppendChunk("VP8L", {0x2f, 0, 0, 0, 0}, &body);
      std::vector<uint8_t> riff;
      AppendChunkStr(
          "RIFF",
          std::string(reinterpret_cast<const char*>(body.data()), body.size()),
          &riff);
      WebPData data = {riff.data(), riff.size()};
      WebPDemuxer* const dmux = WebPDemux(&data);
      ASSERT_NE(dmux, nullptr);
      WebPChunkIterator iter;
      EXPECT_EQ(WebPDemuxGetChunk(dmux, tc.fourcc, 1, &iter), variant.stored);
      if (variant.stored) {
        EXPECT_EQ(iter.num_chunks, 1);
        EXPECT_EQ(iter.chunk.size, 5u);
        EXPECT_EQ(memcmp(iter.chunk.bytes, "first", 5), 0);
        WebPDemuxReleaseChunkIterator(&iter);
      }
      WebPDemuxDelete(dmux);
    }
  }

  // A second 'ANIM' chunk is ignored; the first one wins.
  std::vector<uint8_t> anim(ANIM_CHUNK_SIZE, 0);
  anim[4] = 7;  // loop count of the duplicate
  std::vector<uint8_t> trailing;
  AppendChunk("ANIM", anim, &trailing);
  std::vector<uint8_t> webp = BuildAnimatedWebP(ANIMATION_FLAG, {}, trailing);
  WebPData data = {webp.data(), webp.size()};
  WebPDemuxer* dmux = WebPDemux(&data);
  ASSERT_NE(dmux, nullptr);
  EXPECT_EQ(WebPDemuxGetI(dmux, WEBP_FF_FRAME_COUNT), 2u);
  EXPECT_EQ(WebPDemuxGetI(dmux, WEBP_FF_LOOP_COUNT), 0u);
  WebPDemuxDelete(dmux);

  // RFC 9649: an 'ANIM' chunk without the Animation flag MUST be ignored,
  // so a still image carrying one still parses.
  std::vector<uint8_t> body = {'W', 'E', 'B', 'P'};
  const std::vector<uint8_t> vp8x = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  AppendChunk("VP8X", vp8x, &body);
  AppendChunk("ANIM", anim, &body);
  AppendChunk("VP8L", {0x2f, 0, 0, 0, 0}, &body);
  std::vector<uint8_t> riff;
  AppendChunkStr(
      "RIFF",
      std::string(reinterpret_cast<const char*>(body.data()), body.size()),
      &riff);
  data = {riff.data(), riff.size()};
  dmux = WebPDemux(&data);
  ASSERT_NE(dmux, nullptr);
  EXPECT_EQ(WebPDemuxGetI(dmux, WEBP_FF_FRAME_COUNT), 1u);
  WebPDemuxDelete(dmux);

  // 'ANMF' chunks without the Animation flag are still invalid.
  webp = BuildAnimatedWebP(0, {}, {});
  data = {webp.data(), webp.size()};
  EXPECT_EQ(WebPDemux(&data), nullptr);
}
