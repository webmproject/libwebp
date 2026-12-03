// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include "tests/file_utils.h"

#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <ios>
#include <iterator>
#include <string>

#ifndef WEBP_FILE_UTILS_NO_IMAGEIO
#include <cstddef>
#include <cstdint>
#include <vector>

#include "imageio/image_dec.h"
#include "imageio/image_enc.h"
#include "imageio/metadata.h"
#include "src/dsp/dsp.h"
#include "src/dsp/lossless.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#endif  // !WEBP_FILE_UTILS_NO_IMAGEIO
#include "absl/log/check.h"
#include "absl/strings/string_view.h"

namespace testing {

// Reads the contents of the file into output.
void ReadFileToStringOrDie(absl::string_view file_name, std::string* output) {
  CHECK_NE(output, nullptr);
  const std::filesystem::path path{std::string(file_name)};
  CHECK(!std::filesystem::is_directory(path))
      << "Is a directory: " << file_name;
  std::ifstream file{path, std::ios::binary};
  CHECK(file.good()) << "Cannot open file: " << file_name;
  output->assign(std::istreambuf_iterator<char>(file),
                 std::istreambuf_iterator<char>());
  CHECK(!file.bad()) << "Error reading file: " << file_name;
}

// Writes the contents of string to file.
void WriteStringToFileOrDie(absl::string_view data,
                            absl::string_view file_name) {
  std::ofstream file{std::string(file_name),
                     std::ios::binary | std::ios::trunc};
  CHECK(file.good()) << "Cannot open file for writing: " << file_name;
  file.write(data.data(), static_cast<std::streamsize>(data.size()));
  CHECK(file.good()) << "Error writing file: " << file_name;
}

#ifndef WEBP_FILE_UTILS_NO_IMAGEIO
bool LoadPicture(absl::string_view filename, WebPPicture* pic, bool keep_alpha,
                 bool use_argb, Metadata* metadata) {
  if (pic == nullptr) return false;
  std::string data;
  ReadTestFileToStringOrDie(filename, &data);
  return WebPReadImage(reinterpret_cast<const uint8_t*>(data.data()),
                       data.size(), pic, keep_alpha ? 1 : 0, use_argb ? 1 : 0,
                       metadata) != 0;
}

bool SavePicture(const WebPPicture& pic, WebPOutputFileFormat format,
                 absl::string_view filename) {
  WebPDecBuffer buf;
  if (!WebPInitDecBuffer(&buf)) return false;

  if (format == RAW_YUV || format == PGM || format == YUV || format == YUVA ||
      format == ALPHA_PLANE_ONLY) {
    WebPPicture copy;
    if (!WebPPictureCopy(&pic, &copy)) return false;
    if (copy.use_argb && !WebPPictureARGBToYUVA(&copy, WEBP_YUV420)) {
      WebPPictureFree(&copy);
      return false;
    }
    std::vector<uint8_t> opaque_alpha;
    buf.colorspace =
        (copy.a != nullptr && format != YUV) ? MODE_YUVA : MODE_YUV;
    buf.width = copy.width;
    buf.height = copy.height;
    buf.is_external_memory = 1;
    buf.u.YUVA.y = copy.y;
    buf.u.YUVA.u = copy.u;
    buf.u.YUVA.v = copy.v;
    buf.u.YUVA.a = copy.a;
    buf.u.YUVA.y_stride = copy.y_stride;
    buf.u.YUVA.u_stride = copy.uv_stride;
    buf.u.YUVA.v_stride = copy.uv_stride;
    buf.u.YUVA.a_stride = copy.a_stride;
    buf.u.YUVA.y_size = static_cast<size_t>(copy.y_stride) * copy.height;
    const int uv_height = (copy.height + 1) / 2;
    buf.u.YUVA.u_size = static_cast<size_t>(copy.uv_stride) * uv_height;
    buf.u.YUVA.v_size = static_cast<size_t>(copy.uv_stride) * uv_height;
    buf.u.YUVA.a_size = (copy.a != nullptr)
                            ? static_cast<size_t>(copy.a_stride) * copy.height
                            : 0;
    if (copy.a == nullptr && (format == ALPHA_PLANE_ONLY || format == YUVA)) {
      opaque_alpha.assign(static_cast<size_t>(copy.width) * copy.height, 0xff);
      buf.colorspace = MODE_YUVA;
      buf.u.YUVA.a = opaque_alpha.data();
      buf.u.YUVA.a_stride = copy.width;
      buf.u.YUVA.a_size = opaque_alpha.size();
    }
    const bool ok =
        WebPSaveImage(&buf, format, std::string(filename).c_str()) != 0;
    WebPPictureFree(&copy);
    return ok;
  }

  WEBP_CSP_MODE colorspace;
  int bytes_per_px = 4;
  switch (format) {
    case PNG:
#ifdef HAVE_WINCODEC_H
      colorspace = MODE_BGRA;
#else
      colorspace = MODE_RGBA;
#endif
      break;
    case PAM:
    case TIFF:
    case RGBA:
      colorspace = MODE_RGBA;
      break;
    case PPM:
    case RGB:
      colorspace = MODE_RGB;
      bytes_per_px = 3;
      break;
    case BGR:
      colorspace = MODE_BGR;
      bytes_per_px = 3;
      break;
    case BMP:
    case BGRA:
      colorspace = MODE_BGRA;
      break;
    case ARGB:
      colorspace = MODE_ARGB;
      break;
    case RGBA_4444:
      colorspace = MODE_RGBA_4444;
      bytes_per_px = 2;
      break;
    case RGB_565:
      colorspace = MODE_RGB_565;
      bytes_per_px = 2;
      break;
    case rgbA:
      colorspace = MODE_rgbA;
      break;
    case bgrA:
      colorspace = MODE_bgrA;
      break;
    case Argb:
      colorspace = MODE_Argb;
      break;
    case rgbA_4444:
      colorspace = MODE_rgbA_4444;
      bytes_per_px = 2;
      break;
    default:
      return false;
  }

  WebPPicture copy;
  if (!WebPPictureCopy(&pic, &copy)) return false;
  if (!copy.use_argb && !WebPPictureYUVAToARGB(&copy)) {
    WebPPictureFree(&copy);
    return false;
  }
  VP8LDspInit();
  WebPInitAlphaProcessing();
  const int stride = copy.width * bytes_per_px;
  std::vector<uint8_t> pixels(static_cast<size_t>(stride) * copy.height);
  for (int y = 0; y < copy.height; ++y) {
    VP8LConvertFromBGRA(
        copy.argb + static_cast<ptrdiff_t>(y) * copy.argb_stride, copy.width,
        colorspace, pixels.data() + static_cast<size_t>(y) * stride);
  }
  WebPPictureFree(&copy);

  buf.colorspace = colorspace;
  buf.width = pic.width;
  buf.height = pic.height;
  buf.is_external_memory = 1;
  buf.u.RGBA.rgba = pixels.data();
  buf.u.RGBA.stride = stride;
  buf.u.RGBA.size = pixels.size();
  return WebPSaveImage(&buf, format, std::string(filename).c_str()) != 0;
}
#endif  // !WEBP_FILE_UTILS_NO_IMAGEIO

namespace {

std::filesystem::path ResolveTestDir(std::filesystem::path dir) {
  if (dir.is_relative()) {
    if (const char* const src_dir = std::getenv("TEST_SRCDIR");
        src_dir != nullptr && src_dir[0] != '\0') {
      return std::filesystem::path(src_dir) / dir;
    }
  }
  return dir;
}

}  // namespace

std::string GetTestDataPath(absl::string_view filename) {
  // Check the primary test data directory first (env var overrides build flag).
  std::filesystem::path base_dir;
  if (const char* const env_dir = std::getenv("TEST_DATA_DIR");
      env_dir != nullptr && env_dir[0] != '\0') {
    base_dir = env_dir;
  } else {
#if defined(WEBP_TEST_DATA_DIR)
    base_dir = WEBP_TEST_DATA_DIR;
#else
    base_dir = ".";
#endif
  }
  const std::string rel_name(filename);
  const std::filesystem::path path = ResolveTestDir(base_dir) / rel_name;
  if (std::filesystem::exists(path)) {
    return path.string();
  }

  // Fall back to the lossless test data directory, if configured.
  std::filesystem::path lossless_dir;
  if (const char* const env_dir = std::getenv("TEST_DATA_LOSSLESS_DIR");
      env_dir != nullptr && env_dir[0] != '\0') {
    lossless_dir = env_dir;
  }
#if defined(WEBP_TEST_DATA_LOSSLESS_DIR)
  if (lossless_dir.empty()) {
    lossless_dir = WEBP_TEST_DATA_LOSSLESS_DIR;
  }
#endif
  if (!lossless_dir.empty()) {
    const std::filesystem::path lossless_path =
        ResolveTestDir(lossless_dir) / rel_name;
    if (std::filesystem::exists(lossless_path)) {
      return lossless_path.string();
    }
  }

  // Fall back to the project root (e.g. for images/ or examples/ paths).
  std::filesystem::path root_dir;
  if (const char* const env_dir = std::getenv("TEST_ROOT_DIR");
      env_dir != nullptr && env_dir[0] != '\0') {
    root_dir = env_dir;
  }
#if defined(WEBP_ROOT_DIR)
  if (root_dir.empty()) {
    root_dir = WEBP_ROOT_DIR;
  }
#endif
  if (!root_dir.empty()) {
    const std::filesystem::path root_path = ResolveTestDir(root_dir) / rel_name;
    if (std::filesystem::exists(root_path)) {
      return root_path.string();
    }
  }

  // If not found anywhere, return the primary path for error reporting.
  return path.string();
}

void ReadTestFileToStringOrDie(absl::string_view filename,
                               std::string* output) {
  ReadFileToStringOrDie(GetTestDataPath(filename), output);
}

}  // namespace testing
