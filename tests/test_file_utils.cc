// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for tests/file_utils.

#include <cstdint>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <memory>
#include <string>

#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "imageio/image_dec.h"
#include "imageio/image_enc.h"
#include "src/webp/encode.h"
#include "tests/file_utils.h"

using testing::LoadPicture;
using testing::ReadFileToStringOrDie;
using testing::SavePicture;
using testing::WriteStringToFileOrDie;

namespace {

bool IsFormatEnabled(const char* env_name) {
  const char* const val = std::getenv(env_name);
  return val == nullptr || std::string(val) != "0";
}

std::string TempFilePath(absl::string_view name) {
  return (std::filesystem::path(::testing::TempDir()) / std::string(name))
      .string();
}

bool InitTestPicture(bool use_argb, bool has_alpha, WebPPicture* pic) {
  if (!WebPPictureInit(pic)) return false;
  pic->width = 4;
  pic->height = 4;
  pic->use_argb = use_argb ? 1 : 0;
  const uint8_t alpha = has_alpha ? 0x80 : 0xff;
  uint8_t rgba[4 * 4 * 4];
  for (int i = 0; i < 4 * 4; ++i) {
    rgba[4 * i + 0] = 200;
    rgba[4 * i + 1] = 100;
    rgba[4 * i + 2] = 50;
    rgba[4 * i + 3] = alpha;
  }
  return has_alpha ? (WebPPictureImportRGBA(pic, rgba, 4 * 4) != 0)
                   : (WebPPictureImportRGBX(pic, rgba, 4 * 4) != 0);
}

TEST(FileUtilsTest, WriteAndReadFile) {
  const std::string path = TempFilePath("file_utils_raw.bin");
  const std::string expected("abc\0def\xffxyz", 11);
  WriteStringToFileOrDie(expected, path);

  std::string actual = "stale";
  ReadFileToStringOrDie(path, &actual);
  EXPECT_EQ(actual, expected);
}

TEST(FileUtilsTest, LoadPicture) {
  EXPECT_FALSE(LoadPicture("examples/test.webp", nullptr));

  for (bool use_argb : {false, true}) {
    SCOPED_TRACE(absl::StrFormat("use_argb=%d", use_argb));
    WebPPicture pic;
    ASSERT_TRUE(
        LoadPicture("examples/test.webp", &pic, /*keep_alpha=*/true, use_argb));
    std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_owner(
        &pic, WebPPictureFree);
    EXPECT_EQ(pic.use_argb, use_argb ? 1 : 0);
    EXPECT_EQ(pic.width, 128);
    EXPECT_EQ(pic.height, 128);
  }
}

TEST(FileUtilsTest, SavePictureYuvFormats) {
  for (bool use_argb : {false, true}) {
    for (bool has_alpha : {false, true}) {
      SCOPED_TRACE(
          absl::StrFormat("use_argb=%d has_alpha=%d", use_argb, has_alpha));
      WebPPicture pic;
      ASSERT_TRUE(InitTestPicture(use_argb, has_alpha, &pic));
      std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_owner(
          &pic, WebPPictureFree);

      const std::string raw_path = TempFilePath("out.yuv");
      ASSERT_TRUE(SavePicture(pic, RAW_YUV, raw_path));
      std::string raw_bytes;
      ReadFileToStringOrDie(raw_path, &raw_bytes);
      EXPECT_EQ(raw_bytes.size(), has_alpha ? 40u : 24u);

      const std::string alpha_path = TempFilePath("alpha.pgm");
      ASSERT_TRUE(SavePicture(pic, ALPHA_PLANE_ONLY, alpha_path));
      std::string alpha_bytes;
      ReadFileToStringOrDie(alpha_path, &alpha_bytes);
      EXPECT_EQ(alpha_bytes, "P5\n4 4\n255\n" +
                                 std::string(16, has_alpha ? '\x80' : '\xff'));

      for (WebPOutputFileFormat format : {PGM, YUV, YUVA}) {
        SCOPED_TRACE(absl::StrFormat("format=%d", static_cast<int>(format)));
        const std::string pgm_path = TempFilePath("imc4.pgm");
        ASSERT_TRUE(SavePicture(pic, format, pgm_path));
        std::string pgm_bytes;
        ReadFileToStringOrDie(pgm_path, &pgm_bytes);

        WebPPicture decoded;
        ASSERT_TRUE(WebPReadImage(
            reinterpret_cast<const uint8_t*>(pgm_bytes.data()),
            pgm_bytes.size(), &decoded, /*keep_alpha=*/1, /*use_argb=*/1,
            /*metadata=*/nullptr));
        std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> decoded_owner(
            &decoded, WebPPictureFree);
        const bool expect_alpha =
            (format == YUVA) || (format == PGM && has_alpha);
        EXPECT_EQ(decoded.width, 4);
        EXPECT_EQ(decoded.height, expect_alpha ? 10 : 6);
      }
    }
  }
}

TEST(FileUtilsTest, SavePictureRgbRoundtrip) {
  const bool have_png = IsFormatEnabled("WEBP_HAVE_PNG");
  for (bool use_argb : {false, true}) {
    SCOPED_TRACE(absl::StrFormat("use_argb=%d", use_argb));
    WebPPicture pic;
    ASSERT_TRUE(InitTestPicture(use_argb, /*has_alpha=*/true, &pic));
    std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_owner(
        &pic, WebPPictureFree);

    for (WebPOutputFileFormat format : {PAM, PNG}) {
      if (format == PNG && !have_png) continue;
      SCOPED_TRACE(absl::StrFormat("format=%d", static_cast<int>(format)));
      const std::string out_path =
          TempFilePath(format == PNG ? "roundtrip.png" : "roundtrip.pam");
      ASSERT_TRUE(SavePicture(pic, format, out_path));
      std::string bytes;
      ReadFileToStringOrDie(out_path, &bytes);

      WebPPicture decoded;
      ASSERT_TRUE(WebPReadImage(reinterpret_cast<const uint8_t*>(bytes.data()),
                                bytes.size(), &decoded, /*keep_alpha=*/1,
                                /*use_argb=*/1, /*metadata=*/nullptr));
      std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> decoded_owner(
          &decoded, WebPPictureFree);
      EXPECT_EQ(decoded.width, 4);
      EXPECT_EQ(decoded.height, 4);
      if (use_argb) {
        EXPECT_EQ(decoded.argb[0], 0x80c86432u);
      }
    }

    const std::string ppm_path = TempFilePath("roundtrip.ppm");
    ASSERT_TRUE(SavePicture(pic, PPM, ppm_path));
    std::string ppm_bytes;
    ReadFileToStringOrDie(ppm_path, &ppm_bytes);
    WebPPicture decoded_ppm;
    ASSERT_TRUE(WebPReadImage(
        reinterpret_cast<const uint8_t*>(ppm_bytes.data()), ppm_bytes.size(),
        &decoded_ppm, /*keep_alpha=*/1, /*use_argb=*/1, /*metadata=*/nullptr));
    std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> decoded_ppm_owner(
        &decoded_ppm, WebPPictureFree);
    EXPECT_EQ(decoded_ppm.width, 4);
    EXPECT_EQ(decoded_ppm.height, 4);
    if (use_argb) {
      EXPECT_EQ(decoded_ppm.argb[0], 0xffc86432u);
    }
  }
}

TEST(FileUtilsTest, SavePictureAllOutputModes) {
  WebPPicture pic;
  ASSERT_TRUE(InitTestPicture(/*use_argb=*/true, /*has_alpha=*/true, &pic));
  std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> pic_owner(
      &pic, WebPPictureFree);

  const std::string bmp_path = TempFilePath("out.bmp");
  ASSERT_TRUE(SavePicture(pic, BMP, bmp_path));
  std::string bytes;
  ReadFileToStringOrDie(bmp_path, &bytes);
  ASSERT_GE(bytes.size(), 2u);
  EXPECT_EQ(bytes.substr(0, 2), "BM");

  const std::string tiff_path = TempFilePath("out.tiff");
  ASSERT_TRUE(SavePicture(pic, TIFF, tiff_path));
  ReadFileToStringOrDie(tiff_path, &bytes);
  ASSERT_GE(bytes.size(), 4u);
  EXPECT_EQ(bytes.substr(0, 4), std::string("II*\0", 4));

  for (WebPOutputFileFormat format : {RGB, BGR}) {
    SCOPED_TRACE(absl::StrFormat("format=%d", static_cast<int>(format)));
    const std::string out_path = TempFilePath("out_rgb.ppm");
    ASSERT_TRUE(SavePicture(pic, format, out_path));
    ReadFileToStringOrDie(out_path, &bytes);
    EXPECT_EQ(bytes.size(), std::string("P6\n4 4\n255\n").size() + 4 * 4 * 3);
  }

  for (WebPOutputFileFormat format : {RGBA_4444, RGB_565, rgbA_4444}) {
    SCOPED_TRACE(absl::StrFormat("format=%d", static_cast<int>(format)));
    const std::string out_path = TempFilePath("out_16b.pgm");
    ASSERT_TRUE(SavePicture(pic, format, out_path));
    ReadFileToStringOrDie(out_path, &bytes);
    EXPECT_EQ(bytes.size(), std::string("P5\n8 4\n255\n").size() + 4 * 4 * 2);
  }

  if (IsFormatEnabled("WEBP_HAVE_PNG")) {
    for (WebPOutputFileFormat format : {RGBA, BGRA, ARGB, rgbA, bgrA, Argb}) {
      SCOPED_TRACE(absl::StrFormat("format=%d", static_cast<int>(format)));
      const std::string out_path = TempFilePath("out_mode.png");
      ASSERT_TRUE(SavePicture(pic, format, out_path));
      ReadFileToStringOrDie(out_path, &bytes);
      ASSERT_GE(bytes.size(), 4u);
      EXPECT_EQ(bytes.substr(0, 4), "\x89PNG");
    }
  }
}

}  // namespace
