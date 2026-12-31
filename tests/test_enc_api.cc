// Copyright 2011 Google Inc.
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
//  Basis tests for SimpleWebP

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "absl/crc/crc32c.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/random/random.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "src/dsp/cpu.h"
#include "src/enc/vp8i_enc.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"
#include "tests/fuzzer/img_peak.h"
#include "tests/test_utils.h"

using testing::LoadPicture;

//-----------------------------------------------------------------------------

#define CHECK_BAD_CONFIG(field, value)      \
  EXPECT_TRUE(WebPConfigInit(&config));     \
  config.field = value;                     \
  EXPECT_FALSE(WebPValidateConfig(&config)) \
      << "Fail to set bad value " #value " for field " #field ".";

TEST(WebPEnc, TestConfigAPI) {
  WebPConfig config;
  EXPECT_EQ(WebPGetEncoderVersion(),
            (ENC_MAJ_VERSION << 16) | (ENC_MIN_VERSION << 8) | ENC_REV_VERSION)
      << "Bad version number returned";
  EXPECT_FALSE(WebPConfigInitInternal(&config, WEBP_PRESET_DEFAULT, 50., -1))
      << "No versioning error";
  EXPECT_FALSE(WebPConfigInit(NULL));
  EXPECT_FALSE(WebPValidateConfig(NULL));

  EXPECT_TRUE(WebPConfigInit(&config));
  EXPECT_TRUE(WebPValidateConfig(&config));

  CHECK_BAD_CONFIG(quality, -1);
  CHECK_BAD_CONFIG(quality, 101);
  CHECK_BAD_CONFIG(target_size, -1);
  CHECK_BAD_CONFIG(target_PSNR, -1);
  CHECK_BAD_CONFIG(method, -1);
  CHECK_BAD_CONFIG(method, 8);
  CHECK_BAD_CONFIG(sns_strength, -1);
  CHECK_BAD_CONFIG(sns_strength, 101);
  CHECK_BAD_CONFIG(filter_strength, -1);
  CHECK_BAD_CONFIG(filter_strength, 101);
  CHECK_BAD_CONFIG(filter_sharpness, -1);
  CHECK_BAD_CONFIG(filter_sharpness, 8);
  CHECK_BAD_CONFIG(preprocessing, -1);
  CHECK_BAD_CONFIG(preprocessing, 16);
  CHECK_BAD_CONFIG(partitions, -1);
  CHECK_BAD_CONFIG(partitions, 4);
  CHECK_BAD_CONFIG(segments, 0);
  CHECK_BAD_CONFIG(segments, 5);
  CHECK_BAD_CONFIG(partition_limit, -1);
  CHECK_BAD_CONFIG(partition_limit, 101);
  CHECK_BAD_CONFIG(filter_type, -1);
  CHECK_BAD_CONFIG(filter_type, 2);
  CHECK_BAD_CONFIG(show_compressed, -1);
  CHECK_BAD_CONFIG(show_compressed, 2);
  CHECK_BAD_CONFIG(pass, 0);
  CHECK_BAD_CONFIG(pass, 20);
  CHECK_BAD_CONFIG(autofilter, -1);
  CHECK_BAD_CONFIG(autofilter, 2);
  CHECK_BAD_CONFIG(alpha_quality, -1);
  CHECK_BAD_CONFIG(alpha_quality, 101);
  CHECK_BAD_CONFIG(alpha_filtering, -1);
  CHECK_BAD_CONFIG(alpha_compression, -1);
  CHECK_BAD_CONFIG(lossless, -1);
  CHECK_BAD_CONFIG(lossless, 2);
  CHECK_BAD_CONFIG(emulate_jpeg_size, -1);
  CHECK_BAD_CONFIG(emulate_jpeg_size, 2);
  CHECK_BAD_CONFIG(thread_level, -1);
  CHECK_BAD_CONFIG(thread_level, 2);
  CHECK_BAD_CONFIG(low_memory, -1);
  CHECK_BAD_CONFIG(low_memory, 2);
  CHECK_BAD_CONFIG(near_lossless, -1);
  CHECK_BAD_CONFIG(near_lossless, 101);
}

TEST(WebPEnc, TestConfigPresetAPI) {
  EXPECT_FALSE(WebPConfigPreset(NULL, WEBP_PRESET_TEXT, 87.));

  WebPConfig config;
  EXPECT_FALSE(WebPConfigPreset(&config, WEBP_PRESET_DEFAULT, -0.01));
  EXPECT_FALSE(WebPConfigPreset(&config, WEBP_PRESET_TEXT, -0.01));
  EXPECT_FALSE(WebPConfigPreset(&config, WEBP_PRESET_DEFAULT, 101.));

  EXPECT_TRUE(WebPConfigPreset(&config, WEBP_PRESET_DEFAULT, 50.));
  EXPECT_TRUE(WebPConfigPreset(&config, WEBP_PRESET_PICTURE, 40.));
  EXPECT_TRUE(WebPConfigPreset(&config, WEBP_PRESET_PHOTO, 40.));
  EXPECT_TRUE(WebPConfigPreset(&config, WEBP_PRESET_DRAWING, 51.));
  EXPECT_TRUE(WebPConfigPreset(&config, WEBP_PRESET_ICON, 76.));
  EXPECT_TRUE(WebPConfigPreset(&config, WEBP_PRESET_TEXT, 23.));

  for (int level = 0; level <= 9; ++level) {
    EXPECT_TRUE(WebPConfigLosslessPreset(&config, level));
  }
  EXPECT_FALSE(WebPConfigLosslessPreset(&config, -2));
  EXPECT_FALSE(WebPConfigLosslessPreset(&config, -1));
  EXPECT_FALSE(WebPConfigLosslessPreset(&config, 10));
  EXPECT_FALSE(WebPConfigLosslessPreset(&config, 11));
}

#undef CHECK_BAD_CONFIG

struct CRCWriter {
  CRCWriter() : count(0), crc(0), coded_size(0) {}
  int count;
  absl::crc32c_t crc;
  size_t coded_size;
};

//-----------------------------------------------------------------------------

static int DummyWriter(const uint8_t* data, size_t data_size,
                       const WebPPicture* const picture) {
  CRCWriter* wrt = reinterpret_cast<CRCWriter*>(picture->custom_ptr);
  wrt->count++;
  wrt->crc = absl::ExtendCrc32c(
      wrt->crc,
      absl::string_view(reinterpret_cast<const char*>(data), data_size));
  wrt->coded_size += data_size;
  LOG(INFO) << "size: " << data_size;
  return data_size;
}

static int BuggyWriter(const uint8_t*, size_t data_size,
                       const WebPPicture* const) {
  return data_size & 1;  // emulate random errors
}

TEST(WebPEnc, TestPictureAPI) {
  WebPPicture picture;
  WebPAuxStats stats;
  EXPECT_TRUE(WebPPictureInit(&picture));
  EXPECT_EQ(picture.colorspace, 0) << "Wrong default colorspace.";
  WebPPictureFree(&picture);  // should be a no-op.
  WebPPictureFree(&picture);  // this one too.
  EXPECT_FALSE(WebPValidatePicture(nullptr));
  picture.width = 10;
  picture.height = 10;
  for (int colorspace : {-1, 2}) {
    picture.colorspace = (WebPEncCSP)colorspace;
    EXPECT_FALSE(WebPValidatePicture(&picture));
  }
  picture.colorspace = WEBP_YUV420;
  for (int val : {-1, 0, std::numeric_limits<int32_t>::max() / 4 + 1}) {
    picture.width = val;
    picture.height = 10;
    EXPECT_FALSE(WebPValidatePicture(&picture));
    picture.width = 10;
    picture.height = val;
    EXPECT_FALSE(WebPValidatePicture(&picture));
  }
  WebPEncodingSetError(&picture, VP8_ENC_OK);
  for (int width :
       {1, WEBP_MAX_DIMENSION, std::numeric_limits<int32_t>::max() / 4}) {
    for (int height :
         {1, WEBP_MAX_DIMENSION, std::numeric_limits<int32_t>::max() / 4}) {
      for (WebPEncCSP colorspace : {WEBP_YUV420, WEBP_YUV420A}) {
        picture.width = width;
        picture.height = height;
        picture.colorspace = colorspace;
        EXPECT_TRUE(WebPValidatePicture(&picture));
      }
    }
  }
  picture.width = 321;
  picture.height = 277;
  picture.colorspace = WEBP_YUV420A;  // add alpha plane
  picture.stats = &stats;
  EXPECT_TRUE(WebPPictureAlloc(&picture));
  EXPECT_EQ(picture.colorspace, WEBP_YUV420A);
  picture.y_stride = -picture.width;
  EXPECT_TRUE(WebPValidatePicture(&picture));
  picture.y_stride = -picture.width + 1;
  EXPECT_FALSE(WebPValidatePicture(&picture));
  // Test memory bounds checking.
  const uint8_t* const saved_y = picture.y;
  picture.y = reinterpret_cast<uint8_t*>(~static_cast<uintptr_t>(0) - 16);
  EXPECT_FALSE(WebPValidatePicture(&picture));
  picture.y = reinterpret_cast<uint8_t*>(16);
  picture.y_stride = -picture.width;
  EXPECT_FALSE(WebPValidatePicture(&picture));
  picture.y = const_cast<uint8_t*>(saved_y);
  picture.y_stride = picture.width;
  EXPECT_TRUE(WebPValidatePicture(&picture));

  WebPPicture argb_pic;
  ASSERT_TRUE(WebPPictureInit(&argb_pic));
  argb_pic.use_argb = 1;
  argb_pic.width = 10;
  argb_pic.height = 10;
  ASSERT_TRUE(WebPPictureAlloc(&argb_pic));
  EXPECT_TRUE(WebPValidatePicture(&argb_pic));
  const uint32_t* const saved_argb = argb_pic.argb;
  argb_pic.argb = reinterpret_cast<uint32_t*>(~static_cast<uintptr_t>(0) - 16);
  EXPECT_FALSE(WebPValidatePicture(&argb_pic));
  argb_pic.argb = reinterpret_cast<uint32_t*>(16);
  argb_pic.argb_stride = -argb_pic.width;
  EXPECT_FALSE(WebPValidatePicture(&argb_pic));
  argb_pic.argb = const_cast<uint32_t*>(saved_argb);
  argb_pic.argb_stride = argb_pic.width;
  EXPECT_TRUE(WebPValidatePicture(&argb_pic));
  WebPPictureFree(&argb_pic);

  CRCWriter dummy;
  picture.custom_ptr = &dummy;
  picture.writer = DummyWriter;

  WebPPicture picture2;
  EXPECT_TRUE(WebPPictureInit(&picture2));
  EXPECT_EQ(picture2.writer(NULL, 0, NULL), 1) << "improper default writer";
  EXPECT_TRUE(WebPPictureCopy(&picture, &picture2));
  EXPECT_TRUE(picture2.y != picture.y) << "Memory not reallocated.";
  EXPECT_TRUE(picture2.a != picture.a) << "Alpha-Memory not reallocated.";
  EXPECT_EQ(picture2.custom_ptr, picture.custom_ptr);
  EXPECT_EQ(picture2.stats, picture.stats);
  EXPECT_EQ(picture2.writer, picture.writer);
  EXPECT_EQ(picture2.width, picture.width);
  EXPECT_EQ(picture2.height, picture.height);
  EXPECT_EQ(picture2.colorspace, picture.colorspace);
  EXPECT_TRUE(WebPPictureCopy(&picture2, &picture2));
  WebPPictureFree(&picture2);

  EXPECT_TRUE(WebPPictureCrop(&picture, 3, 3, 177, 233));
  EXPECT_EQ(177, picture.width);
  EXPECT_EQ(233, picture.height);
  memset(picture.y, 34, picture.height * picture.y_stride);
  memset(picture.u, 165, (picture.height + 1) / 2 * picture.uv_stride);
  memset(picture.v, 233, (picture.height + 1) / 2 * picture.uv_stride);
  memset(picture.a, 152, picture.height * picture.a_stride);

  WebPConfig config;
  EXPECT_TRUE(WebPConfigInit(&config));
  config.partitions = 3;
  config.segments = 2;
  config.preprocessing = 1;
  config.target_size = 10000;
  config.method = 6;
  config.autofilter = 1;
  config.filter_strength = 20;
  config.filter_type = 1;
  EXPECT_TRUE(WebPValidateConfig(&config));

  EXPECT_TRUE(WebPEncode(&config, &picture));
  EXPECT_EQ(dummy.count, 10)
      << "Wrong number of calls to writer: " << dummy.count;
  EXPECT_EQ(stats.coded_size, dummy.coded_size);

  // Try an error case
  picture.writer = BuggyWriter;
  EXPECT_FALSE(WebPEncode(&config, &picture));

  WebPPictureFree(&picture);
  WebPPictureFree(&picture);  // no-op
}

// Test all sorts of invalid calls. Nothing should crash.
TEST(WebPEnc, TestPictureAPIBadParam) {
  EXPECT_TRUE(WebPPictureInit(NULL));
  EXPECT_TRUE(WebPPictureAlloc(NULL));
  EXPECT_FALSE(WebPEncode(NULL, NULL));

  WebPPicture picture;
  EXPECT_FALSE(WebPPictureInitInternal(&picture, -1)) << "No versioning error";

  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = -1;
  EXPECT_FALSE(WebPPictureAlloc(&picture));
  WebPPictureFree(&picture);  // should be a no-op.

  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.height = -1;
  EXPECT_FALSE(WebPPictureAlloc(&picture));
  WebPPictureFree(&picture);  // should be a no-op.

  EXPECT_TRUE(WebPPictureInit(&picture));
  // extreme cases, making sure uv_width = (width + 1)/2 doesn't overflow
  picture.width = 0x7fffffff;
  picture.height = 0x7fffffff;
  EXPECT_FALSE(WebPPictureAlloc(&picture));
  WebPPictureFree(&picture);  // should be a no-op.

  // it's ok to allocate an out-of-bound very big picture,
  // provided we don't use it for an actual encode.
  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = 65530;
  picture.height = 65530;
  WebPConfig tmp_config;
  EXPECT_TRUE(WebPConfigPreset(&tmp_config, WEBP_PRESET_PHOTO, 23.));
  EXPECT_FALSE(WebPEncode(&tmp_config, &picture))
      << "Encoding a non-allocated pic should fail.";
#if defined(__x86_64__) || defined(ARCH_PPC) || defined(__aarch64__)
#if 0
  // Cannot allocate big memory chunk in some CI environments. Disabling for now
  // until a solution is figured out.
  EXPECT_TRUE(WebPPictureAlloc(&picture))
      << "Allocating a too-big picture shouldn't fail on 64bit.";
  EXPECT_FALSE(WebPEncode(&tmp_config, &picture))
      << "Encode should fail on very large picture.";
#endif
#else  // 32bit
  EXPECT_FALSE(WebPPictureAlloc(&picture))
      << "Allocating a too-big picture shouldn't fail on 32bit.";
  EXPECT_FALSE(WebPEncode(&tmp_config, &picture))
      << "Encoding a non-allocated pic should fail (32bit).";
#endif
  WebPPictureFree(&picture);

  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = 320;
  picture.height = 240;
  EXPECT_TRUE(WebPPictureAlloc(&picture));
  tmp_config.quality = -23.;
  EXPECT_FALSE(WebPEncode(&tmp_config, &picture))
      << "Encode should fail on invalid config.";
  WebPPictureFree(&picture);

  // Test NULL pointer for u/v
  EXPECT_TRUE(WebPConfigPreset(&tmp_config, WEBP_PRESET_ICON, 50.));
  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = 320;
  picture.height = 240;
  EXPECT_TRUE(WebPPictureAlloc(&picture));
  picture.u = NULL;
  EXPECT_FALSE(WebPEncode(&tmp_config, &picture))
      << "Encode with pic.u==NULL should fail.";
  WebPPictureFree(&picture);

  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = 320;
  picture.height = 240;
  EXPECT_TRUE(WebPPictureAlloc(&picture));
  picture.v = NULL;
  EXPECT_FALSE(WebPEncode(&tmp_config, &picture))
      << "Encode with pic.v==NULL should fail.";
  WebPPictureFree(&picture);

  // Test Copy/Crop
  WebPPicture picture2;
  EXPECT_TRUE(WebPPictureInit(&picture2));
  EXPECT_FALSE(WebPPictureCopy(NULL, &picture2));
  EXPECT_FALSE(WebPPictureCopy(&picture2, NULL));
  EXPECT_TRUE(WebPPictureCopy(&picture2, &picture2));
  WebPPictureFree(&picture2);

  EXPECT_FALSE(WebPPictureCrop(NULL, 0, 0, 16, 16));
  EXPECT_FALSE(WebPPictureCrop(&picture, -1, 0, 16, 16));
  EXPECT_FALSE(WebPPictureCrop(&picture, 0, -1, 16, 16));
  EXPECT_FALSE(WebPPictureCrop(&picture, 0, 0, 1600, 16));
  EXPECT_FALSE(WebPPictureCrop(&picture, 0, 0, 16, 1600));

  // Test view extraction
  for (int use_argb = 0; use_argb <= 1; ++use_argb) {
    WebPPicture picture3;
    // Note: we don't call WebPPictureInit(&picture3) explicitly, since
    // WebPPictureView() must work with uninitialize output (valgrind checked).
    picture.width = 320;
    picture.height = 240;
    picture.use_argb = !!use_argb;
    ASSERT_TRUE(FillRandom(&picture, 0));
    EXPECT_FALSE(WebPPictureIsView(&picture));
    EXPECT_FALSE(WebPPictureIsView(NULL));  // corner case
    EXPECT_FALSE(WebPPictureView(NULL, 0, 0, 16, 16, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, 0, 0, 16, 16, NULL));
    EXPECT_FALSE(WebPPictureView(&picture, -1, 0, 16, 16, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, 0, -1, 16, 16, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, 0, 0, 1600, 16, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, 0, 0, 16, 1600, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, 1, 1, -1, 16, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, 1, 1, 16, -1, &picture3));
    EXPECT_TRUE(WebPPictureView(&picture, 1, 1, 16, 16, &picture3));
    EXPECT_TRUE(WebPPictureIsView(&picture3));
    CHECK_EQ(picture.y_stride, picture3.y_stride);
    CHECK_EQ(picture.uv_stride, picture3.uv_stride);
    CHECK_EQ(picture.a_stride, picture3.a_stride);
    CHECK_EQ(picture.argb_stride, picture3.argb_stride);
    CHECK_EQ(picture.use_argb, picture3.use_argb);
    EXPECT_FALSE(WebPPictureIsView(&picture));

    // Test that automatic conversion is working on View...
    WebPConfig config;
    EXPECT_TRUE(WebPConfigInit(&config));
    config.lossless = !picture3.use_argb;
    EXPECT_TRUE(WebPValidateConfig(&config));
    EXPECT_TRUE(WebPEncode(&config, &picture3));
    // ... and non-View too.
    config.lossless = !picture.use_argb;
    EXPECT_TRUE(WebPEncode(&config, &picture3));

    WebPPictureFree(&picture3);  // shouldn't fail. picture3 is a view.
    WebPPictureFree(&picture);

    // Check for overflow. No picture allocation is done. WebPPictureView()
    // only operates on the picture dimensions.
    picture.width = INT_MAX;
    picture.height = INT_MAX;
    picture.use_argb = use_argb;
    EXPECT_FALSE(WebPPictureView(&picture, /*left=*/INT_MAX, /*top=*/1,
                                 /*width=*/2, /*height=*/1, &picture3));
    EXPECT_FALSE(WebPPictureView(&picture, /*left=*/0, /*top=*/INT_MAX,
                                 /*width=*/1, /*height=*/2, &picture3));
  }

  // Test bad calls to WebPEncode()
  WebPConfig config;
  EXPECT_FALSE(WebPEncode(NULL, &picture));
  WebPPictureFree(&picture);  // no-op
  EXPECT_FALSE(WebPEncode(&config, NULL));

  // Test bad calls to WebPEncode*()
  typedef size_t (*LossyEncode)(const uint8_t* rgb, int width, int height,
                                int stride, float quality_factor,
                                uint8_t** output);
  static const LossyEncode lossy_encode[] = {WebPEncodeRGB, WebPEncodeBGR,
                                             WebPEncodeRGBA, WebPEncodeBGRA};
  for (auto simple_encode : lossy_encode) {
    uint8_t* output = NULL;
    uint8_t rgb[1];
    EXPECT_EQ(simple_encode(NULL, 10, 10, 10, 75.f, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 0, 10, 10, 75.f, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 0, 10, 75.f, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 10, 10, -1.f, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 10, 10, 101.f, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 10, 10, 75.f, NULL), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 10, 10, 75.f, &output), 0);
  }

  typedef size_t (*LosslessEncode)(const uint8_t* rgb, int width, int height,
                                   int stride, uint8_t** output);
  static const LosslessEncode lossless_encode[] = {
      WebPEncodeLosslessRGB, WebPEncodeLosslessBGR, WebPEncodeLosslessRGBA,
      WebPEncodeLosslessBGRA};
  for (auto simple_encode : lossless_encode) {
    uint8_t* output = NULL;
    uint8_t rgb[1];
    EXPECT_EQ(simple_encode(NULL, 10, 10, 10, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 0, 10, 10, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 0, 10, &output), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 10, 10, NULL), 0);
    EXPECT_EQ(simple_encode(rgb, 10, 10, 10, &output), 0);
  }

  WebPPictureFree(NULL);  // <= shouldn't crash
}

// Test various calls to WebPPictureDistortion()
TEST(WebPEnc, TestPictureDistortionAPIBadParam) {
  WebPPicture picture;

  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = 16;
  picture.height = 16;
  picture.colorspace = WEBP_YUV420A;
  EXPECT_TRUE(WebPPictureAlloc(&picture));
  for (int k = 0; k < picture.y_stride * picture.height; ++k) {
    picture.y[k] = k & 0xff;
  }
  for (int k = 0; k < picture.uv_stride * ((picture.height + 1) / 2); ++k) {
    picture.u[k] = k & 0xff;
    picture.v[k] = (k * 3) & 0xff;
  }
  for (int k = 0; k < picture.a_stride * picture.height; ++k) {
    picture.a[k] = k & 0xff;
  }
  float out[5];
  EXPECT_FALSE(WebPPictureDistortion(NULL, &picture, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture, NULL, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture, 0, NULL));
  for (int type = 0; type <= 2; ++type) {
    EXPECT_TRUE(WebPPictureDistortion(&picture, &picture, type, out));
    for (int c = 0; c < 5; ++c) EXPECT_GE(out[c], 99.);
  }

  // test some non-comparability cases
  WebPPicture picture2;
  picture2 = picture;
  picture2.width /= 2;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture2, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture2, &picture, 0, out));
  picture2 = picture;
  picture2.height /= 2;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture2, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture2, &picture, 0, out));
  picture2 = picture;
  picture2.y = NULL;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture2, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture2, &picture, 0, out));
  picture2 = picture;
  picture2.u = NULL;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture2, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture2, &picture, 0, out));
  picture2 = picture;
  picture2.v = NULL;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture2, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture2, &picture, 0, out));
  picture2 = picture;
  picture2.a = NULL;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture2, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture2, &picture, 0, out));

  WebPPictureFree(&picture);
}

TEST(WebPEnc, TestPictureDistortionARGBAPIBadParam) {
  WebPPicture picture;

  EXPECT_TRUE(WebPPictureInit(&picture));
  picture.width = 16;
  picture.height = 16;
  picture.use_argb = 1;
  EXPECT_TRUE(WebPPictureAlloc(&picture));
  for (int k = 0; k < picture.argb_stride * picture.height; ++k) {
    picture.argb[k] = k * 148676ul;
  }
  float out[5];
  EXPECT_FALSE(WebPPictureDistortion(NULL, &picture, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture, NULL, 0, out));
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture, 0, NULL));
  for (int type = 0; type <= 2; ++type) {
    EXPECT_TRUE(WebPPictureDistortion(&picture, &picture, type, out));
    for (int c = 0; c < 5; ++c) EXPECT_GE(out[c], 99.);
  }

  picture.argb = NULL;
  EXPECT_FALSE(WebPPictureDistortion(&picture, &picture, 0, out));

  WebPPictureFree(&picture);
}

//-----------------------------------------------------------------------------

namespace {

void GenerateRandomARGBPic(WebPPicture* const pic, bool has_alpha) {
  absl::BitGen rnd;
  pic->use_argb = 1;
  for (int j = 0; j < pic->height; ++j) {
    uint8_t* argb =
        reinterpret_cast<uint8_t*>(pic->argb + j * pic->argb_stride);
    for (int i = 0; i < pic->width; ++i) {
      for (int k = 0; k < 3; ++k) {  // blue, green and red
        *argb++ = absl::Uniform<int32_t>(rnd, 0, 255);
      }
      *argb++ = has_alpha ? absl::Uniform<int32_t>(rnd, 0, 255) : 255;  // alpha
    }
  }
}

}  // namespace

// We first encode pic with trivial alpha, then modify pic to have non-trivial
// alpha and encode it again.
TEST(WebPEnc, TestModifyPicBetweenEncodes) {
  WebPConfig config;
  CHECK(WebPConfigInit(&config));
  config.lossless = 0;  // To force YUVA sample initialization during encode.
  WebPPicture pic;
  CHECK(WebPPictureInit(&pic));
  pic.width = 20;
  pic.height = 20;
  CHECK(WebPPictureAllocARGB(&pic));

  // Encode pic without alpha.
  GenerateRandomARGBPic(&pic, false);
  std::string out1;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &out1;
  CHECK(WebPEncode(&config, &pic));

  // Modify pic so that it has alpha.
  GenerateRandomARGBPic(&pic, true);

  // Encode again to make sure YUVA samples are reinitialized from RGBA data.
  std::string out2;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &out2;
  CHECK(WebPEncode(&config, &pic));

  CHECK_STRNE(out1.c_str(), out2.c_str());
  WebPPictureFree(&pic);
}

TEST(WebPEnc, TestPlaneDistortionStride) {
  const int w = 16;
  const int h = 16;
  const size_t src_stride = w + 7;
  const size_t ref_stride = w + 13;
  std::vector<uint8_t> src_tight(w * h);
  std::vector<uint8_t> ref_tight(w * h);
  std::vector<uint8_t> src_padded(src_stride * h, 0xaa);
  std::vector<uint8_t> ref_padded(ref_stride * h, 0x55);

  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const uint8_t s = static_cast<uint8_t>((x * 17 + y * 31) & 0xff);
      const uint8_t r = static_cast<uint8_t>((x * 13 + y * 29 + 5) & 0xff);
      src_tight[y * w + x] = s;
      ref_tight[y * w + x] = r;
      src_padded[y * src_stride + x] = s;
      ref_padded[y * ref_stride + x] = r;
    }
  }

  for (int type : {0, 1, 2}) {
    float disto_tight = 0.f, result_tight = 0.f;
    float disto_padded = 0.f, result_padded = 0.f;
    ASSERT_EQ(WebPPlaneDistortion(src_tight.data(), w, ref_tight.data(), w, w,
                                  h, 1, type, &disto_tight, &result_tight),
              1);
    ASSERT_EQ(WebPPlaneDistortion(src_padded.data(), src_stride,
                                  ref_padded.data(), ref_stride, w, h, 1, type,
                                  &disto_padded, &result_padded),
              1);
    EXPECT_FLOAT_EQ(disto_tight, disto_padded) << "type=" << type;
    EXPECT_FLOAT_EQ(result_tight, result_padded) << "type=" << type;
  }
}

TEST(WebPEnc, TestPictureImportRGBXStrideValidation) {
  for (int use_argb : {0, 1}) {
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.width = 8;
    pic.height = 8;
    pic.use_argb = use_argb;

    std::vector<uint8_t> buf(4 * pic.width * pic.height, 0);
    // RGBX and BGRX have 4 bytes per pixel (step = 4), so stride = 3 * width
    // (and -3 * width) must be rejected.
    EXPECT_EQ(WebPPictureImportRGBX(&pic, buf.data(), 3 * pic.width), 0);
    EXPECT_EQ(WebPPictureImportBGRX(&pic, buf.data(), 3 * pic.width), 0);
    EXPECT_EQ(WebPPictureImportRGBX(
                  &pic, buf.data() + (pic.height - 1) * 3 * pic.width,
                  -3 * pic.width),
              0);
    EXPECT_EQ(WebPPictureImportBGRX(
                  &pic, buf.data() + (pic.height - 1) * 3 * pic.width,
                  -3 * pic.width),
              0);
    EXPECT_EQ(WebPPictureImportRGBX(&pic, buf.data(), 4 * pic.width), 1);
    EXPECT_EQ(WebPPictureImportBGRX(&pic, buf.data(), 4 * pic.width), 1);
    EXPECT_EQ(WebPPictureImportRGBX(
                  &pic, buf.data() + (pic.height - 1) * 4 * pic.width,
                  -4 * pic.width),
              1);
    EXPECT_EQ(WebPPictureImportBGRX(
                  &pic, buf.data() + (pic.height - 1) * 4 * pic.width,
                  -4 * pic.width),
              1);
    // Test recycling WebPPicture with updated dimensions without calling
    // WebPPictureFree beforehand.
    pic.width = 16;
    pic.height = 16;
    std::vector<uint8_t> buf2(4 * pic.width * pic.height, 0);
    EXPECT_EQ(WebPPictureImportRGBX(&pic, buf2.data(), 4 * pic.width), 1);
    EXPECT_EQ(WebPPictureImportBGRX(&pic, buf2.data(), 4 * pic.width), 1);
    WebPPictureFree(&pic);
  }
}

TEST(WebPEnc, TestLosslessEncodeAfterARGBToYUVA) {
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 16;
  pic.height = 16;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  for (int i = 0; i < pic.width * pic.height; ++i) {
    pic.argb[i] = 0xffffffffu;
  }

  // Convert to YUVA: sets use_argb = 0, but leaves pic.argb non-NULL.
  ASSERT_TRUE(WebPPictureARGBToYUVA(&pic, WEBP_YUV420));
  ASSERT_EQ(pic.use_argb, 0);
  ASSERT_NE(pic.argb, nullptr);

  // Modify the YUVA plane to black (Y = 16, U = 128, V = 128).
  memset(pic.y, 16, pic.y_stride * pic.height);
  memset(pic.u, 128, pic.uv_stride * ((pic.height + 1) / 2));
  memset(pic.v, 128, pic.uv_stride * ((pic.height + 1) / 2));

  std::string out;
  pic.writer = WebPStringWrite;
  pic.custom_ptr = &out;
  // Lossless WebPEncode must convert the active YUVA buffer rather than
  // encoding the stale pic.argb buffer.
  ASSERT_TRUE(WebPEncode(&config, &pic));
  EXPECT_EQ(pic.use_argb, 1);
  // After YUVAToARGB of black (Y=16, U=128, V=128), pic.argb[0] is black
  // (0xff000000), not stale white (0xffffffff).
  EXPECT_EQ(pic.argb[0], 0xff000000u);
  WebPPictureFree(&pic);
}

TEST(WebPEnc, TestPictureCopyCropRescaleNullAlpha) {
  // colorspace has WEBP_CSP_ALPHA_BIT (WEBP_YUV420A), but a == NULL.
  // WebPPictureCopy, WebPPictureCrop, and WebPPictureRescale must reject
  // such pictures with unallocated alpha planes.
  WebPPicture src;
  ASSERT_TRUE(WebPPictureInit(&src));
  src.width = 16;
  src.height = 16;
  src.use_argb = 0;
  src.colorspace = WEBP_YUV420;
  ASSERT_TRUE(WebPPictureAlloc(&src));
  memset(src.y, 128, src.y_stride * src.height);
  memset(src.u, 128, src.uv_stride * ((src.height + 1) / 2));
  memset(src.v, 128, src.uv_stride * ((src.height + 1) / 2));
  // Set alpha bit without allocating an alpha plane.
  src.colorspace = WEBP_YUV420A;
  ASSERT_EQ(src.a, nullptr);

  WebPPicture copy;
  ASSERT_TRUE(WebPPictureInit(&copy));
  EXPECT_EQ(WebPPictureCopy(&src, &copy), 0);
  EXPECT_EQ(src.error_code, VP8_ENC_ERROR_NULL_PARAMETER);

  EXPECT_EQ(WebPPictureCrop(&src, 0, 0, 8, 8), 0);
  EXPECT_EQ(src.error_code, VP8_ENC_ERROR_NULL_PARAMETER);

  EXPECT_EQ(WebPPictureRescale(&src, 8, 8), 0);
  EXPECT_EQ(src.error_code, VP8_ENC_ERROR_NULL_PARAMETER);

  WebPPictureFree(&copy);
  WebPPictureFree(&src);
}

TEST(WebPEnc, TestPictureRescaleAlphaPlaneWithoutAlphaBit) {
  // colorspace does NOT have WEBP_CSP_ALPHA_BIT (WEBP_YUV420),
  // but pic.a != NULL. WebPPictureRescale must not attempt to rescale into a
  // NULL tmp.a plane.
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 16;
  pic.height = 16;
  pic.use_argb = 0;
  pic.colorspace = WEBP_YUV420A;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  memset(pic.y, 200, pic.y_stride * pic.height);
  memset(pic.u, 128, pic.uv_stride * ((pic.height + 1) / 2));
  memset(pic.v, 128, pic.uv_stride * ((pic.height + 1) / 2));
  memset(pic.a, 128, pic.a_stride * pic.height);
  // Clear alpha bit while keeping pic.a non-NULL.
  pic.colorspace = WEBP_YUV420;
  ASSERT_TRUE(WebPPictureRescale(&pic, 8, 8));
  EXPECT_EQ(pic.a, nullptr);
  EXPECT_EQ(pic.y[0], 200);
  WebPPictureFree(&pic);
}

TEST(WebPEnc, TestPalettedAlphaHorizontalFilterCropTop) {
  // Encode a 256x500 lossy+alpha image where each row has a constant alpha
  // value in a 32-value cycle. With WEBP_FILTER_HORIZONTAL (or
  // WEBP_FILTER_NONE), the alpha stream is encoded as 8-bit paletted lossless
  // alpha (ExtractPalettedAlphaRows). Decoding with crop_top = 400 (which also
  // exceeds the 120-row alpha sliding window) must preserve exact alpha values.
  const int kWidth = 256;
  const int kHeight = 500;
  const int kCropTop = 400;
  const int kCropHeight = 100;

  for (int alpha_filtering : {0, 1, 2}) {
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.width = kWidth;
    pic.height = kHeight;
    pic.use_argb = 0;
    pic.colorspace = WEBP_YUV420A;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    memset(pic.y, 128, pic.y_stride * kHeight);
    memset(pic.u, 128, pic.uv_stride * ((kHeight + 1) / 2));
    memset(pic.v, 128, pic.uv_stride * ((kHeight + 1) / 2));
    for (int y = 0; y < kHeight; ++y) {
      const uint8_t a_val = static_cast<uint8_t>(50 + (y % 32) * 5);
      memset(pic.a + y * pic.a_stride, a_val, kWidth);
    }

    WebPConfig config;
    ASSERT_TRUE(WebPConfigInit(&config));
    config.lossless = 0;
    config.method = 0;
    config.alpha_compression = 1;
    config.alpha_filtering = alpha_filtering;
    config.alpha_quality = 100;

    WebPMemoryWriter writer;
    WebPMemoryWriterInit(&writer);
    pic.writer = WebPMemoryWrite;
    pic.custom_ptr = &writer;
    ASSERT_TRUE(WebPEncode(&config, &pic));
    WebPPictureFree(&pic);

    for (int incremental : {0, 1}) {
      WebPDecoderConfig dec_config;
      ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
      dec_config.options.use_cropping = 1;
      dec_config.options.crop_left = 0;
      dec_config.options.crop_top = kCropTop;
      dec_config.options.crop_width = kWidth;
      dec_config.options.crop_height = kCropHeight;
      dec_config.output.colorspace = MODE_YUVA;

      if (!incremental) {
        ASSERT_EQ(WebPDecode(writer.mem, writer.size, &dec_config),
                  VP8_STATUS_OK);
      } else {
        WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &dec_config);
        ASSERT_NE(idec, nullptr);
        ASSERT_EQ(WebPIUpdate(idec, writer.mem, writer.size), VP8_STATUS_OK);
        WebPIDelete(idec);
      }

      ASSERT_EQ(dec_config.output.width, kWidth);
      ASSERT_EQ(dec_config.output.height, kCropHeight);
      for (int y = 0; y < kCropHeight; ++y) {
        const uint8_t expected_a =
            static_cast<uint8_t>(50 + ((kCropTop + y) % 32) * 5);
        const uint8_t* const row_a =
            dec_config.output.u.YUVA.a + y * dec_config.output.u.YUVA.a_stride;
        ASSERT_EQ(row_a[0], expected_a)
            << "alpha_filtering=" << alpha_filtering
            << " incremental=" << incremental << " y=" << y;
        ASSERT_EQ(row_a[kWidth - 1], expected_a);
      }
      WebPFreeDecBuffer(&dec_config.output);
    }

    WebPMemoryWriterClear(&writer);
  }
}

TEST(WebPEnc, TestValidateAllocatedPicture) {
  EXPECT_FALSE(WebPValidateAllocatedPicture(nullptr));

  // Unallocated YUV picture must fail validation with
  // VP8_ENC_ERROR_NULL_PARAMETER.
  WebPPicture unalloc;
  ASSERT_TRUE(WebPPictureInit(&unalloc));
  unalloc.width = 16;
  unalloc.height = 16;
  unalloc.use_argb = 0;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&unalloc));
  EXPECT_EQ(unalloc.error_code, VP8_ENC_ERROR_NULL_PARAMETER);

  // Allocated YUV picture must pass validation, but fail if any required plane
  // is null.
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 16;
  pic.height = 16;
  pic.use_argb = 0;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  EXPECT_TRUE(WebPValidateAllocatedPicture(&pic));

  uint8_t* const saved_y = pic.y;
  pic.y = nullptr;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&pic));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_NULL_PARAMETER);
  pic.y = saved_y;

  uint8_t* const saved_u = pic.u;
  pic.u = nullptr;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&pic));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_NULL_PARAMETER);
  pic.u = saved_u;

  uint8_t* const saved_v = pic.v;
  pic.v = nullptr;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&pic));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_NULL_PARAMETER);
  pic.v = saved_v;

  WebPPictureFree(&pic);

  // Allocated YUV picture with alpha must pass validation, but fail if the
  // alpha plane is null.
  WebPPicture yuva_pic;
  ASSERT_TRUE(WebPPictureInit(&yuva_pic));
  yuva_pic.width = 16;
  yuva_pic.height = 16;
  yuva_pic.use_argb = 0;
  yuva_pic.colorspace = WEBP_YUV420A;
  ASSERT_TRUE(WebPPictureAlloc(&yuva_pic));
  EXPECT_TRUE(WebPValidateAllocatedPicture(&yuva_pic));

  uint8_t* const saved_a = yuva_pic.a;
  yuva_pic.a = nullptr;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&yuva_pic));
  EXPECT_EQ(yuva_pic.error_code, VP8_ENC_ERROR_NULL_PARAMETER);
  yuva_pic.a = saved_a;

  WebPPictureFree(&yuva_pic);
}

TEST(WebPEnc, TestValidateAllocatedPictureARGB) {
  // Unallocated ARGB picture must fail validation with
  // VP8_ENC_ERROR_NULL_PARAMETER.
  WebPPicture unalloc;
  ASSERT_TRUE(WebPPictureInit(&unalloc));
  unalloc.width = 16;
  unalloc.height = 16;
  unalloc.use_argb = 1;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&unalloc));
  EXPECT_EQ(unalloc.error_code, VP8_ENC_ERROR_NULL_PARAMETER);

  // Allocated ARGB picture must pass validation, but fail if argb plane is
  // null.
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 16;
  pic.height = 16;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  EXPECT_TRUE(WebPValidateAllocatedPicture(&pic));

  uint32_t* const saved = pic.argb;
  pic.argb = nullptr;
  EXPECT_FALSE(WebPValidateAllocatedPicture(&pic));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_NULL_PARAMETER);
  pic.argb = saved;

  WebPPictureFree(&pic);
}

TEST(WebPEnc, TestUnallocatedPicture) {
  // Unallocated WebPPicture handling across picture utility functions.
  for (int use_argb : {0, 1}) {
    WebPPicture unalloc;
    ASSERT_TRUE(WebPPictureInit(&unalloc));
    unalloc.width = 16;
    unalloc.height = 16;
    unalloc.use_argb = use_argb;

    WebPPicture dst;
    ASSERT_TRUE(WebPPictureInit(&dst));
    EXPECT_EQ(WebPPictureCopy(&unalloc, &dst), 0);
    EXPECT_EQ(WebPPictureCrop(&unalloc, 0, 0, 8, 8), 0);
    EXPECT_EQ(WebPPictureRescale(&unalloc, 8, 8), 0);
    WebPReplaceTransparentPixels(&unalloc, 0);
    WebPCleanupTransparentArea(&unalloc);
    WebPBlendAlpha(&unalloc, 0xffffff);

    float disto[5];
    EXPECT_EQ(WebPPictureDistortion(&unalloc, &unalloc, 0, disto), 0);

    unalloc.error_code = VP8_ENC_OK;
    EXPECT_EQ(WebPPictureView(&unalloc, 4, 4, 8, 8, &dst), 0);
    EXPECT_EQ(unalloc.error_code, VP8_ENC_ERROR_NULL_PARAMETER);
    WebPPictureFree(&dst);
    WebPPictureFree(&unalloc);
  }
}

TEST(WebPEnc, TestPlaneDistortionStepOverflow) {
  // WebPPlaneDistortion with x_step * width overflowing size_t must fail.
  uint8_t buf[16] = {0};
  float disto = 0.f, result = 0.f;
  const size_t huge_step = static_cast<size_t>(1) << (sizeof(size_t) * 8 - 2);
  EXPECT_EQ(
      WebPPlaneDistortion(buf, 4, buf, 4, 4, 4, huge_step, 0, &disto, &result),
      0);
}

TEST(WebPEnc, TestLosslessPalettedNegativeArgbStride) {
  // Lossless paletted encoding with negative argb_stride.
  const int kWidth = 32;
  const int kHeight = 32;
  std::vector<uint32_t> argb_buf(kWidth * kHeight);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      // Use 4 distinct colors so VP8L selects palette transform.
      const uint32_t colors[4] = {0xff112233u, 0xff445566u, 0xff778899u,
                                  0xffaabbccu};
      argb_buf[y * kWidth + x] = colors[(x + y) & 3];
    }
  }

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = kWidth;
  pic.height = kHeight;
  pic.use_argb = 1;
  pic.argb = argb_buf.data() + (kHeight - 1) * kWidth;
  pic.argb_stride = -kWidth;

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 1;
  config.method = 0;

  WebPMemoryWriter writer;
  WebPMemoryWriterInit(&writer);
  pic.writer = WebPMemoryWrite;
  pic.custom_ptr = &writer;
  ASSERT_EQ(WebPEncode(&config, &pic), 1);

  int dec_w = 0, dec_h = 0;
  uint8_t* const decoded =
      WebPDecodeBGRA(writer.mem, writer.size, &dec_w, &dec_h);
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(dec_w, kWidth);
  EXPECT_EQ(dec_h, kHeight);
  const uint32_t* const dec_argb = reinterpret_cast<const uint32_t*>(decoded);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      ASSERT_EQ(dec_argb[y * kWidth + x],
                argb_buf[(kHeight - 1 - y) * kWidth + x]);
    }
  }
  WebPFree(decoded);
  WebPMemoryWriterClear(&writer);
}

TEST(WebPEnc, TestBlendAlphaPartialPlanes) {
  // WebPBlendAlpha with partial planes (e.g. Y+A without U/V, or U/V+A without
  // Y) must safely return without modifying buffers.
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 4;
  pic.height = 4;
  pic.use_argb = 0;
  pic.colorspace = WEBP_YUV420A;
  std::vector<uint8_t> y_plane(16, 0);
  std::vector<uint8_t> a_plane(16, 128);
  pic.y = y_plane.data();
  pic.y_stride = 4;
  pic.a = a_plane.data();
  pic.a_stride = 4;
  // u and v are NULL: WebPBlendAlpha must safely do nothing.
  WebPBlendAlpha(&pic, 0xffffff);
  EXPECT_EQ(y_plane[0], 0);
  EXPECT_EQ(a_plane[0], 128);

  // Only U/V and A (Y is NULL): WebPBlendAlpha must safely do nothing.
  std::vector<uint8_t> u_plane(4, 0);
  std::vector<uint8_t> v_plane(4, 0);
  pic.y = nullptr;
  pic.u = u_plane.data();
  pic.v = v_plane.data();
  pic.uv_stride = 2;
  WebPBlendAlpha(&pic, 0xff0000);
  EXPECT_EQ(v_plane[0], 0);
  EXPECT_EQ(a_plane[0], 128);
}

TEST(WebPEnc, TestPictureCopyCropPartialPlanes) {
  // WebPPictureCopy and WebPPictureCrop with partial planes (e.g. Y+A
  // without U/V, or U/V without Y) must fail.
  WebPPicture src;
  ASSERT_TRUE(WebPPictureInit(&src));
  src.width = 16;
  src.height = 16;
  src.use_argb = 0;
  src.colorspace = WEBP_YUV420A;
  std::vector<uint8_t> y_plane(16 * 16, 42);
  std::vector<uint8_t> a_plane(16 * 16, 128);
  src.y = y_plane.data();
  src.y_stride = 16;
  src.a = a_plane.data();
  src.a_stride = 16;
  // u and v are NULL.
  WebPPicture dst;
  ASSERT_TRUE(WebPPictureInit(&dst));
  EXPECT_EQ(WebPPictureCopy(&src, &dst), 0);
  EXPECT_EQ(WebPPictureCrop(&src, 2, 2, 8, 8), 0);

  // Y is NULL, but U and V are set.
  std::vector<uint8_t> uv_plane(8 * 8, 42);
  src.y = nullptr;
  src.u = uv_plane.data();
  src.v = uv_plane.data();
  src.uv_stride = 8;
  EXPECT_EQ(WebPPictureCopy(&src, &dst), 0);
  EXPECT_EQ(WebPPictureCrop(&src, 2, 2, 8, 8), 0);
}

TEST(WebPEnc, TestARGBToYUVAStrideBounds) {
  // WebPPictureARGBToYUVA must reject argb_stride > INT_MAX / 4 (which would
  // overflow 4 * argb_stride) and invalid dimensions before scanning alpha in
  // CheckNonOpaque.
  uint32_t argb[16 * 16];
  for (int i = 0; i < 16 * 16; ++i) argb[i] = 0x80112233u;

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 4;
  pic.height = 1;
  pic.use_argb = 1;
  pic.argb = argb;
  pic.argb_stride = (1 << 29) + 16;
  EXPECT_EQ(WebPPictureARGBToYUVA(&pic, WEBP_YUV420), 0);
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_BAD_DIMENSION);

  pic.argb_stride = 4;
  pic.width = 0;
  EXPECT_EQ(WebPPictureARGBToYUVA(&pic, WEBP_YUV420), 0);
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_BAD_DIMENSION);
}

TEST(WebPEnc, TestPictureHasTransparencyStrideBounds) {
  // WebPPictureHasTransparency with negative argb_stride.
  uint32_t argb[16 * 16];
  for (int i = 0; i < 16 * 16; ++i) argb[i] = 0x80112233u;

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 4;
  pic.use_argb = 1;
  pic.height = 4;
  pic.argb = argb + 3 * 4;
  pic.argb_stride = -4;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 1);
}

TEST(WebPEnc, TestNegativeImageHintRejected) {
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.image_hint = static_cast<WebPImageHint>(-1);
  EXPECT_EQ(0, WebPValidateConfig(&config));
}

static int AbortInResetAllMBInfoHook(int percent,
                                     const WebPPicture* const picture) {
  (void)picture;
  return (percent >= 20) ? 0 : 1;
}

TEST(WebPEnc, TestAnalysisAbortInResetAllMBInfo) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 16;
  pic.height = 16;
  pic.use_argb = 0;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  memset(pic.y, 128, pic.y_stride * pic.height);
  memset(pic.u, 128, pic.uv_stride * ((pic.height + 1) / 2));
  memset(pic.v, 128, pic.uv_stride * ((pic.height + 1) / 2));
  pic.progress_hook = AbortInResetAllMBInfoHook;

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.lossless = 0;
  config.segments = 1;
  config.method = 4;

  WebPMemoryWriter writer;
  WebPMemoryWriterInit(&writer);
  pic.writer = WebPMemoryWrite;
  pic.custom_ptr = &writer;
  EXPECT_EQ(0, WebPEncode(&config, &pic));
  EXPECT_EQ(VP8_ENC_ERROR_USER_ABORT, pic.error_code);

  WebPMemoryWriterClear(&writer);
  WebPPictureFree(&pic);
}

TEST(WebPEnc, TestPictureImportNullPreservesPicture) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 8;
  pic.height = 8;
  pic.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&pic));
  pic.argb[0] = 0x12345678u;

  EXPECT_EQ(0, WebPPictureImportRGB(&pic, nullptr, 8 * 3));
  EXPECT_EQ(VP8_ENC_ERROR_NULL_PARAMETER, pic.error_code);
  ASSERT_NE(nullptr, pic.argb);
  EXPECT_EQ(0x12345678u, pic.argb[0]);
  WebPPictureFree(&pic);
}

TEST(WebPEnc, TestPictureDistortionUnallocatedPicture) {
  WebPPicture src, ref;
  ASSERT_TRUE(WebPPictureInit(&src));
  ASSERT_TRUE(WebPPictureInit(&ref));
  src.width = ref.width = 8;
  src.height = ref.height = 8;
  src.use_argb = ref.use_argb = 0;
  // Allocate src, but leave ref unallocated (NULL planes).
  ASSERT_TRUE(WebPPictureAlloc(&src));

  float result[5] = {-1.f, -1.f, -1.f, -1.f, -1.f};
  EXPECT_EQ(0, WebPPictureDistortion(&src, &ref, 0, result));

  WebPPictureFree(&src);
  WebPPictureFree(&ref);
}

TEST(WebPEnc, TestAlphaStatsInitialized) {
  // 1. Uncompressed alpha (alpha_compression = 0) and lossless alpha fallback
  // (tiny 2x2 image where lossless ALPH > raw 4 bytes) must leave all lossless
  // stats initialized to 0.
  for (int alpha_compression : {0, 1}) {
    for (int alpha_filtering : {0, 1, 2}) {
      WebPPicture pic;
      ASSERT_TRUE(WebPPictureInit(&pic));
      pic.width = 2;
      pic.height = 2;
      pic.use_argb = 1;
      ASSERT_TRUE(WebPPictureAlloc(&pic));
      pic.argb[0] = 0x10112233u;
      pic.argb[1] = 0x40445566u;
      pic.argb[2] = 0x80778899u;
      pic.argb[3] = 0xc0aabbccu;

      WebPAuxStats stats;
      memset(&stats, 0xff, sizeof(stats));
      pic.stats = &stats;

      WebPMemoryWriter writer;
      WebPMemoryWriterInit(&writer);
      pic.writer = WebPMemoryWrite;
      pic.custom_ptr = &writer;

      WebPConfig config;
      ASSERT_TRUE(WebPConfigInit(&config));
      config.lossless = 0;
      config.alpha_compression = alpha_compression;
      config.alpha_filtering = alpha_filtering;
      config.alpha_quality = 100;

      ASSERT_EQ(1, WebPEncode(&config, &pic));
      EXPECT_EQ(5, stats.alpha_data_size);
      EXPECT_EQ(0u, stats.lossless_features);
      EXPECT_EQ(0, stats.histogram_bits);
      EXPECT_EQ(0, stats.transform_bits);
      EXPECT_EQ(0, stats.cross_color_transform_bits);
      EXPECT_EQ(0, stats.cache_bits);
      EXPECT_EQ(0, stats.palette_size);
      EXPECT_EQ(0, stats.lossless_size);
      EXPECT_EQ(0, stats.lossless_hdr_size);
      EXPECT_EQ(0, stats.lossless_data_size);

      WebPMemoryWriterClear(&writer);
      WebPPictureFree(&pic);
    }
  }

  // 2. Compressible alpha with alpha_compression = 1 must populate lossless
  // stats.
  for (int alpha_filtering : {0, 1, 2}) {
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.width = 32;
    pic.height = 32;
    pic.use_argb = 1;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    for (int i = 0; i < 32 * 32; ++i) {
      pic.argb[i] =
          (static_cast<uint32_t>(32 + ((i * 37 + (i >> 5) * 13) & 0x7f))
           << 24) |
          0x112233u;
    }

    WebPAuxStats stats;
    memset(&stats, 0xff, sizeof(stats));
    pic.stats = &stats;

    WebPMemoryWriter writer;
    WebPMemoryWriterInit(&writer);
    pic.writer = WebPMemoryWrite;
    pic.custom_ptr = &writer;

    WebPConfig config;
    ASSERT_TRUE(WebPConfigInit(&config));
    config.lossless = 0;
    config.alpha_compression = 1;
    config.alpha_filtering = alpha_filtering;

    ASSERT_EQ(1, WebPEncode(&config, &pic));
    EXPECT_GT(stats.alpha_data_size, 0);
    EXPECT_GT(stats.lossless_size, 0);
    EXPECT_GT(stats.lossless_hdr_size, 0);
    EXPECT_GT(stats.lossless_data_size, 0);

    WebPMemoryWriterClear(&writer);
    WebPPictureFree(&pic);
  }
}

//-----------------------------------------------------------------------------

namespace {

int AbortProgress(int percent, const WebPPicture* const picture) {
  const int stop = *static_cast<const int*>(picture->user_data);
  return (percent < stop);
}

void AbortEncodeTest(const WebPPicture& pic, bool lossless) {
  int stop;
  WebPPicture picture;
  WebPAuxStats stats;

  // Note: we don't call WebPPictureInit(&picture) explicitly, since
  // WebPPictureCopy() must work with uninitialized output (valgrind checked).
  EXPECT_TRUE(WebPPictureCopy(&pic, &picture));
  picture.stats = &stats;
  picture.progress_hook = AbortProgress;
  picture.user_data = &stop;

  WebPConfig config;
  EXPECT_TRUE(WebPConfigInit(&config));
  config.partitions = 3;
  config.segments = 2;
  config.preprocessing = 2;
  config.target_size = 50000;
  config.filter_strength = 0;
  config.filter_type = 1;
  config.lossless = !!lossless;
  for (int n = 0; n < 30; ++n) {
    config.method = n % 7;
    EXPECT_TRUE(WebPValidateConfig(&config));
    stop = (n * 17) % 100;
    EXPECT_FALSE(WebPEncode(&config, &picture));
    EXPECT_EQ(VP8_ENC_ERROR_USER_ABORT, picture.error_code);
    EXPECT_EQ(&stop, picture.user_data);
    EXPECT_TRUE(picture.progress_hook == AbortProgress);
  }
  WebPPictureFree(&picture);
}

// The target size is for the whole file, alpha included.
TEST(WebPEnc, TestTargetSizeCountsAlpha) {
  const int kSize = 256;
  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  picture.width = kSize;
  picture.height = kSize;
  picture.use_argb = 1;
  ASSERT_TRUE(WebPPictureAlloc(&picture));
  uint32_t seed = 1;
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      seed = seed * 1103515245u + 12345u;
      const uint32_t noise = seed >> 16;
      const uint32_t a = (x + y) / 4 + (noise & 15);
      const uint32_t r = x / 2 + ((noise >> 4) & 63);
      const uint32_t g = y / 2 + ((noise >> 6) & 63);
      const uint32_t b = (x + y) / 4 + ((noise >> 8) & 63);
      picture.argb[y * picture.argb_stride + x] =
          (a << 24) | (r << 16) | (g << 8) | b;
    }
  }

  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  config.pass = 10;
  for (int target_size : {50000, 60000}) {
    for (int method : {2, 4}) {
      for (int thread_level : {0, 1}) {
        SCOPED_TRACE(testing::Message()
                     << "target_size: " << target_size << " method: " << method
                     << " thread_level: " << thread_level);
        config.target_size = target_size;
        config.method = method;
        config.thread_level = thread_level;
        WebPMemoryWriter writer;
        WebPMemoryWriterInit(&writer);
        picture.writer = WebPMemoryWrite;
        picture.custom_ptr = &writer;
        WebPPicture copy;
        ASSERT_TRUE(WebPPictureCopy(&picture, &copy));
        EXPECT_TRUE(WebPEncode(&config, &copy));
        EXPECT_NEAR(static_cast<double>(writer.size), target_size,
                    target_size * 0.05);
        WebPPictureFree(&copy);
        WebPMemoryWriterClear(&writer);
      }
    }
  }
  WebPPictureFree(&picture);
}

struct DecodedImage {
  int width = 0;
  int height = 0;
  int channels = 0;
  std::vector<uint8_t> pixels;

  int Width() const { return width; }
  int Height() const { return height; }
  int WidthStep() const { return channels * width; }
  const uint8_t* ImageData() const { return pixels.data(); }
  const uint8_t* operator()(int x, int y) const {
    return &pixels[(y * width + x) * channels];
  }
};

DecodedImage DecodeWebPImage(absl::string_view filename, int channels) {
  std::string webp_bytes;
  testing::ReadTestFileToStringOrDie(filename, &webp_bytes);
  DecodedImage img;
  img.channels = channels;
  uint8_t* const raw =
      (channels == 4)
          ? WebPDecodeRGBA(reinterpret_cast<const uint8_t*>(webp_bytes.data()),
                           webp_bytes.size(), &img.width, &img.height)
          : WebPDecodeRGB(reinterpret_cast<const uint8_t*>(webp_bytes.data()),
                          webp_bytes.size(), &img.width, &img.height);
  CHECK(raw != nullptr);
  img.pixels.assign(
      raw, raw + static_cast<size_t>(img.width) * img.height * channels);
  WebPFree(raw);
  return img;
}

void DecompressAndCheck(const uint8_t* const data, size_t data_size,
                        const DecodedImage& ref, bool is_rgb,
                        int max_allowed_diff, bool ignore_transparent_rgb,
                        int num_channels_to_compare) {
  const int kNumChannels = 4;  // R+G+B+A
  CHECK(data);
  CHECK_GT(data_size, 0u);
  int w, h;
  const uint8_t* const out = is_rgb ? WebPDecodeRGBA(data, data_size, &w, &h)
                                    : WebPDecodeBGRA(data, data_size, &w, &h);
  free(const_cast<uint8_t*>(data));
  CHECK(out);
  CHECK_EQ(ref.Width(), w);
  CHECK_EQ(ref.Height(), h);
  int diff_sums[kNumChannels] = {0, 0, 0, 0};
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const int out_offset = 4 * (x + y * w);
      if (num_channels_to_compare > 3 && ignore_transparent_rgb &&
          ref(x, y)[3] == 0) {
        diff_sums[3] += abs(out[out_offset + 3] - ref(x, y)[3]);
      } else {
        for (int c = 0; c < num_channels_to_compare; ++c) {
          diff_sums[c] += abs(out[out_offset + c] - ref(x, y)[c]);
        }
      }
    }
  }
  for (int c = 0; c < num_channels_to_compare; ++c) {
    diff_sums[c] /= w * h;
    CHECK_LE(diff_sums[c], max_allowed_diff);
  }
  CHECK_EQ(diff_sums[3], 0) << "Alpha not lossless!";
  free(const_cast<uint8_t*>(out));
}

}  // namespace

TEST(WebPEnc, TestProgressAbort) {
  WebPPicture picture;
  // LoadPicture imports into YUV420 when use_argb == false.
  CHECK(LoadPicture("icc_xmp_ex.webp", &picture, /*keep_alpha=*/false,
                    /*use_argb=*/false));
  CHECK_EQ(picture.use_argb, 0);

  AbortEncodeTest(picture, false);
  WebPPictureFree(&picture);
}

TEST(WebPEnc, TestProgressAbortLossless) {
  WebPPicture picture;
  CHECK(LoadPicture("lossless_vec_2_0.webp", &picture));

  AbortEncodeTest(picture, true);
  WebPPictureFree(&picture);
}

TEST(WebPEnc, TestLosslessRGBA) {
  const DecodedImage rgb = DecodeWebPImage("lossy_alpha1.webp", 3);
  const DecodedImage rgba = DecodeWebPImage("lossy_alpha1.webp", 4);
  const int width = rgb.Width();
  const int height = rgb.Height();

  uint8_t* out;
  size_t size;

  // RGB
  size = WebPEncodeLosslessRGB(rgb.ImageData(), width, height, rgb.WidthStep(),
                               &out);
  DecompressAndCheck(out, size, rgba, true, 0,
                     true /* ignore_transparent_rgb */, 3);

  // BGR
  size = WebPEncodeLosslessBGR(rgb.ImageData(), width, height, rgb.WidthStep(),
                               &out);
  DecompressAndCheck(out, size, rgba, false, 0,
                     true /* ignore_transparent_rgb */, 3);

  // RGBA
  size = WebPEncodeLosslessRGBA(rgba.ImageData(), width, height,
                                rgba.WidthStep(), &out);
  DecompressAndCheck(out, size, rgba, true, 0,
                     true /* ignore_transparent_rgb */, 4);

  // BGRA
  size = WebPEncodeLosslessBGRA(rgba.ImageData(), width, height,
                                rgba.WidthStep(), &out);
  DecompressAndCheck(out, size, rgba, false, 0,
                     true /* ignore_transparent_rgb */, 4);
}

TEST(WebPEnc, TestRGBA) {
  const DecodedImage rgb = DecodeWebPImage("lossy_alpha1.webp", 3);
  const DecodedImage rgba = DecodeWebPImage("lossy_alpha1.webp", 4);
  const int width = rgb.Width();
  const int height = rgb.Height();

  VP8CPUInfo CPUInfo_fastest = VP8GetCPUInfo;
  VP8CPUInfo CPUInfo_defaultC = nullptr;
  int q = 0;
  do {
    const int max_allowed_diff = 22 - q / 11;  // vague approximation
    uint8_t *out = nullptr, *out_defaultC = nullptr;
    size_t size, size_defaultC;

    // RGB
    VP8GetCPUInfo = CPUInfo_fastest;
    size =
        WebPEncodeRGB(rgb.ImageData(), width, height, rgb.WidthStep(), q, &out);
    VP8GetCPUInfo = CPUInfo_defaultC;
    size_defaultC = WebPEncodeRGB(rgb.ImageData(), width, height,
                                  rgb.WidthStep(), q, &out_defaultC);
    CHECK_EQ(size, size_defaultC);
    CHECK_EQ(0, memcmp(out, out_defaultC, size));
    free(out_defaultC);
    DecompressAndCheck(out, size, rgba, true, max_allowed_diff,
                       true /* ignore_transparent_rgb */, 3);

    // BGR
    VP8GetCPUInfo = CPUInfo_fastest;
    size =
        WebPEncodeBGR(rgb.ImageData(), width, height, rgb.WidthStep(), q, &out);
    VP8GetCPUInfo = CPUInfo_defaultC;
    size_defaultC = WebPEncodeBGR(rgb.ImageData(), width, height,
                                  rgb.WidthStep(), q, &out_defaultC);
    CHECK_EQ(size, size_defaultC);
    CHECK_EQ(0, memcmp(out, out_defaultC, size));
    free(out_defaultC);
    DecompressAndCheck(out, size, rgba, false, max_allowed_diff,
                       true /* ignore_transparent_rgb */, 3);

    // RGBA
    VP8GetCPUInfo = CPUInfo_fastest;
    size = WebPEncodeRGBA(rgba.ImageData(), width, height, rgba.WidthStep(), q,
                          &out);
    VP8GetCPUInfo = CPUInfo_defaultC;
    size_defaultC = WebPEncodeRGBA(rgba.ImageData(), width, height,
                                   rgba.WidthStep(), q, &out_defaultC);
    CHECK_EQ(size, size_defaultC);
    CHECK_EQ(0, memcmp(out, out_defaultC, size));
    free(out_defaultC);
    DecompressAndCheck(out, size, rgba, true, max_allowed_diff,
                       true /* ignore_transparent_rgb */, 4);

    // BGRA
    VP8GetCPUInfo = CPUInfo_fastest;
    size = WebPEncodeBGRA(rgba.ImageData(), width, height, rgba.WidthStep(), q,
                          &out);
    VP8GetCPUInfo = CPUInfo_defaultC;
    size_defaultC = WebPEncodeBGRA(rgba.ImageData(), width, height,
                                   rgba.WidthStep(), q, &out_defaultC);
    CHECK_EQ(size, size_defaultC);
    CHECK_EQ(0, memcmp(out, out_defaultC, size));
    free(out_defaultC);
    DecompressAndCheck(out, size, rgba, false, max_allowed_diff,
                       true /* ignore_transparent_rgb */, 4);

    q += 5;
  } while (q <= 100);

  VP8GetCPUInfo = CPUInfo_fastest;
}

TEST(WebPEnc, TestPictureImport) {
  const DecodedImage png4 = DecodeWebPImage("lossy_alpha1.webp", 4);
  const int w = png4.Width();
  const int h = png4.Height();

  float psnr[5];
  WebPPicture pic0, pic1;
  CHECK(WebPPictureInit(&pic0));
  CHECK(WebPPictureInit(&pic1));

  pic0.width = w;
  pic0.height = h;
  pic1.width = w;
  pic1.height = h;

  pic0.colorspace = WEBP_YUV420A;
  CHECK(WebPPictureImportRGBA(&pic0, png4.ImageData(), png4.WidthStep()));
  CHECK_EQ(pic0.colorspace, WEBP_YUV420A);
  pic1.colorspace = WEBP_YUV420A;
  CHECK(WebPPictureImportRGBX(&pic1, png4.ImageData(), png4.WidthStep()));
  CHECK_EQ(pic1.colorspace, WEBP_YUV420);
  pic0.colorspace = WEBP_YUV420;  // "remove" alpha before comparison
  CHECK(WebPPictureDistortion(&pic0, &pic1, 0, psnr));
  EXPECT_GE(psnr[0], 35.);
  EXPECT_GE(psnr[1], 40.);
  EXPECT_GE(psnr[2], 36.);
  EXPECT_GE(psnr[3], 99.);
  EXPECT_GE(psnr[4], 37.);

  pic0.colorspace = WEBP_YUV420A;
  CHECK(WebPPictureImportBGRA(&pic0, png4.ImageData(), png4.WidthStep()));
  CHECK_EQ(pic0.colorspace, WEBP_YUV420A);
  pic1.colorspace = WEBP_YUV420A;
  CHECK(WebPPictureImportBGRX(&pic1, png4.ImageData(), png4.WidthStep()));
  CHECK_EQ(pic1.colorspace, WEBP_YUV420);
  pic0.colorspace = WEBP_YUV420;  // "remove" alpha before comparison
  CHECK(WebPPictureDistortion(&pic0, &pic1, 0, psnr));
  EXPECT_GE(psnr[0], 34.);
  EXPECT_GE(psnr[1], 45.);
  EXPECT_GE(psnr[2], 38.);
  EXPECT_GE(psnr[3], 99.);
  EXPECT_GE(psnr[4], 38.);

  WebPPictureFree(&pic0);
  WebPPictureFree(&pic1);
}

TEST(WebPEnc, TestPictureImportFlip) {
  const DecodedImage png = DecodeWebPImage("examples/test.webp", 3);
  const int w = png.Width();
  const int h = png.Height();

  float psnr[5];
  for (int use_argb : {0, 1}) {
    WebPPicture pic0, pic1_flipped, pic1;
    for (WebPPicture* p : {&pic0, &pic1_flipped, &pic1}) {
      CHECK(WebPPictureInit(p));
      p->width = w;
      p->height = h;
      p->use_argb = use_argb;
      p->colorspace = WEBP_YUV420;
    }
    CHECK(WebPPictureImportRGB(&pic0, png.ImageData(), png.WidthStep()));
    // Import the image as flipped by using a negative stride.
    CHECK(WebPPictureImportRGB(
        &pic1_flipped, png.ImageData() + png.WidthStep() * (png.Height() - 1),
        -png.WidthStep()));
    ASSERT_EQ(WebPPictureAlloc(&pic1), 1);
    // Flip pic1_flipped to normal in pic1.
    for (int j = 0; j < h; ++j) {
      if (use_argb) {
        memcpy(pic1.argb + j * pic1.argb_stride,
               pic1_flipped.argb + (h - 1 - j) * pic1_flipped.argb_stride,
               sizeof(*pic1.argb) * pic1.width);
      } else {
        memcpy(pic1.y + j * pic1.y_stride,
               pic1_flipped.y + (h - 1 - j) * pic1_flipped.y_stride,
               sizeof(*pic1.y) * pic1.width);
        const int uv_height = (h + 1) / 2;
        if (j < uv_height) {
          memcpy(pic1.u + j * pic1.uv_stride,
                 pic1_flipped.u + (uv_height - 1 - j) * pic1_flipped.uv_stride,
                 sizeof(*pic1.u) * (pic1.width + 1) / 2);
          memcpy(pic1.v + j * pic1.uv_stride,
                 pic1_flipped.v + (uv_height - 1 - j) * pic1_flipped.uv_stride,
                 sizeof(*pic1.v) * (pic1.width + 1) / 2);
        }
      }
    }
    // Compare.
    CHECK(WebPPictureDistortion(&pic0, &pic1, 0, psnr));
    EXPECT_GE(psnr[0], 99.);
    EXPECT_GE(psnr[1], 99.);
    EXPECT_GE(psnr[2], 99.);
    WebPPictureFree(&pic0);
    WebPPictureFree(&pic1_flipped);
    WebPPictureFree(&pic1);
  }
}

// NaN compares false with everything, so it used to pass the range checks of
// WebPValidateConfig() and reach float to int casts.
TEST(Enc, ValidateConfigRejectsNaN) {
  const float kNaN = std::numeric_limits<float>::quiet_NaN();
  WebPConfig config;
  ASSERT_TRUE(WebPConfigInit(&config));
  EXPECT_TRUE(WebPValidateConfig(&config));
  config.quality = kNaN;
  EXPECT_FALSE(WebPValidateConfig(&config));
  ASSERT_TRUE(WebPConfigInit(&config));
  config.target_PSNR = kNaN;
  EXPECT_FALSE(WebPValidateConfig(&config));

  for (const int lossless : {0, 1}) {
    ASSERT_TRUE(WebPConfigInit(&config));
    config.lossless = lossless;
    config.quality = kNaN;
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.use_argb = lossless;
    pic.width = 32;
    pic.height = 32;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    WebPMemoryWriter writer;
    WebPMemoryWriterInit(&writer);
    pic.writer = WebPMemoryWrite;
    pic.custom_ptr = &writer;
    EXPECT_FALSE(WebPEncode(&config, &pic));
    EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_INVALID_CONFIGURATION);
    WebPMemoryWriterClear(&writer);
    WebPPictureFree(&pic);
  }
}

#if !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

TEST(Enc, PlaneDistortionRejectsOverflowingStride) {
  std::vector<uint8_t> buf(16, 42);
  float distortion = 0.f;
  float result = 0.f;
  EXPECT_EQ(WebPPlaneDistortion(buf.data(), static_cast<size_t>(-1), buf.data(),
                                4, 1, 2, 1, 0, &distortion, &result),
            0);
  EXPECT_EQ(WebPPlaneDistortion(buf.data(), 4, buf.data(),
                                static_cast<size_t>(PTRDIFF_MAX) + 1, 1, 2, 1,
                                0, &distortion, &result),
            0);
  EXPECT_EQ(
      WebPPlaneDistortion(buf.data(), static_cast<size_t>(PTRDIFF_MAX),
                          buf.data(), 4, 1, 2, 1, 2, &distortion, &result),
      0);
  EXPECT_EQ(WebPPlaneDistortion(buf.data(), 4, buf.data(), 4, 4, 4, 1, 0,
                                &distortion, &result),
            1);
}

#endif  // !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

TEST(Enc, PictureHasTransparencyRejectsInvalidGeometry) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 0);

  std::vector<uint32_t> buf(8, 0x80ffffffu);
  pic.use_argb = 1;
  pic.width = 4;
  pic.height = 2;
  pic.argb = buf.data();
  pic.argb_stride = 1 << 30;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 0);
  pic.argb_stride = 2;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 0);
  pic.argb_stride = 4;
  EXPECT_EQ(WebPPictureHasTransparency(&pic), 1);
}

// WebPPictureImportRGBA() documents no alignment requirement for 'rgba' or
// 'rgba_stride', so the input must not be read through a uint32_t*.
TEST(Enc, ImportRGBAUnalignedInput) {
  constexpr int kWidth = 37;  // More than 16 pixels, to also hit SIMD loops.
  constexpr int kHeight = 4;
  for (int offset = 0; offset < 4; ++offset) {
    for (int pad = 0; pad < 4; ++pad) {
      const int stride = 4 * kWidth + pad;
      // Exactly-sized buffer, so that out-of-bounds reads are detected.
      std::vector<uint8_t> buf(offset + stride * (kHeight - 1) + 4 * kWidth);
      for (size_t i = 0; i < buf.size(); ++i) {
        buf[i] = static_cast<uint8_t>(i * 37 + 11);
      }
      const uint8_t* const rgba = buf.data() + offset;
      WebPPicture pic;
      ASSERT_TRUE(WebPPictureInit(&pic));
      pic.use_argb = 1;
      pic.width = kWidth;
      pic.height = kHeight;
      // On failure pic.argb is left null: free the picture and skip the
      // pixel comparison below.
      const bool imported = WebPPictureImportRGBA(&pic, rgba, stride);
      EXPECT_TRUE(imported);
      if (!imported) {
        WebPPictureFree(&pic);
        continue;
      }
      for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
          const uint8_t* const p = rgba + y * stride + 4 * x;
          const uint32_t expected = (uint32_t{p[3]} << 24) |
                                    (uint32_t{p[0]} << 16) |
                                    (uint32_t{p[1]} << 8) | uint32_t{p[2]};
          EXPECT_EQ(pic.argb[y * pic.argb_stride + x], expected)
              << "offset=" << offset << " pad=" << pad << " x=" << x
              << " y=" << y;
        }
      }
      WebPPictureFree(&pic);
    }
  }
}

TEST(EncIndexDec, Buganizer498966814) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.use_argb = 0;
  pic.width = kImgPeakWidth;
  pic.height = kImgPeakHeight;
  ASSERT_TRUE(WebPPictureImportRGBA(&pic, kImgPeakData, kImgPeakWidth * 4));

  const int cropped_width = pic.width / 2;
  const int cropped_height = pic.height / 1;
  const int cropped_left = (pic.width - cropped_width) / 6;
  const int cropped_top = (pic.height - cropped_height) / 3;
  ASSERT_TRUE(WebPPictureCrop(&pic, cropped_left, cropped_top, cropped_width,
                              cropped_height));

  WebPConfig config = {1,  78.f, 6,  static_cast<WebPImageHint>(3),
                       0,  0.f,  3,  93,
                       34, 3,    0,  1,
                       0,  0,    79, 3,
                       1,  0,    0,  30,
                       1,  0,    1,  80,
                       0,  0,    1,  0,
                       100};
  const VP8CPUInfo saved_cpu_info = VP8GetCPUInfo;
  VP8GetCPUInfo = kCPUInfos[1];
  WebPMemoryWriter memory_writer;
  WebPMemoryWriterInit(&memory_writer);
  pic.writer = WebPMemoryWrite;
  pic.custom_ptr = &memory_writer;
  const int encode_ok = WebPEncode(&config, &pic);
  VP8GetCPUInfo = saved_cpu_info;
  WebPPictureFree(&pic);
  if (!encode_ok) WebPMemoryWriterClear(&memory_writer);
  ASSERT_TRUE(encode_ok);

  WebPDecoderConfig dec_config;
  ASSERT_TRUE(WebPInitDecoderConfig(&dec_config));
  dec_config.output.colorspace = static_cast<WEBP_CSP_MODE>(9);
  dec_config.options = {
      1044690037, -814076429, 0,          503925603,  -129135778,
      1416295626, 0,          488395839,  524288,     1,
      1573917569, 487414467,  1639447831, 1696032481, {0, 0, 0, 0, 0}};
  const VP8StatusCode status =
      WebPDecode(memory_writer.mem, memory_writer.size, &dec_config);
  EXPECT_TRUE(status == VP8_STATUS_OK || status == VP8_STATUS_OUT_OF_MEMORY ||
              status == VP8_STATUS_USER_ABORT ||
              status == VP8_STATUS_INVALID_PARAM)
      << "status=" << status;
  WebPFreeDecBuffer(&dec_config.output);
  WebPMemoryWriterClear(&memory_writer);
}

TEST(Enc, MemoryWriterOverflowAndNullGuards) {
  WebPMemoryWriterInit(nullptr);

  const uint8_t buf[16] = {1, 2, 3, 4};
  EXPECT_EQ(WebPMemoryWrite(buf, sizeof(buf), nullptr), 0);

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  WebPMemoryWriter writer;
  WebPMemoryWriterInit(&writer);
  pic.custom_ptr = &writer;

  EXPECT_EQ(WebPMemoryWrite(nullptr, 1, &pic), 0);
  EXPECT_EQ(WebPMemoryWrite(nullptr, 0, &pic), 1);
  ASSERT_EQ(WebPMemoryWrite(buf, sizeof(buf), &pic), 1);
  EXPECT_EQ(writer.size, sizeof(buf));

  // 64-bit / size_t wraparound: w->size + data_size wraps below w->max_size.
  const size_t wrap_size = std::numeric_limits<size_t>::max() - 8;
  EXPECT_EQ(WebPMemoryWrite(buf, wrap_size, &pic), 0);
  EXPECT_EQ(writer.size, sizeof(buf));

  // Exact SIZE_MAX - size + 1 wraparound.
  EXPECT_EQ(
      WebPMemoryWrite(buf, std::numeric_limits<size_t>::max() - writer.size + 1,
                      &pic),
      0);
  EXPECT_EQ(writer.size, sizeof(buf));

  // Exercise w->size > w->max_size independently while writer.mem is non-null.
  const size_t saved_size = writer.size;
  writer.size = writer.max_size + 1;
  EXPECT_EQ(WebPMemoryWrite(buf, 1, &pic), 0);
  writer.size = saved_size;

  WebPMemoryWriterClear(&writer);

  // Exercise w->mem == nullptr with non-zero max_size independently.
  writer.mem = nullptr;
  writer.size = 0;
  writer.max_size = 64;
  EXPECT_EQ(WebPMemoryWrite(buf, 1, &pic), 0);
}

TEST(Enc, EncodeWithNullWriterHonorsHeaderContract) {
  for (int lossless : {0, 1}) {
    WebPConfig cfg;
    ASSERT_TRUE(WebPConfigInit(&cfg));
    cfg.lossless = lossless;

    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.use_argb = 1;
    pic.width = 8;
    pic.height = 8;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    std::memset(pic.argb, 0x80,
                static_cast<size_t>(pic.argb_stride) * pic.height * 4);

    // encode.h documents: WebPWriterFunction writer; // can be NULL
    pic.writer = nullptr;
    EXPECT_TRUE(WebPEncode(&cfg, &pic));
    EXPECT_EQ(pic.writer, nullptr);
    EXPECT_EQ(pic.error_code, VP8_ENC_OK);

    WebPPictureFree(&pic);
  }
}

#if !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))
TEST(Enc, PlaneDistortionLargeWidthNoOverflowOrAssert) {
  // 33026 overflows signed int32_t in AccumulateSSE_SSE2 (33026 * 255^2 >
  // INT32_MAX); 65536 triggers assert(len <= 65535) in AccumulateSSE_C and
  // wraps uint32_t.
  for (int w : {1, 16, 33025, 33026, 65535, 65536, 70000, 131072}) {
    std::vector<uint8_t> zeros(static_cast<size_t>(w), 0);
    std::vector<uint8_t> ones(static_cast<size_t>(w), 255);
    float dist = -1.f;
    float res = -1.f;
    ASSERT_TRUE(WebPPlaneDistortion(zeros.data(), w, ones.data(), w, w,
                                    /*height=*/1, /*x_step=*/1, /*type=*/0,
                                    &dist, &res));
    const double expected_sse = static_cast<double>(w) * 255.0 * 255.0;
    EXPECT_NEAR(dist, static_cast<float>(expected_sse),
                static_cast<float>(expected_sse * 1e-5));
    EXPECT_NEAR(res, 0.0f, 1e-3f);
  }
}
#endif  // !(defined(WEBP_DISABLE_STATS) || defined(WEBP_REDUCE_SIZE))

TEST(Enc, ImportRejectsInvalidStridesAndBoundsUnderflow) {
  std::vector<uint8_t> rgba(4 * 4 * 4, 0xff);
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = 4;
  pic.height = 4;
  pic.use_argb = 1;

  // INT_MIN stride and undersized stride must fail cleanly.
  EXPECT_FALSE(WebPPictureImportRGBA(&pic, rgba.data(),
                                     std::numeric_limits<int>::min()));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_BAD_DIMENSION);

  EXPECT_FALSE(WebPPictureImportRGBA(&pic, rgba.data(), 12));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_BAD_DIMENSION);

  // Huge negative stride within WEBP_MAX_DIMENSION that underflows address
  // space (64-bit) or exceeds WEBP_PTRDIFF_MAX (32-bit) must be rejected by
  // CheckPlaneBounds() past WebPValidatePicture().
  const uint8_t* const synth_ptr =
      reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(0x100000));
  pic.width = 2;
  pic.height = WEBP_MAX_DIMENSION;
  EXPECT_FALSE(
      WebPPictureImportRGBA(&pic, synth_ptr, -std::numeric_limits<int>::max()));
  EXPECT_EQ(pic.error_code, VP8_ENC_ERROR_BAD_DIMENSION);

  // Valid flipped (negative) stride must still succeed.
  pic.width = 4;
  pic.height = 4;
  const uint8_t* const last_row = rgba.data() + 3 * 16;
  EXPECT_TRUE(WebPPictureImportRGBA(&pic, last_row, -16));
  WebPPictureFree(&pic);
}
