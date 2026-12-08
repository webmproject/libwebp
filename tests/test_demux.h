// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for WebPDemux API unit tests.

#ifndef WEBP_TESTS_TEST_DEMUX_H_
#define WEBP_TESTS_TEST_DEMUX_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "absl/cleanup/cleanup.h"
#include "absl/log/check.h"
#include "absl/strings/str_format.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/demux.h"
#include "src/webp/format_constants.h"
#include "src/webp/mux_types.h"
#include "tests/file_utils.h"

struct WebPFileInfo {
  const char* filename;
  int width;
  int height;
  int has_alpha;
  bool full_file_is_invalid;
};

struct DataOffset {
  int start, size;
};

inline void ReadDemuxData(const char* const testfile, WebPData* const data) {
  CHECK(data != nullptr);

  std::string data_str;
  testing::ReadTestFileToStringOrDie(testfile, &data_str);

  data->size = data_str.size();
  data->bytes = new uint8_t[data->size];
  memcpy(const_cast<uint8_t*>(data->bytes), data_str.c_str(), data_str.size());
}

inline void CheckHeaderlessDemux(bool expect_success, const char* files[],
                                 int files_size, const DataOffset offsets[],
                                 int offsets_size) {
  for (int i = 0; i < files_size; ++i) {
    const char* const file = files[i];
    WebPData data;
    ReadDemuxData(file, &data);
    for (int j = 0; j < offsets_size; ++j) {
      WebPDemuxState state = WEBP_DEMUX_DONE;
      for (int partial = 0; partial <= 1; ++partial) {
        const std::string info =
            absl::StrFormat("%s: (start:%d, size:%d, partial:%d)", file,
                            offsets[j].start, offsets[j].size, partial);
        SCOPED_TRACE(info);
        ASSERT_GE(offsets[j].start, 0);
        const size_t start = static_cast<size_t>(offsets[j].start);
        ASSERT_LE(start, data.size);
        WebPData adjusted_data;
        std::vector<uint8_t> padded;
        if (offsets[j].size >= 0) {
          ASSERT_GE(offsets[j].size, offsets[j].start);
          const size_t size_trim = static_cast<size_t>(offsets[j].size);
          ASSERT_LE(size_trim, data.size);
          adjusted_data.bytes = data.bytes + start;
          adjusted_data.size = data.size - size_trim;
        } else {
          const size_t extra =
              static_cast<size_t>(-static_cast<int64_t>(offsets[j].size));
          const size_t adjusted_size = data.size + extra;
          padded.assign(start + adjusted_size, 0);
          if (data.size > 0) {
            memcpy(padded.data(), data.bytes, data.size);
          }
          adjusted_data.bytes = padded.data() + start;
          adjusted_data.size = adjusted_size;
        }
        WebPDemuxer* const dmux = partial
                                      ? WebPDemuxPartial(&adjusted_data, &state)
                                      : WebPDemux(&adjusted_data);
        if (expect_success) {
          ASSERT_TRUE(dmux != nullptr);
          EXPECT_EQ(WEBP_DEMUX_DONE, state);

          WebPIterator iter;
          EXPECT_EQ(1, WebPDemuxGetFrame(dmux, 1, &iter));
          EXPECT_EQ(1, iter.num_frames);
          EXPECT_EQ(0, iter.x_offset);
          EXPECT_EQ(0, iter.y_offset);
          EXPECT_GT(iter.width, 0);
          EXPECT_GT(iter.height, 0);
          EXPECT_EQ(1, iter.complete);
        } else {
          EXPECT_EQ(nullptr, dmux);
          if (partial) {
            EXPECT_EQ(WEBP_DEMUX_PARSE_ERROR, state);
          }
        }
        WebPDemuxDelete(dmux);
      }
    }
    delete[] data.bytes;
  }
}

inline void DoDecode(const WebPData& data, const char* const file, int frame,
                     int expected_w, int expected_h) {
  const std::string frame_info = absl::StrFormat("%s %d\n", file, frame);
  WebPDecoderConfig config;
  WebPDecBuffer* const output_buffer = &config.output;

  EXPECT_EQ(1, WebPInitDecoderConfig(&config));

  output_buffer->colorspace = MODE_RGBA;
  EXPECT_EQ(VP8_STATUS_OK, WebPDecode(data.bytes, data.size, &config))
      << frame_info;
  EXPECT_EQ(expected_w, output_buffer->width) << frame_info;
  EXPECT_EQ(expected_h, output_buffer->height) << frame_info;
  WebPFreeDecBuffer(output_buffer);
}

inline void CheckPartialWebPGetInfo(const WebPFileInfo& info) {
  SCOPED_TRACE(info.filename);
  const size_t min_size =
      RIFF_HEADER_SIZE + CHUNK_HEADER_SIZE + VP8X_CHUNK_SIZE;
  std::string webp;
  testing::ReadTestFileToStringOrDie(info.filename, &webp);
  ASSERT_GE(webp.size(), min_size);

  // mode 0: pass the minimum size required to identify the file as webp.
  // mode 1: inspect the full file.
  for (int i = 0; i <= 1; ++i) {
    const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
    const size_t data_size = (i == 1) ? webp.size() : min_size;

    int w, h;
    WebPBitstreamFeatures features;

    if (i == 1 && info.full_file_is_invalid) {
      EXPECT_EQ(0, WebPGetInfo(data, data_size, &w, &h));
      EXPECT_EQ(VP8_STATUS_BITSTREAM_ERROR,
                WebPGetFeatures(data, data_size, &features));
    } else {
      EXPECT_EQ(1, WebPGetInfo(data, data_size, &w, &h));
      EXPECT_EQ(VP8_STATUS_OK, WebPGetFeatures(data, data_size, &features));
      EXPECT_EQ(info.width, w);
      EXPECT_EQ(info.height, h);
      EXPECT_EQ(info.width, features.width);
      EXPECT_EQ(info.height, features.height);
      EXPECT_EQ(info.has_alpha, features.has_alpha);
    }
  }
}

inline void CheckParseValid(const char* const files[], size_t num_files) {
  for (size_t i = 0; i < num_files; ++i) {
    const char* const file = files[i];
    WebPData data;
    ReadDemuxData(file, &data);
    WebPDemuxer* const dmux = WebPDemux(&data);
    EXPECT_TRUE(dmux != nullptr) << file;

    WebPDemuxDelete(dmux);
    delete[] data.bytes;
  }
}

inline void CheckParseInvalid(const char* const files[], size_t num_files) {
  for (size_t i = 0; i < num_files; ++i) {
    const char* const file = files[i];
    WebPData data;
    ReadDemuxData(file, &data);
    WebPDemuxer* const dmux = WebPDemux(&data);
    EXPECT_EQ(nullptr, dmux) << file;

    WebPDemuxDelete(dmux);
    delete[] data.bytes;
  }
}

inline void CheckChunkIteration(const char* const icc_xmp_file) {
  const size_t kDataSignatureSize = 4;
  const struct ChunkInfo {
    const char* const fourcc;
    const char* const data_signature;
    size_t expected_size;
  } kChunkInfo[] = {
      {"ICCP", "\x00\x00\x02\x28", 552},
      {"XMP ", "\x3c\x3f\x78\x70", 1893},
      {nullptr, nullptr, 0},
  };
  WebPData data;
  ReadDemuxData(icc_xmp_file, &data);
  WebPDemuxer* const dmux = WebPDemux(&data);
  ASSERT_NE(dmux, nullptr) << icc_xmp_file;

  for (const ChunkInfo* ci = kChunkInfo; ci->fourcc != nullptr; ++ci) {
    WebPChunkIterator citer0, citer1;
    EXPECT_EQ(1, WebPDemuxGetChunk(dmux, ci->fourcc, 0, &citer0)) << ci->fourcc;
    EXPECT_EQ(1, WebPDemuxGetChunk(dmux, ci->fourcc, 1, &citer1)) << ci->fourcc;
    EXPECT_EQ(1, citer0.chunk_num) << ci->fourcc;
    EXPECT_EQ(1, citer0.num_chunks) << ci->fourcc;
    EXPECT_EQ(
        0, memcmp(ci->data_signature, citer0.chunk.bytes, kDataSignatureSize))
        << ci->fourcc;
    EXPECT_EQ(ci->expected_size, citer0.chunk.size) << ci->fourcc;
    for (int i = 0; i < 2; ++i) {
      const std::string info = absl::StrFormat("%s / %d\n", ci->fourcc, i);
      SCOPED_TRACE(info);
      EXPECT_EQ(citer0.chunk_num, citer1.chunk_num);
      EXPECT_EQ(citer0.num_chunks, citer1.num_chunks);
      EXPECT_EQ(citer0.chunk.bytes, citer1.chunk.bytes);
      EXPECT_EQ(citer0.chunk.size, citer1.chunk.size);

      EXPECT_EQ(0, WebPDemuxPrevChunk(&citer1));
    }
    EXPECT_EQ(0, WebPDemuxNextChunk(&citer1)) << ci->fourcc;
    WebPDemuxReleaseChunkIterator(&citer0);
    WebPDemuxReleaseChunkIterator(&citer1);
  }
  WebPDemuxDelete(dmux);
  delete[] data.bytes;
}

inline void CheckParsePartialFiles(const char* const files[],
                                   size_t num_files) {
  for (size_t i = 0; i < num_files; ++i) {
    const size_t min_size = RIFF_HEADER_SIZE + CHUNK_HEADER_SIZE;
    const char* const file = files[i];
    WebPDemuxState state;
    WebPData data;
    ReadDemuxData(file, &data);

    WebPDemuxer* const dmux = WebPDemuxPartial(&data, &state);
    EXPECT_TRUE(dmux != nullptr) << file;
    EXPECT_EQ(WEBP_DEMUX_DONE, state) << file;
    WebPDemuxDelete(dmux);

    WebPDemuxState expected_state = WEBP_DEMUX_PARSED_HEADER;
    for (data.size = data.size / 2; data.size > min_size; data.size /= 2) {
      WebPDemuxer* const dmux_partial = WebPDemuxPartial(&data, &state);
      EXPECT_TRUE(dmux_partial != nullptr) << file << " / " << data.size;
      // This size is adequate for VP8 as well.
      if (data.size < min_size + VP8X_CHUNK_SIZE) {
        expected_state = WEBP_DEMUX_PARSING_HEADER;
      }
      EXPECT_EQ(expected_state, state) << file << " / " << data.size;
      WebPDemuxDelete(dmux_partial);
    }

    for (data.size = 1; data.size < min_size; ++data.size) {
      EXPECT_EQ(nullptr, WebPDemuxPartial(&data, &state))
          << file << " / " << data.size;
    }
    delete[] data.bytes;
  }
}

struct DemuxGetIFileInfo {
  const char* name;
  uint32_t flags, width, height, loopct, bgcolor, num_frames;
  // Number of frames in a partial demux created from 'header_size' bytes of
  // data: 0 for files with VP8X, 1 for non-VP8X.
  uint32_t num_frames_partial;
};

inline void CheckDemuxGetI(const DemuxGetIFileInfo files[]) {
  const uint32_t bgcolor_def = 0xFFFFFFFF;  // White background by default.
  for (const DemuxGetIFileInfo* fi = files; fi->name != nullptr; ++fi) {
    const char* const file = fi->name;
    WebPData data;
    ReadDemuxData(file, &data);

    const size_t header_size =
        RIFF_HEADER_SIZE + CHUNK_HEADER_SIZE + VP8X_CHUNK_SIZE;
    WebPDemuxState state = WEBP_DEMUX_PARSED_HEADER;
    for (int partial = 0; partial <= 1; ++partial) {
      WebPDemuxer* const dmux =
          partial ? WebPDemuxPartial(&data, &state) : WebPDemux(&data);
      EXPECT_TRUE(dmux != nullptr) << file;
      EXPECT_EQ(WEBP_DEMUX_PARSED_HEADER, state) << file;
      EXPECT_EQ(fi->flags, WebPDemuxGetI(dmux, WEBP_FF_FORMAT_FLAGS)) << file;
      EXPECT_EQ(fi->width, WebPDemuxGetI(dmux, WEBP_FF_CANVAS_WIDTH)) << file;
      EXPECT_EQ(fi->height, WebPDemuxGetI(dmux, WEBP_FF_CANVAS_HEIGHT)) << file;
      if (partial) {
        EXPECT_EQ(1u, WebPDemuxGetI(dmux, WEBP_FF_LOOP_COUNT)) << file;
        EXPECT_EQ(bgcolor_def, WebPDemuxGetI(dmux, WEBP_FF_BACKGROUND_COLOR))
            << file;
        EXPECT_EQ(fi->num_frames_partial,
                  WebPDemuxGetI(dmux, WEBP_FF_FRAME_COUNT))
            << file;
      } else {
        EXPECT_EQ(fi->loopct, WebPDemuxGetI(dmux, WEBP_FF_LOOP_COUNT)) << file;
        EXPECT_EQ(fi->bgcolor, WebPDemuxGetI(dmux, WEBP_FF_BACKGROUND_COLOR))
            << file;
        EXPECT_EQ(fi->num_frames, WebPDemuxGetI(dmux, WEBP_FF_FRAME_COUNT))
            << file;
      }

      WebPDemuxDelete(dmux);

      // make a pass through supplying a minimal amount of data.
      EXPECT_GE(data.size, header_size) << file;
      data.size = std::min(data.size, header_size);
    }
    delete[] data.bytes;
  }
}

struct DemuxFrameIterFileInfo {
  const char* name;
  int num_frames;
  struct FragmentInfo {
    int x_offset, y_offset;
    int width, height, has_alpha;
    int duration;
  } frames[4];
};

inline void CheckDemuxFrameIteration(const DemuxFrameIterFileInfo info[]) {
  for (const DemuxFrameIterFileInfo* fi = info; fi->name != nullptr; ++fi) {
    const char* const file = fi->name;
    WebPData data;
    ReadDemuxData(file, &data);
    const std::unique_ptr<const uint8_t[]> data_bytes(data.bytes);
    const std::unique_ptr<WebPDemuxer, decltype(&WebPDemuxDelete)> dmux(
        WebPDemux(&data), &WebPDemuxDelete);
    ASSERT_TRUE(dmux != nullptr) << file;
    EXPECT_EQ(static_cast<uint32_t>(fi->num_frames),
              WebPDemuxGetI(dmux.get(), WEBP_FF_FRAME_COUNT))
        << file;

    WebPIterator iter;
    ASSERT_EQ(1, WebPDemuxGetFrame(dmux.get(), 1, &iter)) << file;
    const auto iter_cleaner =
        absl::MakeCleanup([&iter] { WebPDemuxReleaseIterator(&iter); });
    EXPECT_EQ(fi->num_frames, iter.num_frames) << file;

    ASSERT_LE(static_cast<size_t>(fi->num_frames), std::size(fi->frames));
    for (int done = 0; !done; done = !WebPDemuxNextFrame(&iter)) {
      ASSERT_GE(iter.frame_num, 1);
      ASSERT_LE(iter.frame_num, fi->num_frames);
      const DemuxFrameIterFileInfo::FragmentInfo* const frag =
          &fi->frames[iter.frame_num - 1];
      const std::string iter_info =
          absl::StrFormat("%s %d", file, iter.frame_num);
      EXPECT_EQ(frag->x_offset, iter.x_offset) << iter_info;
      EXPECT_EQ(frag->y_offset, iter.y_offset) << iter_info;
      EXPECT_EQ(frag->width, iter.width) << iter_info;
      EXPECT_EQ(frag->height, iter.height) << iter_info;
      EXPECT_EQ(frag->has_alpha, iter.has_alpha) << iter_info;
      EXPECT_EQ(frag->duration, iter.duration) << iter_info;
      EXPECT_EQ(WEBP_MUX_DISPOSE_NONE, iter.dispose_method) << iter_info;
      EXPECT_EQ(WEBP_MUX_BLEND, iter.blend_method) << iter_info;
      EXPECT_EQ(1, iter.complete) << iter_info;

      DoDecode(iter.fragment, file, iter.frame_num, iter.width, iter.height);
    }
    EXPECT_EQ(iter.frame_num, iter.num_frames) << file;
  }
}

#endif  // WEBP_TESTS_TEST_DEMUX_H_
