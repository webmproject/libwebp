// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Header-only WebPDecBuffer setup and comparison helpers shared between unit
// tests (tests/) and fuzzers (tests/fuzzer/). Keep free of Abseil, GoogleTest,
// and libwebp link dependencies to avoid ODR conflicts with *_for_fuzztest.

#ifndef WEBP_TESTS_DEC_BUFFER_UTILS_H_
#define WEBP_TESTS_DEC_BUFFER_UTILS_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "src/webp/decode.h"

// Bytes per pixel for each WEBP_CSP_MODE (matches src/dec/buffer_dec.c).
inline constexpr int kModeBpp[MODE_LAST] = {
    3, 4, 3, 4, 4, 2, 2,  // RGB, RGBA, BGR, BGRA, ARGB, RGBA_4444, RGB_565
    4, 4, 4, 2,           // rgbA, bgrA, Argb, rgbA_4444
    1, 1                  // YUV, YUVA
};
static_assert(MODE_LAST == 13, "Update kModeBpp for new WEBP_CSP_MODE");

// Compares two 2D byte planes row-by-row. Supports positive or negative
// strides (for vertically flipped views) as long as |stride| >= length.
inline bool ComparePlane(const uint8_t* src1, const uint8_t* src2, int stride1,
                         int stride2, int length, int height) {
  if (length < 0 || height < 0) return false;
  if (length == 0 || height == 0) return true;
  if (src1 == nullptr || src2 == nullptr) return false;
  if ((stride1 >= 0 ? stride1 < length : stride1 > -length) ||
      (stride2 >= 0 ? stride2 < length : stride2 > -length)) {
    return false;
  }
  for (int y = 0; y < height; ++y) {
    if (std::memcmp(src1 + static_cast<ptrdiff_t>(y) * stride1,
                    src2 + static_cast<ptrdiff_t>(y) * stride2,
                    static_cast<size_t>(length)) != 0) {
      return false;
    }
  }
  return true;
}

namespace dec_buffer_utils_internal {

// Verifies that each plane buffer (p1/sz1, p2/sz2) is large enough for
// height rows of row_bytes at its stride (s1, s2), then compares active
// rows via ComparePlane.
inline bool CompareSizedPlane(const uint8_t* p1, size_t sz1, int s1,
                              const uint8_t* p2, size_t sz2, int s2,
                              int row_bytes, int height) {
  if (row_bytes < 0 || height < 0) return false;
  if (row_bytes == 0 || height == 0) return true;
  const auto fits = [&](size_t sz, int s) {
    if (s >= 0 ? s < row_bytes : s > -row_bytes) return false;
    const uint64_t abs_s =
        s >= 0 ? static_cast<uint64_t>(s)
               : static_cast<uint64_t>(-static_cast<int64_t>(s));
    return sz >= abs_s * static_cast<uint64_t>(height - 1) +
                     static_cast<uint64_t>(row_bytes);
  };
  return fits(sz1, s1) && fits(sz2, s2) &&
         ComparePlane(p1, p2, s1, s2, row_bytes, height);
}

// Allocates rows * (row_bytes + pad) bytes in *buf initialized to fill and
// stores the resulting stride in *out_stride. Returns false if pad is
// negative, the stride is non-positive, or the stride/size overflows.
inline bool AllocPlane(std::vector<uint8_t>* buf, int64_t row_bytes, int pad,
                       int rows, uint8_t fill, int* out_stride) {
  const int64_t stride64 = row_bytes + pad;
  if (pad < 0 || stride64 <= 0 || stride64 > std::numeric_limits<int>::max()) {
    return false;
  }
  const uint64_t size64 =
      static_cast<uint64_t>(stride64) * static_cast<uint64_t>(rows);
  if (size64 > std::numeric_limits<size_t>::max()) return false;
  buf->assign(static_cast<size_t>(size64), fill);
  *out_stride = static_cast<int>(stride64);
  return true;
}

}  // namespace dec_buffer_utils_internal

// Compares active decoded pixel rows of two WebPDecBuffers across RGB or
// YUV/YUVA planes, ignoring any per-row stride padding.
inline bool CompareDecBuffers(const WebPDecBuffer& a, const WebPDecBuffer& b) {
  if (a.colorspace != b.colorspace || a.width != b.width ||
      a.height != b.height || a.width < 0 || a.height < 0 ||
      a.colorspace < MODE_RGB || a.colorspace >= MODE_LAST) {
    return false;
  }
  if (WebPIsRGBMode(a.colorspace)) {
    const int64_t row_bytes =
        static_cast<int64_t>(a.width) * kModeBpp[a.colorspace];
    if (row_bytes > std::numeric_limits<int>::max()) return false;
    return dec_buffer_utils_internal::CompareSizedPlane(
        a.u.RGBA.rgba, a.u.RGBA.size, a.u.RGBA.stride, b.u.RGBA.rgba,
        b.u.RGBA.size, b.u.RGBA.stride, static_cast<int>(row_bytes), a.height);
  }
  const int uv_w = a.width / 2 + (a.width & 1);
  const int uv_h = a.height / 2 + (a.height & 1);
  const WebPYUVABuffer& ay = a.u.YUVA;
  const WebPYUVABuffer& by = b.u.YUVA;
  if (!dec_buffer_utils_internal::CompareSizedPlane(
          ay.y, ay.y_size, ay.y_stride, by.y, by.y_size, by.y_stride, a.width,
          a.height) ||
      !dec_buffer_utils_internal::CompareSizedPlane(
          ay.u, ay.u_size, ay.u_stride, by.u, by.u_size, by.u_stride, uv_w,
          uv_h) ||
      !dec_buffer_utils_internal::CompareSizedPlane(
          ay.v, ay.v_size, ay.v_stride, by.v, by.v_size, by.v_stride, uv_w,
          uv_h)) {
    return false;
  }
  return a.colorspace != MODE_YUVA ||
         dec_buffer_utils_internal::CompareSizedPlane(
             ay.a, ay.a_size, ay.a_stride, by.a, by.a_size, by.a_stride,
             a.width, a.height);
}

struct StridePadding {
  int y_or_rgba = 0;
  int u = 0;
  int v = 0;
  int a = 0;
};

// Owns backing storage for an external-memory WebPDecBuffer (RGB or YUV/YUVA).
struct ExternalDecBuffer {
  std::vector<uint8_t> rgba, y, u, v, a;
  WEBP_CSP_MODE colorspace = MODE_RGB;
  int is_external_memory = 1;
  int y_or_rgba_stride = 0, u_stride = 0, v_stride = 0, a_stride = 0;

  bool Init(int width, int height, WEBP_CSP_MODE mode,
            WebPDecBuffer* out = nullptr, int external_memory_mode = 1,
            StridePadding pad = {}, uint8_t fill = 0) {
    *this = ExternalDecBuffer{};
    if (width <= 0 || height <= 0 || mode < MODE_RGB || mode >= MODE_LAST ||
        external_memory_mode <= 0) {
      return false;
    }
    using dec_buffer_utils_internal::AllocPlane;
    if (WebPIsRGBMode(mode)) {
      if (!AllocPlane(&rgba, static_cast<int64_t>(width) * kModeBpp[mode],
                      pad.y_or_rgba, height, fill, &y_or_rgba_stride)) {
        return false;
      }
    } else {
      const int uv_w = width / 2 + (width & 1);
      const int uv_h = height / 2 + (height & 1);
      if (!AllocPlane(&y, width, pad.y_or_rgba, height, fill,
                      &y_or_rgba_stride) ||
          !AllocPlane(&u, uv_w, pad.u, uv_h, fill, &u_stride) ||
          !AllocPlane(&v, uv_w, pad.v, uv_h, fill, &v_stride) ||
          (mode == MODE_YUVA &&
           !AllocPlane(&a, width, pad.a, height, fill, &a_stride))) {
        *this = ExternalDecBuffer{};
        return false;
      }
    }
    colorspace = mode;
    is_external_memory = external_memory_mode;
    Bind(out);
    return true;
  }

  void Bind(WebPDecBuffer* out) {
    if (out == nullptr || y_or_rgba_stride <= 0) return;
    out->colorspace = colorspace;
    out->is_external_memory = is_external_memory;
    if (WebPIsRGBMode(colorspace)) {
      out->u.RGBA = {rgba.data(), y_or_rgba_stride, rgba.size()};
    } else {
      const bool has_alpha = (colorspace == MODE_YUVA);
      out->u.YUVA = {
          y.data(),         u.data(), v.data(), has_alpha ? a.data() : nullptr,
          y_or_rgba_stride, u_stride, v_stride, has_alpha ? a_stride : 0,
          y.size(),         u.size(), v.size(), has_alpha ? a.size() : 0};
    }
  }

  bool DescriptorMatches(const WebPDecBuffer& actual) const {
    if (y_or_rgba_stride <= 0 || actual.colorspace != colorspace ||
        actual.is_external_memory != is_external_memory) {
      return false;
    }
    if (WebPIsRGBMode(colorspace)) {
      return actual.u.RGBA.rgba == rgba.data() &&
             actual.u.RGBA.stride == y_or_rgba_stride &&
             actual.u.RGBA.size == rgba.size();
    }
    const bool has_alpha = (colorspace == MODE_YUVA);
    const WebPYUVABuffer& p = actual.u.YUVA;
    return p.y == y.data() && p.y_stride == y_or_rgba_stride &&
           p.y_size == y.size() && p.u == u.data() && p.u_stride == u_stride &&
           p.u_size == u.size() && p.v == v.data() && p.v_stride == v_stride &&
           p.v_size == v.size() && p.a == (has_alpha ? a.data() : nullptr) &&
           p.a_stride == (has_alpha ? a_stride : 0) &&
           p.a_size == (has_alpha ? a.size() : 0);
  }
};

#endif  // WEBP_TESTS_DEC_BUFFER_UTILS_H_
