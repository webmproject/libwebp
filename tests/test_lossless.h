// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for WebP Lossless decoding unit tests.

#ifndef WEBP_TESTS_TEST_LOSSLESS_H_
#define WEBP_TESTS_TEST_LOSSLESS_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "absl/crc/crc32c.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/random/random.h"
#include "absl/strings/str_cat.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

struct LosslessTestCase {
  const char* name;
  WEBP_CSP_MODE colorspace;
  const char* signature;
};

inline void ReadImage(const std::string& input_name, std::string* const webp) {
  testing::ReadTestFileToStringOrDie(input_name, webp);
}

inline void SignPlane(absl::crc32c_t* crc, const uint8_t* data, int w, int h,
                      int stride) {
  for (int y = 0; y < h; ++y) {
    *crc = ExtendCRC32C(*crc, data + y * stride, w);
  }
}

inline void CompareRGBASignature(const std::string& input_name,
                                 const uint8_t* data, int w, int h, int stride,
                                 const std::string& hash_val) {
  absl::crc32c_t digest{0};
  SignPlane(&digest, data, w, h, stride);
  if (hash_val.empty()) {
    LOG(INFO) << input_name << " : " << digest;
  } else {
    EXPECT_EQ(hash_val, absl::StrCat(digest)) << input_name;
  }
}

inline void CompareYUVASignature(const std::string& input_name,
                                 const uint8_t* y, int y_stride,
                                 const uint8_t* u, int u_stride,
                                 const uint8_t* v, int v_stride,
                                 const uint8_t* a, int a_stride, int w, int h,
                                 const std::string& hash_val) {
  absl::crc32c_t digest{0};
  SignPlane(&digest, y, w, h, y_stride);
  SignPlane(&digest, u, (w + 1) / 2, (h + 1) / 2, u_stride);
  SignPlane(&digest, v, (w + 1) / 2, (h + 1) / 2, v_stride);
  if (a != nullptr) SignPlane(&digest, a, w, h, a_stride);
  if (hash_val.empty()) {
    LOG(INFO) << input_name << " : " << digest;
  } else {
    EXPECT_EQ(hash_val, absl::StrCat(digest)) << input_name;
  }
}

// Decodes image in given colorspace and verifies the checksum.
// Optionally crops and/or scales the image.
inline void DecodeAndVerifySignature(
    const std::string& input_name, WEBP_CSP_MODE colorspace, bool crop,
    int crop_left, int crop_top, int crop_width, int crop_height, bool scale,
    int scaled_width, int scaled_height, const std::string& hash_val) {
  std::string webp;
  ReadImage(input_name, &webp);

  WebPDecoderConfig config;
  CHECK_EQ(WebPInitDecoderConfig(&config), 1);
  config.output.colorspace = colorspace;
  if (crop) {
    config.options.use_cropping = 1;
    config.options.crop_left = crop_left;
    config.options.crop_top = crop_top;
    config.options.crop_height = crop_height;
    config.options.crop_width = crop_width;
  }
  if (scale) {
    config.options.use_scaling = 1;
    config.options.scaled_width = scaled_width;
    config.options.scaled_height = scaled_height;
  }
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));
  CHECK_EQ(WebPDecode(reinterpret_cast<const uint8_t*>(webp.data()),
                      webp.size(), &config),
           VP8_STATUS_OK);

  WebPDecBuffer* output = &config.output;
  if (output->colorspace < MODE_YUV) {
    const WebPRGBABuffer* const rgba_buf = &output->u.RGBA;
    CompareRGBASignature(input_name, rgba_buf->rgba,
                         kModeBpp[output->colorspace] * output->width,
                         output->height, rgba_buf->stride, hash_val);
  } else {
    const WebPYUVABuffer* const buf = &output->u.YUVA;
    CompareYUVASignature(input_name, buf->y, buf->y_stride, buf->u,
                         buf->u_stride, buf->v, buf->v_stride, buf->a,
                         buf->a_stride, output->width, output->height,
                         hash_val);
  }
  WebPFreeDecBuffer(output);
}

inline void IDecodeImage(const uint8_t* const data, uint32_t data_size,
                         const std::string& input_name,
                         WebPIDecoder* const idec, int mode, int32_t min_len,
                         int32_t max_len, absl::BitGen* const rnd) {
  VP8StatusCode st = VP8_STATUS_INVALID_PARAM;
  size_t bytes_done = 0;
  while (bytes_done < data_size) {
    // try small number of bytes at a time
    size_t next_len = Uniform(rnd, min_len, max_len);
    next_len = std::min(next_len, data_size - bytes_done);
    if (mode == 0) {
      st = WebPIUpdate(idec, data, bytes_done + next_len);
    } else {
      st = WebPIAppend(idec, data + bytes_done, next_len);
    }
    bytes_done += next_len;
    // In case of webp container file, any chunks after the first VP8L
    // chunk are skipped. So status may become VP8_STATUS_OK before reaching
    // end of file.
    if (bytes_done < data_size) {
      ASSERT_TRUE(st == VP8_STATUS_SUSPENDED || st == VP8_STATUS_OK)
          << "Decode status " << st << " input file " << input_name
          << " position " << bytes_done << " data_size " << data_size;
    }
  }
  ASSERT_EQ(st, VP8_STATUS_OK)
      << "Decode status " << st << " input file " << input_name << " position "
      << bytes_done << " data_size " << data_size;
}

// Incrementally decodes image in given colorspace and verifies the checksum.
// Optionally crops and/or scales the image.
inline void IdecodeAndVerifySignature(
    const std::string& input_name, WEBP_CSP_MODE colorspace, bool crop,
    int crop_left, int crop_top, int crop_width, int crop_height, bool scale,
    int scaled_width, int scaled_height, int mode, int32_t min_len,
    int32_t max_len, const std::string& hash_val) {
  std::string webp;
  absl::BitGen rnd;
  ReadImage(input_name, &webp);
  WebPDecoderConfig config;
  CHECK_EQ(WebPInitDecoderConfig(&config), 1);
  config.output.colorspace = colorspace;
  if (crop) {
    config.options.use_cropping = 1;
    config.options.crop_left = crop_left;
    config.options.crop_top = crop_top;
    config.options.crop_height = crop_height;
    config.options.crop_width = crop_width;
  }
  if (scale) {
    config.options.use_scaling = 1;
    config.options.scaled_width = scaled_width;
    config.options.scaled_height = scaled_height;
  }
  EXPECT_TRUE(WebPValidateDecoderConfig(&config));
  WebPIDecoder* idec = WebPIDecode(nullptr, 0, &config);
  ASSERT_TRUE(idec != nullptr);

  IDecodeImage(reinterpret_cast<const uint8_t*>(webp.data()), webp.size(),
               input_name, idec, mode, min_len, max_len, &rnd);

  if (colorspace < MODE_YUV) {
    int iwidth, iheight, last_y, istride;
    uint8_t* const irgba =
        WebPIDecGetRGB(idec, &last_y, &iwidth, &iheight, &istride);
    CHECK(irgba != nullptr);
    CompareRGBASignature(input_name, irgba, kModeBpp[colorspace] * iwidth,
                         iheight, istride, hash_val);
  } else {
    int width, height, last_y, y_stride, uv_stride, a_stride;
    uint8_t *u, *v, *a;
    uint8_t* const y =
        WebPIDecGetYUVA(idec, &last_y, &u, &v, &a, &width, &height, &y_stride,
                        &uv_stride, &a_stride);
    CHECK(y != nullptr);
    CompareYUVASignature(input_name, y, y_stride, u, uv_stride, v, uv_stride, a,
                         a_stride, width, height, hash_val);
  }
  WebPIDelete(idec);
  WebPFreeDecBuffer(&config.output);
}

inline void RunLosslessSimpleTests(const LosslessTestCase cases[],
                                   size_t num_cases) {
  for (size_t i = 0; i < num_cases; ++i) {
    DecodeAndVerifySignature(cases[i].name, cases[i].colorspace, false, 0, 0, 0,
                             0, false, 0, 0, cases[i].signature);
  }
}

inline void RunLosslessSimpleIncrementalTests(const LosslessTestCase cases[],
                                              size_t num_cases, int32_t min_len,
                                              int32_t max_len) {
  for (size_t i = 0; i < num_cases; ++i) {
    IdecodeAndVerifySignature(cases[i].name, cases[i].colorspace, false, 0, 0,
                              0, 0, false, 0, 0, 0, min_len, max_len,
                              cases[i].signature);
    IdecodeAndVerifySignature(cases[i].name, cases[i].colorspace, false, 0, 0,
                              0, 0, false, 0, 0, 1, min_len, max_len,
                              cases[i].signature);
  }
}

#endif  // WEBP_TESTS_TEST_LOSSLESS_H_
