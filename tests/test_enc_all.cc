// Copyright 2013 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: skal@google.com (Pascal Massimino)
//
//  Exhaustive tests for WebP encoding.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "src/dsp/cpu.h"
#include "src/dsp/dsp.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

ABSL_FLAG(bool, dump, false,
          "If true, dump intermediate file as 'tmp%03d.webp'.");
ABSL_FLAG(bool, print_psnr, false,
          "If true, print each PSNR (and disable CHECKs).");

namespace {

class DistortionTest : public ::testing::TestWithParam<VP8CPUInfo> {
  void SetUp() override {
    VP8GetCPUInfo = GetParam();
    VP8SSIMDspInit();
  }
};

TEST_P(DistortionTest, TestDistortionCalculation) {
  // Exactness test: we compute the distortion for all sorts of dimensions, to
  // make sure the implementations are correct on boundaries and for odd sizes.
  for (int type : {0, 1, 2}) {
    std::vector<float> total_results(5, .0);
    for (int use_argb : {0, 1}) {
      for (int size = 1; size <= 67; ++size) {
        WebPPicture pic1, pic2;
        CHECK(WebPPictureInit(&pic1));
        CHECK(WebPPictureInit(&pic2));
        pic1.width = pic2.width = pic1.height = pic2.height = size;
        pic1.use_argb = pic2.use_argb = use_argb;
        CHECK(FillRandom(&pic1, size + 41352));
        CHECK(FillRandom(&pic2, size + 964316));
        std::vector<float> results(5);
        CHECK(WebPPictureDistortion(&pic1, &pic2, type, results.data()));
        for (int i = 0; i < 5; ++i) total_results[i] += results[i];
        WebPPictureFree(&pic1);
        WebPPictureFree(&pic2);
      }
    }
    const std::string crc = GetCRC32C(total_results);
    const std::string kCRCs[] = {
        "ff1bfefb",  // PSNR
        "960768be",  // SSIM
        "4725c986"   // LSIM
    };
    EXPECT_EQ(crc, kCRCs[type]);
  }
}

INSTANTIATE_TEST_SUITE_P(Tests, DistortionTest, ::testing::ValuesIn(kCPUInfos));

//------------------------------------------------------------------------------
// Exhaustive tests for WebP encoding across quality=0..100.

double GetPSNR(const uint8_t* a, const uint8_t* b, int width, int height,
               int channels) {
  double err2 = 0.;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      for (int j = 0; j < 3; ++j) {
        const int diff = a[(y * width + x) * channels + j] -
                         b[(y * width + x) * channels + j];
        err2 += diff * diff;
      }
    }
  }
  if (err2 == 0.) return 99.;
  const double count = 3. * width * height;
  return 10. * std::log10(count * 255. * 255. / err2);
}

void DistortionFromDecode(const WebPPicture& src, absl::string_view webp,
                          float disto[3]) {
  WebPPicture dst;
  CHECK(WebPPictureCopy(&src, &dst));

  WebPDecoderConfig config;
  CHECK(WebPInitDecoderConfig(&config));

  WebPDecBuffer* const output = &config.output;
  output->is_external_memory = 1;
  output->width = dst.width;
  output->height = dst.height;
  output->colorspace = (dst.a != nullptr) ? MODE_YUVA : MODE_YUV;

  WebPYUVABuffer* const buf = &output->u.YUVA;
  buf->y = dst.y;
  buf->y_stride = dst.y_stride;
  buf->y_size = static_cast<size_t>(buf->y_stride) * output->height;
  buf->u = dst.u;
  buf->u_stride = dst.uv_stride;
  buf->u_size = static_cast<size_t>(buf->u_stride) * ((output->height + 1) / 2);
  buf->v = dst.v;
  buf->v_stride = dst.uv_stride;
  buf->v_size = static_cast<size_t>(buf->v_stride) * ((output->height + 1) / 2);
  buf->a = dst.a;
  buf->a_stride = dst.a_stride;
  buf->a_size = static_cast<size_t>(buf->a_stride) * output->height;

  const auto* const data = reinterpret_cast<const uint8_t*>(webp.data());
  CHECK_EQ(VP8_STATUS_OK, WebPDecode(data, webp.size(), &config));

  float results[5];
  CHECK(WebPPictureDistortion(&src, &dst, 0, results));
  disto[0] = results[4];
  CHECK(WebPPictureDistortion(&src, &dst, 1, results));
  disto[1] = results[4];
  CHECK(WebPPictureDistortion(&src, &dst, 2, results));
  disto[2] = results[4];

  WebPPictureFree(&dst);
}

void LoadRGBAndRGBA(const std::string& input_file, std::vector<uint8_t>* rgb,
                    std::vector<uint8_t>* rgba, int* width, int* height) {
  WebPPicture loaded;
  CHECK(testing::LoadPicture(input_file, &loaded)) << input_file;
  CHECK(loaded.use_argb);

  *width = loaded.width;
  *height = loaded.height;
  rgb->resize(static_cast<size_t>(*width) * (*height) * 3);
  rgba->resize(static_cast<size_t>(*width) * (*height) * 4);
  for (int y = 0; y < *height; ++y) {
    const uint32_t* const row = loaded.argb + y * loaded.argb_stride;
    for (int x = 0; x < *width; ++x) {
      const uint32_t px = row[x];
      const size_t idx = static_cast<size_t>(y) * (*width) + x;
      (*rgb)[idx * 3 + 0] = (px >> 16) & 0xff;
      (*rgb)[idx * 3 + 1] = (px >> 8) & 0xff;
      (*rgb)[idx * 3 + 2] = px & 0xff;
      (*rgba)[idx * 4 + 0] = (px >> 16) & 0xff;
      (*rgba)[idx * 4 + 1] = (px >> 8) & 0xff;
      (*rgba)[idx * 4 + 2] = px & 0xff;
      (*rgba)[idx * 4 + 3] = (px >> 24) & 0xff;
    }
  }
  WebPPictureFree(&loaded);
}

// Test all parameters and check consistency of PSNR.
// test_type values:
//   0: emulate_jpeg_size
//   1: normal
//   2: low_memory
void DoTest(const std::string& input_file, double max_tolerance,
            int test_type) {
  std::vector<uint8_t> ref_rgb;
  std::vector<uint8_t> ref_rgba;
  int width = 0;
  int height = 0;
  LoadRGBAndRGBA(input_file, &ref_rgb, &ref_rgba, &width, &height);

  WebPPicture pics[2];  // RGB / RGBA
  CHECK(WebPPictureInit(&pics[0]));
  CHECK(WebPPictureInit(&pics[1]));
  pics[0].width = width;
  pics[0].height = height;
  CHECK(WebPPictureImportRGB(&pics[0], ref_rgb.data(), width * 3));
  pics[1].width = width;
  pics[1].height = height;
  CHECK(WebPPictureImportRGBA(&pics[1], ref_rgba.data(), width * 4));

  const int min_quality = 0;
  const int max_quality = 100;
  WebPConfig config;
  CHECK(WebPConfigInit(&config));
  config.filter_type = 0;
  config.filter_strength = 0;                   // off
  config.emulate_jpeg_size = (test_type == 0);  // try jpeg-emulation too.
  config.low_memory = (test_type == 2);
  LOG(INFO) << " jpeg-like: " << config.emulate_jpeg_size
            << " low-memory: " << config.low_memory;
  for (int method = 2; method <= 6; ++method) {
    LOG(INFO) << " method: " << method;
    config.method = method;
    for (size_t n = 0; n < std::size(pics); ++n) {
      LOG(INFO) << "   pic #" << n;
      int cnt = 0;
      double last_psnr = 0.;
      double max_psnr_diff = 0.;
      for (int quality = min_quality; quality <= max_quality; ++quality) {
        config.quality = static_cast<float>(quality);
        CHECK(WebPValidateConfig(&config));

        std::string webp;
        WebPPicture& src = pics[n];  // pic is preserved during WebPEncode()
        src.writer = WebPStringWrite;
        src.custom_ptr = &webp;
        CHECK(WebPEncode(&config, &src));

        if (absl::GetFlag(FLAGS_dump)) {
          testing::WriteStringToFileOrDie(webp,
                                          absl::StrFormat("tmp%03d.webp", cnt));
          ++cnt;
        }
        const auto* const data = reinterpret_cast<const uint8_t*>(webp.data());
        int w = 0;
        int h = 0;
        uint8_t* const out = (n == 0)
                                 ? WebPDecodeRGB(data, webp.size(), &w, &h)
                                 : WebPDecodeRGBA(data, webp.size(), &w, &h);
        CHECK(out != nullptr);
        CHECK_EQ(src.width, w);
        CHECK_EQ(src.height, h);
        const double psnr = (n == 0) ? GetPSNR(ref_rgb.data(), out, w, h, 3)
                                     : GetPSNR(ref_rgba.data(), out, w, h, 4);
        if (quality > min_quality && max_psnr_diff < last_psnr - psnr) {
          max_psnr_diff = last_psnr - psnr;
        }
        WebPFree(out);

        if (!absl::GetFlag(FLAGS_print_psnr)) {
          CHECK_LE(max_psnr_diff, max_tolerance)
              << "PSNR should increase, globally."
              << " last_psnr: " << last_psnr << " new_psnr: " << psnr
              << " quality=" << quality << " pic #" << n << " method=" << method
              << " test_type=" << test_type;
        } else {
          const bool full_results =
              (test_type == 1 && method == 4 && ((quality & 15) == 0));
          if (full_results) {
            float yuv_disto[3] = {0, 0, 0};
            DistortionFromDecode(src, webp, yuv_disto);
            std::printf("%d %lf %c  PSNR/SSIM/LSIM: %f %f %f\n", quality, psnr,
                        max_psnr_diff > max_tolerance ? '*' : ' ', yuv_disto[0],
                        yuv_disto[1], yuv_disto[2]);
          }
        }
        last_psnr = psnr;
      }
      if (absl::GetFlag(FLAGS_print_psnr)) {
        std::printf("# max diff: %lf\n\n", max_psnr_diff);
      }
    }
  }
  for (WebPPicture& pic : pics) {
    WebPPictureFree(&pic);
  }
}

//------------------------------------------------------------------------------

TEST(WebPEncodeAll, TestEmulateJpeg) {
  DoTest("grid.pam", 0.50, 0);
  DoTest("peak.pam", 0.25, 0);
}

TEST(WebPEncodeAll, TestNormal) {
  DoTest("grid.pam", 0.35, 1);
  DoTest("peak.pam", 0.25, 1);
}

TEST(WebPEncodeAll, TestLowMemory) {
  DoTest("grid.pam", 0.35, 2);
  DoTest("peak.pam", 0.25, 2);
}

}  // namespace
