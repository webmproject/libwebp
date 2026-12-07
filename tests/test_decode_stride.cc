// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include <cstddef>
#ifdef __linux__
#include <sys/mman.h>
#endif

#include <climits>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "tests/file_utils.h"

using testing::ReadTestFileToStringOrDie;

namespace {

constexpr char kLossyAlphaFile[] = "lossy_alpha1.webp";
constexpr char kLosslessAlphaFile[] = "lossless_vec_1_0.webp";

using DecodeIntoFn = uint8_t* (*)(const uint8_t*, size_t, uint8_t*, size_t,
                                  int);

void TestNegativeStrideRGB(DecodeIntoFn decode_into,
                           const std::string& filename, int bytes_per_pixel) {
  std::string webp;
  ReadTestFileToStringOrDie(filename, &webp);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
  const int data_size = webp.size();

  int w, h;
  ASSERT_TRUE(WebPGetInfo(data, data_size, &w, &h));

  const int stride = w * bytes_per_pixel;
  const size_t buffer_size = stride * h;
  std::vector<uint8_t> buffer_pos(buffer_size);
  std::vector<uint8_t> buffer_neg(buffer_size);

  // Decode with positive stride.
  const uint8_t* const res_pos =
      decode_into(data, data_size, buffer_pos.data(), buffer_size, stride);
  ASSERT_NE(res_pos, nullptr);

  // Decode with negative stride.
  uint8_t* const output_ptr = buffer_neg.data() + (h - 1) * stride;
  const uint8_t* const res_neg =
      decode_into(data, data_size, output_ptr, buffer_size, -stride);
  ASSERT_NE(res_neg, nullptr);

  // Compare.
  for (int y = 0; y < h; ++y) {
    const uint8_t* const row_pos = buffer_pos.data() + y * stride;
    const uint8_t* const row_neg = buffer_neg.data() + (h - 1 - y) * stride;
    EXPECT_EQ(memcmp(row_pos, row_neg, stride), 0)
        << "Row mismatch at y = " << y;
  }
}

void TestNegativeStrideYUV(const std::string& filename) {
  std::string webp;
  ReadTestFileToStringOrDie(filename, &webp);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
  const int data_size = webp.size();

  int w, h;
  ASSERT_TRUE(WebPGetInfo(data, data_size, &w, &h));

  const int uv_w = (w + 1) / 2;
  const int uv_h = (h + 1) / 2;

  const int y_stride = w;
  const int uv_stride = uv_w;

  const size_t y_size = y_stride * h;
  const size_t uv_size = uv_stride * uv_h;

  std::vector<uint8_t> y_pos(y_size), u_pos(uv_size), v_pos(uv_size);
  std::vector<uint8_t> y_neg(y_size), u_neg(uv_size), v_neg(uv_size);

  // Decode with positive stride.
  const uint8_t* const res_pos = WebPDecodeYUVInto(
      data, data_size, y_pos.data(), y_size, y_stride, u_pos.data(), uv_size,
      uv_stride, v_pos.data(), uv_size, uv_stride);
  ASSERT_NE(res_pos, nullptr);

  // Decode with negative stride.
  uint8_t* const y_ptr = y_neg.data() + (h - 1) * y_stride;
  uint8_t* const u_ptr = u_neg.data() + (uv_h - 1) * uv_stride;
  uint8_t* const v_ptr = v_neg.data() + (uv_h - 1) * uv_stride;

  const uint8_t* const res_neg =
      WebPDecodeYUVInto(data, data_size, y_ptr, y_size, -y_stride, u_ptr,
                        uv_size, -uv_stride, v_ptr, uv_size, -uv_stride);
  ASSERT_NE(res_neg, nullptr);

  // Compare Y plane.
  for (int y = 0; y < h; ++y) {
    const uint8_t* const row_pos = y_pos.data() + y * y_stride;
    const uint8_t* const row_neg = y_neg.data() + (h - 1 - y) * y_stride;
    EXPECT_EQ(memcmp(row_pos, row_neg, y_stride), 0)
        << "Y plane row mismatch at y = " << y;
  }

  // Compare U and V planes.
  for (int y = 0; y < uv_h; ++y) {
    const uint8_t* const u_row_pos = u_pos.data() + y * uv_stride;
    const uint8_t* const u_row_neg = u_neg.data() + (uv_h - 1 - y) * uv_stride;
    EXPECT_EQ(memcmp(u_row_pos, u_row_neg, uv_stride), 0)
        << "U plane row mismatch at y = " << y;

    const uint8_t* const v_row_pos = v_pos.data() + y * uv_stride;
    const uint8_t* const v_row_neg = v_neg.data() + (uv_h - 1 - y) * uv_stride;
    EXPECT_EQ(memcmp(v_row_pos, v_row_neg, uv_stride), 0)
        << "V plane row mismatch at y = " << y;
  }
}

struct NegativeStrideRGBParam {
  const char* name;
  DecodeIntoFn decode_into;
  int bytes_per_pixel;
};

class WebPDecodeStrideRGBTest
    : public ::testing::TestWithParam<NegativeStrideRGBParam> {};

TEST_P(WebPDecodeStrideRGBTest, Flip) {
  const NegativeStrideRGBParam& p = GetParam();
  TestNegativeStrideRGB(p.decode_into, kLossyAlphaFile, p.bytes_per_pixel);
  TestNegativeStrideRGB(p.decode_into, kLosslessAlphaFile, p.bytes_per_pixel);
}

INSTANTIATE_TEST_SUITE_P(
    WebPDecodeStride, WebPDecodeStrideRGBTest,
    ::testing::Values(NegativeStrideRGBParam{"RGB", WebPDecodeRGBInto, 3},
                      NegativeStrideRGBParam{"RGBA", WebPDecodeRGBAInto, 4},
                      NegativeStrideRGBParam{"ARGB", WebPDecodeARGBInto, 4},
                      NegativeStrideRGBParam{"BGRA", WebPDecodeBGRAInto, 4},
                      NegativeStrideRGBParam{"BGR", WebPDecodeBGRInto, 3}),
    [](const ::testing::TestParamInfo<NegativeStrideRGBParam>& info) {
      return info.param.name;
    });

// YUV
TEST(WebPDecodeStride, FlipLossyYUV) { TestNegativeStrideYUV(kLossyAlphaFile); }
TEST(WebPDecodeStride, FlipLosslessYUV) {
  TestNegativeStrideYUV(kLosslessAlphaFile);
}

void TestAsymmetricStridesYUVA(const std::string& filename) {
  std::string webp;
  ReadTestFileToStringOrDie(filename, &webp);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  int src_w, src_h;
  ASSERT_TRUE(WebPGetInfo(data, data_size, &src_w, &src_h));

  // Test WebPDecodeYUVInto with u_stride != v_stride (positive and negative).
  {
    const int uv_w = (src_w + 1) / 2;
    const int uv_h = (src_h + 1) / 2;
    const int y_stride = src_w + 3;
    const int u_stride = uv_w + 5;
    const int v_stride = uv_w + 19;
    const size_t y_size = y_stride * src_h;
    const size_t u_size = u_stride * uv_h;
    const size_t v_size = v_stride * uv_h;

    std::vector<uint8_t> y_ref(src_w * src_h), u_ref(uv_w * uv_h),
        v_ref(uv_w * uv_h);
    ASSERT_NE(WebPDecodeYUVInto(data, data_size, y_ref.data(), y_ref.size(),
                                src_w, u_ref.data(), u_ref.size(), uv_w,
                                v_ref.data(), v_ref.size(), uv_w),
              nullptr);

    std::vector<uint8_t> y_pos(y_size, 0xa5), u_pos(u_size, 0xa5),
        v_pos(v_size, 0xa5);
    ASSERT_NE(WebPDecodeYUVInto(data, data_size, y_pos.data(), y_size, y_stride,
                                u_pos.data(), u_size, u_stride, v_pos.data(),
                                v_size, v_stride),
              nullptr);

    std::vector<uint8_t> y_neg(y_size, 0xa5), u_neg(u_size, 0xa5),
        v_neg(v_size, 0xa5);
    ASSERT_NE(
        WebPDecodeYUVInto(
            data, data_size, y_neg.data() + (src_h - 1) * y_stride, y_size,
            -y_stride, u_neg.data() + (uv_h - 1) * u_stride, u_size, -u_stride,
            v_neg.data() + (uv_h - 1) * v_stride, v_size, -v_stride),
        nullptr);

    for (int y = 0; y < src_h; ++y) {
      EXPECT_EQ(
          memcmp(y_ref.data() + y * src_w, y_pos.data() + y * y_stride, src_w),
          0)
          << "Y pos mismatch at y=" << y;
      EXPECT_EQ(memcmp(y_ref.data() + y * src_w,
                       y_neg.data() + (src_h - 1 - y) * y_stride, src_w),
                0)
          << "Y neg mismatch at y=" << y;
    }
    for (int y = 0; y < uv_h; ++y) {
      EXPECT_EQ(
          memcmp(u_ref.data() + y * uv_w, u_pos.data() + y * u_stride, uv_w), 0)
          << "U pos mismatch at y=" << y;
      EXPECT_EQ(memcmp(u_ref.data() + y * uv_w,
                       u_neg.data() + (uv_h - 1 - y) * u_stride, uv_w),
                0)
          << "U neg mismatch at y=" << y;
      EXPECT_EQ(
          memcmp(v_ref.data() + y * uv_w, v_pos.data() + y * v_stride, uv_w), 0)
          << "V pos mismatch at y=" << y;
      EXPECT_EQ(memcmp(v_ref.data() + y * uv_w,
                       v_neg.data() + (uv_h - 1 - y) * v_stride, uv_w),
                0)
          << "V neg mismatch at y=" << y;
    }
  }

  // Test WebPDecode and WebPIDecode with MODE_YUV and MODE_YUVA, even and odd
  // dimensions (via cropping), with and without flip, where u_stride !=
  // v_stride and y_stride != a_stride.
  for (WEBP_CSP_MODE mode : {MODE_YUV, MODE_YUVA}) {
    for (int odd_crop : {0, 1}) {
      const int w = odd_crop ? (src_w - 1) : src_w;
      const int h = odd_crop ? (src_h - 1) : src_h;
      const int uv_w = (w + 1) / 2;
      const int uv_h = (h + 1) / 2;

      WebPDecoderConfig ref_config;
      ASSERT_TRUE(WebPInitDecoderConfig(&ref_config));
      ref_config.output.colorspace = mode;
      if (odd_crop) {
        ref_config.options.use_cropping = 1;
        ref_config.options.crop_left = 0;
        ref_config.options.crop_top = 0;
        ref_config.options.crop_width = w;
        ref_config.options.crop_height = h;
      }
      ASSERT_EQ(WebPDecode(data, data_size, &ref_config), VP8_STATUS_OK);

      for (int flip : {0, 1}) {
        for (int incremental : {0, 1}) {
          const int y_stride = w + 7;
          const int u_stride = uv_w + 5;
          const int v_stride = uv_w + 23;
          const int a_stride = w + 13;
          std::vector<uint8_t> y_buf(y_stride * h, 0x5a);
          std::vector<uint8_t> u_buf(u_stride * uv_h, 0x5a);
          std::vector<uint8_t> v_buf(v_stride * uv_h, 0x5a);
          std::vector<uint8_t> a_buf(a_stride * h, 0x5a);

          WebPDecoderConfig config;
          ASSERT_TRUE(WebPInitDecoderConfig(&config));
          config.options = ref_config.options;
          config.options.flip = flip;
          config.output.colorspace = mode;
          config.output.is_external_memory = 1;
          config.output.u.YUVA.y = y_buf.data();
          config.output.u.YUVA.y_stride = y_stride;
          config.output.u.YUVA.y_size = y_buf.size();
          config.output.u.YUVA.u = u_buf.data();
          config.output.u.YUVA.u_stride = u_stride;
          config.output.u.YUVA.u_size = u_buf.size();
          config.output.u.YUVA.v = v_buf.data();
          config.output.u.YUVA.v_stride = v_stride;
          config.output.u.YUVA.v_size = v_buf.size();
          if (mode == MODE_YUVA) {
            config.output.u.YUVA.a = a_buf.data();
            config.output.u.YUVA.a_stride = a_stride;
            config.output.u.YUVA.a_size = a_buf.size();
          }

          if (incremental) {
            WebPIDecoder* const idec = WebPIDecode(nullptr, 0, &config);
            ASSERT_NE(idec, nullptr);
            ASSERT_EQ(WebPIUpdate(idec, data, data_size), VP8_STATUS_OK);
            WebPIDelete(idec);
          } else {
            ASSERT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
          }

          for (int y = 0; y < h; ++y) {
            const int dst_y = flip ? (h - 1 - y) : y;
            EXPECT_EQ(memcmp(ref_config.output.u.YUVA.y +
                                 y * ref_config.output.u.YUVA.y_stride,
                             y_buf.data() + dst_y * y_stride, w),
                      0)
                << "Y mismatch at y=" << y << " flip=" << flip
                << " odd=" << odd_crop << " inc=" << incremental;
            if (mode == MODE_YUVA) {
              EXPECT_EQ(memcmp(ref_config.output.u.YUVA.a +
                                   y * ref_config.output.u.YUVA.a_stride,
                               a_buf.data() + dst_y * a_stride, w),
                        0)
                  << "A mismatch at y=" << y << " flip=" << flip
                  << " odd=" << odd_crop << " inc=" << incremental;
            }
          }
          for (int y = 0; y < uv_h; ++y) {
            const int dst_y = flip ? (uv_h - 1 - y) : y;
            EXPECT_EQ(memcmp(ref_config.output.u.YUVA.u +
                                 y * ref_config.output.u.YUVA.u_stride,
                             u_buf.data() + dst_y * u_stride, uv_w),
                      0)
                << "U mismatch at y=" << y << " flip=" << flip
                << " odd=" << odd_crop << " inc=" << incremental;
            EXPECT_EQ(memcmp(ref_config.output.u.YUVA.v +
                                 y * ref_config.output.u.YUVA.v_stride,
                             v_buf.data() + dst_y * v_stride, uv_w),
                      0)
                << "V mismatch at y=" << y << " flip=" << flip
                << " odd=" << odd_crop << " inc=" << incremental;
          }
          WebPFreeDecBuffer(&config.output);
        }
      }
      WebPFreeDecBuffer(&ref_config.output);
    }
  }
}

TEST(WebPDecodeStride, AsymmetricStridesLossyYUVA) {
  TestAsymmetricStridesYUVA(kLossyAlphaFile);
}

TEST(WebPDecodeStride, AsymmetricStridesLosslessYUVA) {
  TestAsymmetricStridesYUVA(kLosslessAlphaFile);
}

TEST(WebPDecodeStride, ModeYUVIgnoresAlphaPointer) {
  for (const char* filename : {kLossyAlphaFile, kLosslessAlphaFile}) {
    std::string webp;
    ReadTestFileToStringOrDie(filename, &webp);
    const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
    const size_t data_size = webp.size();

    int w, h;
    ASSERT_TRUE(WebPGetInfo(data, data_size, &w, &h));

    for (int flip : {0, 1}) {
      for (int scale : {0, 1}) {
        const int dst_w = scale ? (w / 2) : w;
        const int dst_h = scale ? (h / 2) : h;
        const int dst_uv_w = (dst_w + 1) / 2;
        const int dst_uv_h = (dst_h + 1) / 2;

        std::vector<uint8_t> y_buf(dst_w * dst_h, 0);
        std::vector<uint8_t> u_buf(dst_uv_w * dst_uv_h, 0);
        std::vector<uint8_t> v_buf(dst_uv_w * dst_uv_h, 0);
        uint8_t dummy_alpha = 0xcd;

        WebPDecoderConfig config;
        ASSERT_TRUE(WebPInitDecoderConfig(&config));
        config.options.flip = flip;
        if (scale) {
          config.options.use_scaling = 1;
          config.options.scaled_width = dst_w;
          config.options.scaled_height = dst_h;
        }
        config.output.colorspace = MODE_YUV;
        config.output.is_external_memory = 1;
        config.output.u.YUVA.y = y_buf.data();
        config.output.u.YUVA.y_stride = dst_w;
        config.output.u.YUVA.y_size = y_buf.size();
        config.output.u.YUVA.u = u_buf.data();
        config.output.u.YUVA.u_stride = dst_uv_w;
        config.output.u.YUVA.u_size = u_buf.size();
        config.output.u.YUVA.v = v_buf.data();
        config.output.u.YUVA.v_stride = dst_uv_w;
        config.output.u.YUVA.v_size = v_buf.size();
        // Set non-NULL alpha pointer with 0 stride/size in MODE_YUV (not YUVA).
        config.output.u.YUVA.a = &dummy_alpha;
        config.output.u.YUVA.a_stride = 0;
        config.output.u.YUVA.a_size = 0;

        ASSERT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
        EXPECT_EQ(dummy_alpha, 0xcd);
        EXPECT_EQ(config.output.u.YUVA.a, &dummy_alpha);
        EXPECT_EQ(config.output.u.YUVA.a_stride, 0);
        WebPFreeDecBuffer(&config.output);
      }
    }
  }
}

TEST(WebPDecodeStride, CheckDecBufferOverflowAndValidateCropScale) {
  std::string webp;
  ReadTestFileToStringOrDie(kLossyAlphaFile, &webp);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();
  uint8_t dummy[16] = {0};

  // External RGBA buffer with scaled_width = 1 << 29 (where width * 4 overflows
  // 32-bit signed int to INT_MIN) and small stride must be rejected.
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.options.use_scaling = 1;
    config.options.scaled_width = 1 << 29;
    config.options.scaled_height = 1;
    config.output.colorspace = MODE_RGBA;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = dummy;
    config.output.u.RGBA.stride = 4;
    config.output.u.RGBA.size = (1ULL << 31) + 4;
    EXPECT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_INVALID_PARAM);
  }

  // INT_MIN stride in RGBA or YUVA external buffer must be rejected without
  // signed abs(INT_MIN) overflow.
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.output.colorspace = MODE_RGBA;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = dummy;
    config.output.u.RGBA.stride = INT_MIN;
    config.output.u.RGBA.size = sizeof(dummy);
    EXPECT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_INVALID_PARAM);
  }
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.output.colorspace = MODE_YUVA;
    config.output.is_external_memory = 1;
    config.output.u.YUVA.y = dummy;
    config.output.u.YUVA.u = dummy;
    config.output.u.YUVA.v = dummy;
    config.output.u.YUVA.a = dummy;
    config.output.u.YUVA.y_stride = INT_MIN;
    config.output.u.YUVA.u_stride = INT_MIN;
    config.output.u.YUVA.v_stride = INT_MIN;
    config.output.u.YUVA.a_stride = INT_MIN;
    config.output.u.YUVA.y_size = sizeof(dummy);
    config.output.u.YUVA.u_size = sizeof(dummy);
    config.output.u.YUVA.v_size = sizeof(dummy);
    config.output.u.YUVA.a_size = sizeof(dummy);
    EXPECT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_INVALID_PARAM);
  }

  // Proportional scaling combined with cropping in WebPValidateDecoderConfig
  // must use the cropped dimensions (crop_width, crop_height) rather than the
  // uncropped input dimensions.
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.input.width = 10;
    config.input.height = 100;
    config.options.use_cropping = 1;
    config.options.crop_left = 0;
    config.options.crop_top = 0;
    config.options.crop_width = 10;
    config.options.crop_height = 1;
    config.options.use_scaling = 1;
    config.options.scaled_width = 0;
    config.options.scaled_height = 200000000;
    // Cropped aspect ratio is 10:1, so scaled_width = 2,000,000,000 > INT_MAX/2
    // (invalid), whereas uncropped 10:100 would give 20,000,000 <= INT_MAX/2.
    EXPECT_FALSE(WebPValidateDecoderConfig(&config));
  }
}

#if defined(__linux__) && defined(__LP64__)
TEST(WebPDecodeStride, EmitFancyRGBLargeStride) {
  std::string webp;
  ReadTestFileToStringOrDie(kLossyAlphaFile, &webp);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();

  const int kCropW = 8;
  const int kCropH = 4;
  // Stride > INT_MAX / 2 so that 2 * stride overflows 32-bit signed int in
  // EmitFancyRGB unless cast to ptrdiff_t.
  const int kLargeStride = (1 << 30) + 64;
  const size_t kMapSize =
      static_cast<size_t>(kCropH - 1) * kLargeStride + kCropW * 4;
  // Use mmap with MAP_NORESERVE to allocate ~3.2 GB of sparse virtual address
  // space without committing physical RAM or swap upfront. The decoder only
  // touches kCropH rows (kCropW * 4 = 32 bytes each), so the kernel commits
  // only a few physical pages on demand (~16 KB total).
  void* const map = mmap(nullptr, kMapSize, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (map == MAP_FAILED) return;

  // Decode reference with normal stride.
  std::vector<uint8_t> ref(kCropW * 4 * kCropH, 0);
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.options.use_cropping = 1;
    config.options.crop_left = 0;
    config.options.crop_top = 0;
    config.options.crop_width = kCropW;
    config.options.crop_height = kCropH;
    config.options.no_fancy_upsampling = 0;
    config.output.colorspace = MODE_RGBA;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = ref.data();
    config.output.u.RGBA.stride = kCropW * 4;
    config.output.u.RGBA.size = ref.size();
    ASSERT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
  }

  // Decode into sparse mmap with stride > INT_MAX / 2.
  {
    WebPDecoderConfig config;
    ASSERT_TRUE(WebPInitDecoderConfig(&config));
    config.options.use_cropping = 1;
    config.options.crop_left = 0;
    config.options.crop_top = 0;
    config.options.crop_width = kCropW;
    config.options.crop_height = kCropH;
    config.options.no_fancy_upsampling = 0;
    config.output.colorspace = MODE_RGBA;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = static_cast<uint8_t*>(map);
    config.output.u.RGBA.stride = kLargeStride;
    config.output.u.RGBA.size = kMapSize;
    ASSERT_EQ(WebPDecode(data, data_size, &config), VP8_STATUS_OK);
  }

  for (int y = 0; y < kCropH; ++y) {
    const uint8_t* const row = static_cast<const uint8_t*>(map) +
                               static_cast<ptrdiff_t>(y) * kLargeStride;
    EXPECT_EQ(memcmp(row, ref.data() + y * kCropW * 4, kCropW * 4), 0)
        << "y=" << y;
  }

  munmap(map, kMapSize);
}
#endif  // defined(__linux__) && defined(__LP64__)

}  // namespace
