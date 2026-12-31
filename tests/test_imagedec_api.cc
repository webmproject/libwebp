// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for imageio/dec API.

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>  // NOLINT(build/c++17)
#include <limits>
#include <string>
#include <vector>

#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "imageio/image_dec.h"
#include "imageio/image_enc.h"
#include "imageio/imageio_util.h"
#include "imageio/metadata.h"
#include "imageio/pnmdec.h"
#include "imageio/wicdec.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"

namespace {

#ifndef __has_attribute
#define __has_attribute(x) 0
#endif

#if defined(__clang__) && __has_attribute(no_sanitize)
// The invalid load is intentional to test the behavior of WebPGetImageReader().
#define WEBP_NO_INVALID_ENUM_LOAD_CHECK __attribute__((no_sanitize("enum")))
#else
#define WEBP_NO_INVALID_ENUM_LOAD_CHECK
#endif

// Valid 16x16 baseline RGB JPEG image.
constexpr uint8_t kMinimalJpeg[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01,
    0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0xff, 0xdb, 0x00, 0x43,
    0x00, 0x08, 0x06, 0x06, 0x07, 0x06, 0x05, 0x08, 0x07, 0x07, 0x07, 0x09,
    0x09, 0x08, 0x0a, 0x0c, 0x14, 0x0d, 0x0c, 0x0b, 0x0b, 0x0c, 0x19, 0x12,
    0x13, 0x0f, 0x14, 0x1d, 0x1a, 0x1f, 0x1e, 0x1d, 0x1a, 0x1c, 0x1c, 0x20,
    0x24, 0x2e, 0x27, 0x20, 0x22, 0x2c, 0x23, 0x1c, 0x1c, 0x28, 0x37, 0x29,
    0x2c, 0x30, 0x31, 0x34, 0x34, 0x34, 0x1f, 0x27, 0x39, 0x3d, 0x38, 0x32,
    0x3c, 0x2e, 0x33, 0x34, 0x32, 0xff, 0xdb, 0x00, 0x43, 0x01, 0x09, 0x09,
    0x09, 0x0c, 0x0b, 0x0c, 0x18, 0x0d, 0x0d, 0x18, 0x32, 0x21, 0x1c, 0x21,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32,
    0x32, 0x32, 0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x10, 0x00, 0x10, 0x03,
    0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xc4, 0x00,
    0x15, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x07, 0xff, 0xc4, 0x00, 0x18,
    0x10, 0x01, 0x00, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x22, 0x31, 0xa1, 0xff, 0xc4,
    0x00, 0x14, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xc4, 0x00, 0x18,
    0x11, 0x00, 0x03, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x05, 0x21, 0x31, 0xff, 0xda,
    0x00, 0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00,
    0x9b, 0x9c, 0x06, 0x52, 0x2e, 0x38, 0x0c, 0xa7, 0x22, 0x43, 0x80, 0xca,
    0x72, 0x2e, 0x38, 0x0c, 0xa4, 0x29, 0xa2, 0x0d, 0xee, 0x69, 0xff, 0xd9,
};

// Valid 2x2 uncompressed RGB little-endian TIFF image.
constexpr uint8_t kMinimalTiff[] = {
    0x49, 0x49, 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00,  // Header, IFD @ 8
    0x0a, 0x00,                                      // 10 IFD entries
    0x00, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x01, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x02, 0x01, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x86, 0x00, 0x00, 0x00,
    0x03, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x06, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x11, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x8c, 0x00, 0x00, 0x00,
    0x15, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x16, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x17, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00,
    0x1c, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,              // Next IFD = 0
    0x08, 0x00, 0x08, 0x00, 0x08, 0x00,  // BitsPerSample @ 0x86
    0xff, 0x00, 0x00, 0x00, 0xff, 0x00,  // 2x2 RGB pixels @ 0x8c
    0x00, 0x00, 0xff, 0xff, 0xff, 0xff,
};

bool IsFormatEnabled(const char* env_name) {
  const char* const val = std::getenv(env_name);
  return val == nullptr || std::string(val) != "0";
}

WEBP_NO_INVALID_ENUM_LOAD_CHECK void CheckReaderBehavior(
    WebPInputFileFormat format, absl::string_view label, const uint8_t* data,
    size_t data_size) {
  WebPImageReader reader = WebPGetImageReader(format);
  ASSERT_NE(reader, nullptr);

  for (int keep_alpha : {-1, 0, 1}) {
    WebPPicture picture;
    EXPECT_TRUE(WebPPictureInit(&picture));
    Metadata metadata;
    MetadataInit(&metadata);

    SCOPED_TRACE(absl::StrFormat("format: %d label: %s keep_alpha: %d",
                                 static_cast<int>(format), label, keep_alpha));

    EXPECT_FALSE(reader(nullptr, data_size, &picture, keep_alpha, &metadata));
    EXPECT_FALSE(reader(data, 0, &picture, keep_alpha, &metadata));
    EXPECT_FALSE(reader(data, data_size, nullptr, keep_alpha, &metadata));
    EXPECT_FALSE(reader(nullptr, 0, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(data, 0, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(nullptr, data_size, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(data, data_size, nullptr, keep_alpha, nullptr));
    EXPECT_FALSE(reader(nullptr, 0, nullptr, keep_alpha, &metadata));
    EXPECT_FALSE(reader(nullptr, 0, &picture, keep_alpha, nullptr));
    EXPECT_FALSE(reader(nullptr, 0, &picture, keep_alpha, &metadata));

    switch (format) {
      case WEBP_JPEG_FORMAT:
      case WEBP_PNG_FORMAT:
      case WEBP_TIFF_FORMAT:
      case WEBP_WEBP_FORMAT:
      case WEBP_PNM_FORMAT:
        EXPECT_TRUE(reader(data, data_size, &picture, keep_alpha, &metadata));
        EXPECT_TRUE(reader(data, data_size, &picture, keep_alpha, nullptr));
        break;
      default:
        EXPECT_FALSE(reader(data, data_size, &picture, keep_alpha, &metadata));
        EXPECT_FALSE(reader(data, data_size, &picture, keep_alpha, nullptr));
        break;
    }

    MetadataFree(&metadata);
    WebPPictureFree(&picture);
  }
}

WEBP_NO_INVALID_ENUM_LOAD_CHECK void TestAPI() {
  const bool have_jpeg = IsFormatEnabled("WEBP_HAVE_JPEG");
  const bool have_png = IsFormatEnabled("WEBP_HAVE_PNG");
  const bool have_tiff = IsFormatEnabled("WEBP_HAVE_TIFF");

  if (have_jpeg) {
    CheckReaderBehavior(WEBP_JPEG_FORMAT, "synthetic.jpg", kMinimalJpeg,
                        sizeof(kMinimalJpeg));
  }
  if (have_tiff) {
    CheckReaderBehavior(WEBP_TIFF_FORMAT, "synthetic.tiff", kMinimalTiff,
                        sizeof(kMinimalTiff));
  }

  const struct {
    WebPInputFileFormat format;
    const char* file;
  } test_cases[] = {
      {WEBP_PNG_FORMAT, "test_exif_xmp.png"},
      {WEBP_WEBP_FORMAT, "icc_xmp_ex.webp"},
      {WEBP_PNM_FORMAT, "peak.pam"},
      {WEBP_PNM_FORMAT, "grid.pam"},
      {WEBP_UNSUPPORTED_FORMAT, "icc_xmp_ex.webp"},
      {static_cast<WebPInputFileFormat>(-10), "icc_xmp_ex.webp"},
  };

  for (const auto& test_case : test_cases) {
    if (test_case.format == WEBP_PNG_FORMAT && !have_png) continue;
    const std::string filename = testing::GetTestDataPath(test_case.file);
    const uint8_t* data = nullptr;
    size_t data_size = 0;
    ASSERT_TRUE(ImgIoUtilReadFile(filename.c_str(), &data, &data_size));
    CheckReaderBehavior(test_case.format, test_case.file, data, data_size);
    WebPFree(const_cast<uint8_t*>(data));
  }
}

TEST(ImageDec, TestAPI) { TestAPI(); }

TEST(ImageDec, PNMCommentHandling) {
  WebPImageReader reader = WebPGetImageReader(WEBP_PNM_FORMAT);
  ASSERT_NE(reader, nullptr);

  // A valid 1x1 binary PGM with a comment longer than MAX_LINE_SIZE (1024).
  std::string long_comment =
      absl::StrCat("# ", std::string(1500, 'x'), " WIDTH 999\n");
  std::string pnm = absl::StrCat("P5\n", long_comment, "1 1\n255\n\x80");
  WebPPicture picture;
  ASSERT_TRUE(WebPPictureInit(&picture));
  EXPECT_TRUE(reader(reinterpret_cast<const uint8_t*>(pnm.data()), pnm.size(),
                     &picture, /*keep_alpha=*/1, /*metadata=*/nullptr));
  EXPECT_EQ(picture.width, 1);
  EXPECT_EQ(picture.height, 1);
  WebPPictureFree(&picture);

  // Truncated PNM ending inside a comment without newline must fail cleanly.
  std::string truncated_comment = "P7\nWIDTH 1\n# comment without newline";
  ASSERT_TRUE(WebPPictureInit(&picture));
  EXPECT_FALSE(
      reader(reinterpret_cast<const uint8_t*>(truncated_comment.data()),
             truncated_comment.size(), &picture, /*keep_alpha=*/1,
             /*metadata=*/nullptr));
  WebPPictureFree(&picture);
}

TEST(ImageDec, ReadImage) {
  std::string webp;
  testing::ReadTestFileToStringOrDie("icc_xmp_ex.webp", &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  const size_t data_size = webp.size();
  WebPPicture picture;
  EXPECT_FALSE(WebPReadImage(nullptr, data_size, &picture, /*keep_alpha=*/1,
                             /*use_argb=*/1, /*metadata=*/nullptr));
  EXPECT_FALSE(WebPReadImage(data, 0, &picture, /*keep_alpha=*/1,
                             /*use_argb=*/1, /*metadata=*/nullptr));
  EXPECT_FALSE(WebPReadImage(data, data_size, nullptr, /*keep_alpha=*/1,
                             /*use_argb=*/1, /*metadata=*/nullptr));
  const uint8_t invalid_data[16] = {0};
  EXPECT_FALSE(WebPReadImage(invalid_data, sizeof(invalid_data), &picture,
                             /*keep_alpha=*/1, /*use_argb=*/1,
                             /*metadata=*/nullptr));

  Metadata metadata;
  MetadataInit(&metadata);
  EXPECT_TRUE(WebPReadImage(data, data_size, &picture, /*keep_alpha=*/1,
                            /*use_argb=*/1, &metadata));
  EXPECT_EQ(picture.use_argb, 1);
  EXPECT_GT(picture.width, 0);
  EXPECT_GT(picture.height, 0);
  EXPECT_GT(metadata.iccp.size, 0u);
  MetadataFree(&metadata);
  WebPPictureFree(&picture);

  const bool have_png = IsFormatEnabled("WEBP_HAVE_PNG");
  for (const char* file :
       {"icc_xmp_ex.webp", "test_exif_xmp.png", "peak.pam"}) {
    if (std::string(file) == "test_exif_xmp.png" && !have_png) continue;
    std::string file_data;
    testing::ReadTestFileToStringOrDie(file, &file_data);
    for (int use_argb : {0, 1}) {
      SCOPED_TRACE(absl::StrFormat("file: %s use_argb: %d", file, use_argb));
      EXPECT_TRUE(WebPReadImage(
          reinterpret_cast<const uint8_t*>(file_data.data()), file_data.size(),
          &picture, /*keep_alpha=*/1, use_argb, /*metadata=*/nullptr));
      EXPECT_EQ(picture.use_argb, use_argb);
      EXPECT_GT(picture.width, 0);
      EXPECT_GT(picture.height, 0);
      WebPPictureFree(&picture);
    }
  }
}

class ScopedTempFile {
 public:
  explicit ScopedTempFile(const char* name)
      : path_((std::filesystem::path(::testing::TempDir()) / name).string()),
        file_(std::fopen(path_.c_str(), "wb+")) {}
  ~ScopedTempFile() {
    if (file_ != nullptr) std::fclose(file_);
    std::remove(path_.c_str());
  }
  FILE* get() const { return file_; }

 private:
  std::string path_;
  FILE* file_;
};

WebPDecBuffer MakeRGBBuffer(WEBP_CSP_MODE mode, int width, int height,
                            uint8_t* ptr, int stride, size_t size) {
  WebPDecBuffer buf;
  EXPECT_TRUE(WebPInitDecBuffer(&buf));
  buf.colorspace = mode;
  buf.width = width;
  buf.height = height;
  buf.is_external_memory = 1;
  buf.u.RGBA.rgba = ptr;
  buf.u.RGBA.stride = stride;
  buf.u.RGBA.size = size;
  return buf;
}

TEST(ImageDecApi, CheckSizeArgumentsOverflowRejectsWrapAndNegative) {
  // Previously, 4 * ((SIZE_MAX / 4) + 1) wrapped to 0 and returned 1.
  const size_t wrap_height = (std::numeric_limits<size_t>::max() / 4) + 1;
  EXPECT_FALSE(ImgIoUtilCheckSizeArgumentsOverflow(4, wrap_height));
  // Previously, (uint64_t)(int)-4 sign-extended to 0xfffffffffffffffc and
  // passed ((uint64_t)(int)stride == stride) returning 1.
  EXPECT_FALSE(ImgIoUtilCheckSizeArgumentsOverflow(
      static_cast<uint64_t>(static_cast<int>(-4)), 1));
  EXPECT_FALSE(ImgIoUtilCheckSizeArgumentsOverflow(
      static_cast<uint64_t>(INT_MAX) + 1, 1));
  EXPECT_TRUE(ImgIoUtilCheckSizeArgumentsOverflow(4096, 1024));
  EXPECT_TRUE(ImgIoUtilCheckSizeArgumentsOverflow(0, 1024));
}

TEST(ImageDecApi, CopyPlaneGuardsNullZeroAndFlippedStrides) {
  uint8_t src[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
  uint8_t dst[12];
  std::memset(dst, 0xee, sizeof(dst));

  ImgIoUtilCopyPlane(nullptr, 4, dst, 4, 4, 3);
  ImgIoUtilCopyPlane(src, 4, nullptr, 4, 4, 3);
  ImgIoUtilCopyPlane(src, 4, dst, 4, 0, 3);
  ImgIoUtilCopyPlane(src, 4, dst, 4, 4, 0);
  ImgIoUtilCopyPlane(src, 4, dst, 4, -4, 3);
  for (uint8_t b : dst) {
    EXPECT_EQ(b, 0xeeu);
  }

  // Negative strides on exact-sized buffers must not step before base.
  ImgIoUtilCopyPlane(src + 8, -4, dst + 8, -4, 4, 3);
  EXPECT_EQ(std::memcmp(src, dst, sizeof(src)), 0);
}

TEST(ImageDecApi, WritersRejectNullUnionConfusionAndWrongBpp) {
  ScopedTempFile tmp("imagedec_api_writers_reject.tmp");
  ASSERT_NE(tmp.get(), nullptr);

  uint8_t px[128];
  std::memset(px, 0x11, 32);
  std::memset(px + 32, 0xcc, 96);

  // NULL pixel pointer in WebPWritePNG previously crashed with SIGSEGV.
  WebPDecBuffer null_rgba = MakeRGBBuffer(MODE_RGBA, 4, 4, nullptr, 16, 64);
#if !defined(HAVE_WINCODEC_H)
  EXPECT_FALSE(WebPWritePNG(tmp.get(), &null_rgba));
#endif
  EXPECT_FALSE(WebPWritePPM(tmp.get(), &null_rgba));
  EXPECT_FALSE(WebPWritePAM(tmp.get(), &null_rgba));
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &null_rgba));
  EXPECT_FALSE(WebPWriteTIFF(tmp.get(), &null_rgba));

  // Union type confusion: YUV writers must reject RGB buffers and vice versa.
  WebPDecBuffer rgba_buf = MakeRGBBuffer(MODE_RGBA, 4, 4, px, 16, 64);
  EXPECT_FALSE(WebPWritePGM(tmp.get(), &rgba_buf));
  EXPECT_FALSE(WebPWriteYUV(tmp.get(), &rgba_buf));
  EXPECT_FALSE(WebPWriteAlphaPlane(tmp.get(), &rgba_buf));

  WebPDecBuffer yuv_buf;
  ASSERT_TRUE(WebPInitDecBuffer(&yuv_buf));
  yuv_buf.colorspace = MODE_YUV;
  yuv_buf.width = 4;
  yuv_buf.height = 4;
  yuv_buf.is_external_memory = 1;
  yuv_buf.u.YUVA.y = px;
  yuv_buf.u.YUVA.u = px + 16;
  yuv_buf.u.YUVA.v = px + 20;
  yuv_buf.u.YUVA.y_stride = 4;
  yuv_buf.u.YUVA.u_stride = 2;
  yuv_buf.u.YUVA.v_stride = 2;
  yuv_buf.u.YUVA.y_size = 16;
  yuv_buf.u.YUVA.u_size = 4;
  yuv_buf.u.YUVA.v_size = 4;
#if !defined(HAVE_WINCODEC_H)
  EXPECT_FALSE(WebPWritePNG(tmp.get(), &yuv_buf));
#endif
  EXPECT_FALSE(WebPWritePPM(tmp.get(), &yuv_buf));
  EXPECT_FALSE(WebPWritePAM(tmp.get(), &yuv_buf));
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &yuv_buf));
  EXPECT_FALSE(WebPWriteTIFF(tmp.get(), &yuv_buf));
  EXPECT_FALSE(WebPWrite16bAsPGM(tmp.get(), &yuv_buf));
  EXPECT_FALSE(WebPWriteAlphaPlane(tmp.get(), &yuv_buf));

  // 2-bpp modes must be rejected by 3/4-bpp writers (prevents 2x over-read).
  WebPDecBuffer rgb4444 = MakeRGBBuffer(MODE_RGBA_4444, 4, 4, px, 8, 32);
#if !defined(HAVE_WINCODEC_H)
  EXPECT_FALSE(WebPWritePNG(tmp.get(), &rgb4444));
#endif
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &rgb4444));
  EXPECT_FALSE(WebPWriteTIFF(tmp.get(), &rgb4444));
  EXPECT_FALSE(WebPWritePAM(tmp.get(), &rgb4444));
  EXPECT_FALSE(WebPWritePPM(tmp.get(), &rgb4444));
  EXPECT_TRUE(WebPWrite16bAsPGM(tmp.get(), &rgb4444));

  // 3-bpp mode must be rejected by 4-bpp PAM writer, and 4-bpp by 3-bpp PPM.
  WebPDecBuffer rgb3 = MakeRGBBuffer(MODE_RGB, 4, 4, px, 12, 48);
  EXPECT_FALSE(WebPWritePAM(tmp.get(), &rgb3));
  EXPECT_TRUE(WebPWritePPM(tmp.get(), &rgb3));
  EXPECT_FALSE(WebPWritePPM(tmp.get(), &rgba_buf));
  EXPECT_TRUE(WebPWritePAM(tmp.get(), &rgba_buf));
}

WEBP_NO_INVALID_ENUM_LOAD_CHECK int SaveImageWithInvalidFormat(
    const WebPDecBuffer* buffer, int format, const char* out_file_name) {
  return WebPSaveImage(buffer, static_cast<WebPOutputFileFormat>(format),
                       out_file_name);
}

TEST(ImageDecApi, WritersRejectBadStridesSizesAndUnknownFormat) {
  ScopedTempFile tmp("imagedec_api_writers_bad_strides.tmp");
  ASSERT_NE(tmp.get(), nullptr);

  uint8_t px[64] = {0};
  // Undersized buffer, undersized stride, INT_MIN stride, negative dims.
  WebPDecBuffer short_buf = MakeRGBBuffer(MODE_RGBA, 4, 4, px, 16, 63);
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &short_buf));
  EXPECT_FALSE(WebPWriteTIFF(tmp.get(), &short_buf));
  EXPECT_FALSE(WebPWritePAM(tmp.get(), &short_buf));

  WebPDecBuffer small_stride = MakeRGBBuffer(MODE_RGBA, 4, 4, px, 8, 64);
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &small_stride));

  WebPDecBuffer int_min_stride =
      MakeRGBBuffer(MODE_RGBA, 4, 4, px, INT_MIN, 64);
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &int_min_stride));

  WebPDecBuffer bad_dims = MakeRGBBuffer(MODE_RGBA, -4, 4, px, 16, 64);
  EXPECT_FALSE(WebPWriteBMP(tmp.get(), &bad_dims));

  // Negative (flipped) valid stride must succeed cleanly without UB.
  WebPDecBuffer flipped = MakeRGBBuffer(MODE_RGBA, 4, 4, px + 48, -16, 64);
  EXPECT_TRUE(WebPWritePAM(tmp.get(), &flipped));
  EXPECT_TRUE(WebPWriteBMP(tmp.get(), &flipped));
  EXPECT_TRUE(WebPWriteTIFF(tmp.get(), &flipped));

  // Unknown WebPOutputFileFormat must fail before opening/creating any file.
  WebPDecBuffer valid = MakeRGBBuffer(MODE_RGBA, 4, 4, px, 16, 64);
  EXPECT_FALSE(SaveImageWithInvalidFormat(&valid, 999, "-"));
  const std::string bad_out_path =
      ::testing::TempDir() + "webp_invalid_format_should_not_exist.out";
  std::remove(bad_out_path.c_str());
  EXPECT_FALSE(SaveImageWithInvalidFormat(&valid, 999, bad_out_path.c_str()));
  FILE* const stray = std::fopen(bad_out_path.c_str(), "rb");
  EXPECT_EQ(stray, nullptr);
  if (stray != nullptr) {
    std::fclose(stray);
    std::remove(bad_out_path.c_str());
  }
}

TEST(ImageDecApi, ReadPNMHandlesHighBitHeaderBytesAndTruncation) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));

  // Unrecognized PAM header containing bytes >= 0x80 previously passed
  // negative values to isprint((int)out[i]).
  const uint8_t bad_pam[] = {'P', '7', '\n', 0x80, 0xff, 0xfe, '\n'};
  EXPECT_FALSE(ReadPNM(bad_pam, sizeof(bad_pam), &pic, /*keep_alpha=*/1,
                       /*metadata=*/nullptr));

  // Truncated P6 payload must fail cleanly.
  const std::string trunc_ppm = "P6\n100 100\n255\nabc";
  EXPECT_FALSE(ReadPNM(reinterpret_cast<const uint8_t*>(trunc_ppm.data()),
                       trunc_ppm.size(), &pic, /*keep_alpha=*/1,
                       /*metadata=*/nullptr));
  WebPPictureFree(&pic);
}

TEST(ImageDecApi, ReadPNMRejectsIntegerOverflowAndMalformedHeaders) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  int width = 0, height = 0;

  // Values >= 2^32 previously triggered sscanf("%d") signed-overflow UB and
  // wrapped modulo 2^32 (e.g. 4294967297 -> 1) on LP64 platforms.
  const std::vector<std::string> bad_pnms = {
      "P5\n4294967297 1\n255\n\x80",
      "P6\n1 4294967297\n255\n\x01\x02\x03",
      "P5\n99999999999999999999 1\n255\n\x80",
      "P4294967302\n1 1\n255\n\x01\x02\x03",
      "P6\n1abc 1\n255\n\x01\x02\x03",
      "P7\nWIDTH 4294967297\nHEIGHT 1\nDEPTH 3\nMAXVAL 255\nENDHDR\n\x01\x02"
      "\x03",
      "P7\nWIDTH 1\nHEIGHT 4294967297\nDEPTH 3\nMAXVAL 255\nENDHDR\n\x01\x02"
      "\x03",
      "P7\nWIDTH 1\nHEIGHT 1\nDEPTH 4294967299\nMAXVAL 255\nENDHDR\n\x01\x02"
      "\x03",
      "P7\nWIDTH 1\nHEIGHT 1\nDEPTH 3\nMAXVAL 4294967551\nENDHDR\n\x01\x02"
      "\x03",
      "P7\nWIDTH 1abc\nHEIGHT 1\nDEPTH 3\nMAXVAL 255\nENDHDR\n\x01\x02\x03",
      "P7\n" + std::string(1100, 'A') + "\nENDHDR\n",
  };
  for (const std::string& bad : bad_pnms) {
    const uint8_t* const raw = reinterpret_cast<const uint8_t*>(bad.data());
    EXPECT_FALSE(ReadPNM(raw, bad.size(), &pic, /*keep_alpha=*/1, nullptr))
        << bad.substr(0, 64);
    EXPECT_FALSE(ReadPnmDimensions(raw, bad.size(), &width, &height))
        << bad.substr(0, 64);
  }

  EXPECT_FALSE(ReadPnmDimensions(nullptr, 16, &width, &height));
  EXPECT_FALSE(ReadPnmDimensions(reinterpret_cast<const uint8_t*>("P6\n"), 0,
                                 &width, &height));

  // Valid P6 with inline comment on magic line and 16-bit RGBA PAM must pass.
  static constexpr char kValidP6[] = "P6 #\n1 1\n255\n\x10\x20\x30";
  const std::string valid_p6(kValidP6, sizeof(kValidP6) - 1);
  ASSERT_TRUE(
      ReadPnmDimensions(reinterpret_cast<const uint8_t*>(valid_p6.data()),
                        valid_p6.size(), &width, &height));
  EXPECT_EQ(width, 1);
  EXPECT_EQ(height, 1);
  ASSERT_TRUE(ReadPNM(reinterpret_cast<const uint8_t*>(valid_p6.data()),
                      valid_p6.size(), &pic, /*keep_alpha=*/1, nullptr));
  EXPECT_EQ(pic.width, 1);
  EXPECT_EQ(pic.height, 1);
  WebPPictureFree(&pic);

  static constexpr char kValidPam16[] =
      "P7\nWIDTH 1\nHEIGHT 1\nDEPTH 4\nMAXVAL 65535\n"
      "TUPLTYPE RGB_ALPHA\nENDHDR\n\xff\xff\x00\x00\x80\x00\xff\xff";
  const std::string valid_pam16(kValidPam16, sizeof(kValidPam16) - 1);
  for (int keep_alpha : {0, 1}) {
    ASSERT_TRUE(WebPPictureInit(&pic));
    ASSERT_TRUE(ReadPNM(reinterpret_cast<const uint8_t*>(valid_pam16.data()),
                        valid_pam16.size(), &pic, keep_alpha, nullptr));
    EXPECT_EQ(pic.width, 1);
    EXPECT_EQ(pic.height, 1);
    WebPPictureFree(&pic);
  }
}

TEST(ImageDecApi, ReadWICRejectsNullEmptyAndOversizedBmp) {
  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));

  EXPECT_FALSE(ReadWIC(nullptr, 0, &pic, /*keep_alpha=*/1, nullptr));
  EXPECT_FALSE(ReadWIC(nullptr, 64, &pic, /*keep_alpha=*/1, nullptr));
  const uint8_t dummy[16] = {0};
  EXPECT_FALSE(ReadWIC(dummy, 0, &pic, /*keep_alpha=*/1, nullptr));
  EXPECT_FALSE(
      ReadWIC(dummy, sizeof(dummy), nullptr, /*keep_alpha=*/1, nullptr));

  // Minimal 54-byte 32bpp BMP header claiming 32768 x 32768 pixels:
  // stride = 131072, stride * height = 4 GiB (0x100000000), which previously
  // truncated to 0 when cast to 32-bit UINT cbBufferSize in CopyPixels().
  const uint8_t oversized_bmp[54] = {
      'B',  'M',  0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36,
      0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00,
      0x00, 0x80, 0x00, 0x00, 0x01, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x0b, 0x00, 0x00, 0x13, 0x0b,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  EXPECT_FALSE(ReadWIC(oversized_bmp, sizeof(oversized_bmp), &pic,
                       /*keep_alpha=*/1, nullptr));

  // Valid 2x2 24bpp BMP (each row padded to 8 bytes -> 54 + 16 = 70 bytes).
  const uint8_t valid_bmp[70] = {
      'B',  'M',  0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00,
      0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00,
      0x00, 0x00, 0x01, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
      0x00, 0x00, 0x13, 0x0b, 0x00, 0x00, 0x13, 0x0b, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0xff, 0x00,
      0x00, 0x00, 0xff, 0x00, 0x00, 0xff, 0xff, 0xff, 0x00, 0x00,
  };
  if (ReadWIC(valid_bmp, sizeof(valid_bmp), &pic, /*keep_alpha=*/1, nullptr)) {
    EXPECT_EQ(pic.width, 2);
    EXPECT_EQ(pic.height, 2);
    EXPECT_EQ(pic.use_argb, 1);
  }
  WebPPictureFree(&pic);
}

}  // namespace
