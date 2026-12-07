// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Decode all frames of the given (possibly animated) WebP file N times.
// For profiling only and assumes all files are valid.
//
// example: test_anim_dec_speed foo.webp bar.webp -num_tests 20

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/check.h"
#include "absl/strings/str_format.h"
#include "absl/strings/str_split.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "src/webp/demux.h"
#include "src/webp/mux_types.h"
#include "tests/file_utils.h"

using std::vector;
using testing::ReadFileToStringOrDie;

ABSL_FLAG(int, num_tests, 30, "Number of decoding loops to perform.");
ABSL_FLAG(std::string, image_list_file, "",
          "The file from which to read the list of images. The file should "
          "contain one file path per line. If this string is empty, the "
          "image list would be read from command-line arguments.");
ABSL_FLAG(bool, print_filename, false,
          "If true, print the name of the file being tested.");

int main(int argc, char* argv[]) {
  std::vector<char*> positional_args = absl::ParseCommandLine(argc, argv);

  vector<std::string> image_list;
  if (absl::GetFlag(FLAGS_image_list_file)
          .empty()) {  // Read image list from command-line.
    image_list.assign(positional_args.begin() + 1, positional_args.end());
  } else {  // Read image list from file.
    std::string tmp;
    ReadFileToStringOrDie(absl::GetFlag(FLAGS_image_list_file), &tmp);
    image_list = absl::StrSplit(tmp, '\n', absl::SkipEmpty());
  }

  uint64_t demuxing_time = 0;
  uint64_t getframe_time = 0;
  uint64_t decode_time = 0;
  size_t num_anim_frames = 0;
  for (size_t i = 0; i < image_list.size(); ++i) {
    std::string input_image;
    ReadFileToStringOrDie(image_list[i], &input_image);
    if (absl::GetFlag(FLAGS_print_filename)) {
      printf("Testing file %s\n", image_list[i].c_str());
    }
    const WebPData webp_data = {
        reinterpret_cast<const uint8_t*>(input_image.data()),
        input_image.size()};

    for (int n = 0; n < absl::GetFlag(FLAGS_num_tests); ++n) {
      // Create demux.
      uint64_t start_time = absl::ToUnixMillis(absl::Now());
      WebPDemuxer* demux = WebPDemux(&webp_data);
      demuxing_time += absl::ToUnixMillis(absl::Now()) - start_time;
      CHECK(demux != nullptr);

      // Decode all frames.
      WebPIterator iter;
      start_time = absl::ToUnixMillis(absl::Now());
      EXPECT_TRUE(WebPDemuxGetFrame(demux, 1, &iter));
      getframe_time += absl::ToUnixMillis(absl::Now()) - start_time;

      int have_next = true;
      while (have_next) {
        EXPECT_TRUE(iter.complete);
        start_time = absl::ToUnixMillis(absl::Now());
        uint8_t* const output =
            WebPDecodeRGBA(iter.fragment.bytes, iter.fragment.size, NULL, NULL);
        decode_time += absl::ToUnixMillis(absl::Now()) - start_time;
        CHECK(output != nullptr);
        if (n == 0) ++num_anim_frames;
        free(output);

        start_time = absl::ToUnixMillis(absl::Now());
        have_next = WebPDemuxNextFrame(&iter);
        getframe_time += absl::ToUnixMillis(absl::Now()) - start_time;
      }
      WebPDemuxReleaseIterator(&iter);
      WebPDemuxDelete(demux);
    }
  }

  if (!image_list.empty() && absl::GetFlag(FLAGS_num_tests) > 0) {
    const uint64_t total_time = demuxing_time + getframe_time + decode_time;
    absl::PrintF("%u images (%u frames), %d loops => Total time: %u ms\n",
                 image_list.size(), num_anim_frames,
                 absl::GetFlag(FLAGS_num_tests), total_time);
    absl::PrintF("Demuxing time: %u ms\n", demuxing_time);
    absl::PrintF("GetFrame() time: %u ms\n", getframe_time);
    absl::PrintF("Decode time: %u ms\n", decode_time);
  }
}
