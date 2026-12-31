// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Defensive bounds and overflow unit tests for examples/webpinfo.c.

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "gtest/gtest.h"

int webpinfo_test_main(int argc, const char* argv[]);
#define main webpinfo_test_main
#include "examples/webpinfo.c"
#undef main

namespace {

TEST(WebPInfoUnitTest, AnalyzeWebPRejectsNullAndTruncated) {
  WebPInfo info;
  WebPInfoInit(&info);
  info.quiet = 1;
  info.parse_bitstream = 1;

  EXPECT_EQ(AnalyzeWebP(nullptr, nullptr), WEBP_INFO_INVALID_PARAM);
  EXPECT_EQ(AnalyzeWebP(&info, nullptr), WEBP_INFO_INVALID_PARAM);

  const WebPData null_nonzero = {nullptr, 64};
  EXPECT_EQ(AnalyzeWebP(&info, &null_nonzero), WEBP_INFO_INVALID_PARAM);

  const WebPData null_zero = {nullptr, 0};
  EXPECT_EQ(AnalyzeWebP(&info, &null_zero), WEBP_INFO_TRUNCATED_DATA);
}

TEST(WebPInfoUnitTest, ParseLossyHeaderRuntimeBoundsAndLargeSize) {
  WebPInfo info;
  WebPInfoInit(&info);
  info.quiet = 1;
  info.show_diagnosis = 0;

  // Null / truncated chunk sizes (< CHUNK_HEADER_SIZE + 10) must fail cleanly
  // at runtime without dereferencing payload or hitting debug-only asserts.
  EXPECT_EQ(ParseLossyHeader(nullptr, &info), WEBP_INFO_TRUNCATED_DATA);

  ChunkData chunk;
  memset(&chunk, 0, sizeof(chunk));
  EXPECT_EQ(ParseLossyHeader(&chunk, &info), WEBP_INFO_TRUNCATED_DATA);

  const uint8_t tiny[4] = {0, 0, 0, 0};
  chunk.payload = tiny;
  chunk.size = CHUNK_HEADER_SIZE + 2;
  EXPECT_EQ(ParseLossyHeader(&chunk, &info), WEBP_INFO_TRUNCATED_DATA);

  // Minimal valid VP8 keyframe header with partition0_length = 10 and
  // num_parts = 1 (0 extra partition size bytes), claiming data_size > INT_MAX
  // on 64-bit platforms. Previously (int)(data_size - partition0_length)
  // truncated to a negative int and falsely rejected the chunk.
  if (sizeof(size_t) > sizeof(int)) {
    // Frame tag: key_frame=1 (bit0=0), profile=0, display=1 (bit4=1),
    // partition0_length=10 (bits5..23 = 10 -> 0x150).
    // Followed by 7-byte keyframe header (9d 01 2a + 16x16) and 16 zero bytes
    // (colorspace=0, clamp=0, use_segment=0, simple_filter=0, level=0,
    // sharpness=0, use_lf_delta=0, num_parts=0 -> 1 partition, quantizer=0).
    uint8_t vp8_payload[32];
    memset(vp8_payload, 0, sizeof(vp8_payload));
    vp8_payload[0] = 0x50;
    vp8_payload[1] = 0x01;
    vp8_payload[2] = 0x00;
    vp8_payload[3] = 0x9d;
    vp8_payload[4] = 0x01;
    vp8_payload[5] = 0x2a;
    vp8_payload[6] = 0x10;
    vp8_payload[7] = 0x00;
    vp8_payload[8] = 0x10;
    vp8_payload[9] = 0x00;

    chunk.payload = vp8_payload;
    chunk.size = static_cast<size_t>(INT_MAX) + 100u;
    EXPECT_EQ(ParseLossyHeader(&chunk, &info), WEBP_INFO_OK);
  }
}

TEST(WebPInfoUnitTest, ParseLosslessAndAlphaHeaderRejectShortChunks) {
  WebPInfo info;
  WebPInfoInit(&info);
  info.quiet = 1;

  const uint8_t buf[8] = {0};
  ChunkData chunk;
  memset(&chunk, 0, sizeof(chunk));
  chunk.payload = buf;
  chunk.size = 4;  // Smaller than CHUNK_HEADER_SIZE (8).
  EXPECT_EQ(ParseLosslessHeader(&chunk, &info), WEBP_INFO_TRUNCATED_DATA);
  EXPECT_EQ(ParseAlphaHeader(&chunk, &info), WEBP_INFO_TRUNCATED_DATA);

  chunk.size = CHUNK_HEADER_SIZE + ALPHA_HEADER_LEN;
  EXPECT_EQ(ParseAlphaHeader(&chunk, &info), WEBP_INFO_TRUNCATED_DATA);
}

TEST(WebPInfoUnitTest, ParseChunkRejectsUint32MaxPayloadWithoutWrap) {
  WebPInfo info;
  WebPInfoInit(&info);
  info.quiet = 1;

  // Chunk header with fourcc "JUNK" and payload_size = 0xFFFFFFFFu.
  // Previously payload_size + (payload_size & 1) wrapped to 0 before the
  // MAX_CHUNK_PAYLOAD check.
  const uint8_t raw[12] = {'J',  'U',  'N',  'K',  0xff, 0xff,
                           0xff, 0xff, 0x00, 0x00, 0x00, 0x00};
  const WebPData webp_data = {raw, sizeof(raw)};
  MemBuffer mem;
  ChunkData chunk;
  InitMemBuffer(&mem, &webp_data);
  EXPECT_EQ(ParseChunk(&info, &mem, &chunk), WEBP_INFO_INVALID_PARAM);
}

TEST(WebPInfoUnitTest, ProcessChunkHandlesUnknownLargeOffsets) {
  WebPInfo info;
  WebPInfoInit(&info);
  info.quiet = 1;
  info.show_diagnosis = 1;

  ChunkData chunk;
  memset(&chunk, 0, sizeof(chunk));
  chunk.id = CHUNK_UNKNOWN;
  chunk.offset = 0xfffffff0u;
  chunk.size = 0xfffffff0u;
  EXPECT_EQ(ProcessChunk(&chunk, &info), WEBP_INFO_OK);
  EXPECT_EQ(info.num_warnings, 1);

  chunk.offset = 0;
  chunk.size = 8;
  EXPECT_EQ(ProcessChunk(&chunk, &info), WEBP_INFO_OK);
  EXPECT_EQ(info.num_warnings, 2);
}

}  // namespace
