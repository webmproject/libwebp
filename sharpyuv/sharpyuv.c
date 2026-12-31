// Copyright 2022 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Sharp RGB to YUV conversion.
//
// Author: Skal (pascal.massimino@gmail.com)

#include "./sharpyuv.h"

#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "./sharpyuv_cpu.h"
#include "./sharpyuv_dsp.h"
#include "./sharpyuv_gamma.h"
#include "src/utils/bounds_safety.h"
#include "webp/types.h"

WEBP_ASSUME_UNSAFE_INDEXABLE_ABI

//------------------------------------------------------------------------------

int SharpYuvGetVersion(void) { return SHARPYUV_VERSION; }

//------------------------------------------------------------------------------
// Sharp RGB->YUV conversion

static const int kNumIterations = 4;

// Max bit depth so that intermediate calculations fit in 16 bits.
static const int kMaxBitDepth = 14;

// Returns the precision shift to use based on the input rgb_bit_depth.
static int GetPrecisionShift(int rgb_bit_depth) {
  // Try to add 2 bits of precision if it fits in kMaxBitDepth. Otherwise remove
  // bits if needed.
  return ((rgb_bit_depth + 2) <= kMaxBitDepth) ? 2
                                               : (kMaxBitDepth - rgb_bit_depth);
}

typedef int16_t fixed_t;     // signed type with extra precision for UV
typedef uint16_t fixed_y_t;  // unsigned type with extra precision for W

//------------------------------------------------------------------------------

static fixed_y_t clip_bit_depth(int y, int bit_depth) {
  const int max = (1 << bit_depth) - 1;
  return (!(y & ~max)) ? (fixed_y_t)y : (y < 0) ? 0 : max;
}

//------------------------------------------------------------------------------

static uint32_t ScaleDown(uint16_t a, uint16_t b, uint16_t c, uint16_t d,
                          int bit_depth,
                          SharpYuvTransferFunctionType transfer_type) {
  const uint32_t A = SharpYuvGammaToLinear(a, bit_depth, transfer_type);
  const uint32_t B = SharpYuvGammaToLinear(b, bit_depth, transfer_type);
  const uint32_t C = SharpYuvGammaToLinear(c, bit_depth, transfer_type);
  const uint32_t D = SharpYuvGammaToLinear(d, bit_depth, transfer_type);
  return SharpYuvLinearToGamma((A + B + C + D + 2) >> 2, bit_depth,
                               transfer_type);
}

static WEBP_INLINE void UpdateW(const fixed_y_t* WEBP_COUNTED_BY(3 * w) src,
                                fixed_y_t* WEBP_COUNTED_BY(w) dst, int w,
                                int bit_depth,
                                SharpYuvTransferFunctionType transfer_type) {
  const size_t w_size = (size_t)w;
  int i = 0;
  if (transfer_type == kSharpYuvTransferFunctionBt709 ||
      transfer_type == kSharpYuvTransferFunctionBt601 ||
      transfer_type == kSharpYuvTransferFunctionBt2020_10Bit ||
      transfer_type == kSharpYuvTransferFunctionBt2020_12Bit) {
    SharpYuvUpdateW709(src, dst, w, bit_depth);
    return;
  }
  if (transfer_type == kSharpYuvTransferFunctionSrgb) {
    SharpYuvUpdateWSrgb(src, dst, w, bit_depth);
    return;
  }
  do {
    const uint32_t R =
        SharpYuvGammaToLinear(src[0 * w_size + i], bit_depth, transfer_type);
    const uint32_t G =
        SharpYuvGammaToLinear(src[1 * w_size + i], bit_depth, transfer_type);
    const uint32_t B =
        SharpYuvGammaToLinear(src[2 * w_size + i], bit_depth, transfer_type);
    const uint32_t Y = SharpYuvRGBToGray(R, G, B);
    dst[i] = (fixed_y_t)SharpYuvLinearToGamma(Y, bit_depth, transfer_type);
  } while (++i < w);
}

static void UpdateChroma(const fixed_y_t* WEBP_COUNTED_BY(6 * uv_w) src1,
                         const fixed_y_t* WEBP_COUNTED_BY(6 * uv_w) src2,
                         fixed_t* WEBP_COUNTED_BY(3 * uv_w) dst, int uv_w,
                         int bit_depth,
                         SharpYuvTransferFunctionType transfer_type) {
  const size_t uv_w_size = (size_t)uv_w;
  int i = 0;
  if (transfer_type == kSharpYuvTransferFunctionBt709 ||
      transfer_type == kSharpYuvTransferFunctionBt601 ||
      transfer_type == kSharpYuvTransferFunctionBt2020_10Bit ||
      transfer_type == kSharpYuvTransferFunctionBt2020_12Bit) {
    SharpYuvUpdateChroma709(src1, src2, dst, uv_w, bit_depth);
    return;
  }
  if (transfer_type == kSharpYuvTransferFunctionSrgb) {
    SharpYuvUpdateChromaSrgb(src1, src2, dst, uv_w, bit_depth);
    return;
  }
  do {
    const size_t x = 2 * (size_t)i;
    const int r =
        ScaleDown(src1[0 * uv_w_size + x], src1[0 * uv_w_size + x + 1],
                  src2[0 * uv_w_size + x], src2[0 * uv_w_size + x + 1],
                  bit_depth, transfer_type);
    const int g =
        ScaleDown(src1[2 * uv_w_size + x], src1[2 * uv_w_size + x + 1],
                  src2[2 * uv_w_size + x], src2[2 * uv_w_size + x + 1],
                  bit_depth, transfer_type);
    const int b =
        ScaleDown(src1[4 * uv_w_size + x], src1[4 * uv_w_size + x + 1],
                  src2[4 * uv_w_size + x], src2[4 * uv_w_size + x + 1],
                  bit_depth, transfer_type);
    const int W = SharpYuvRGBToGray(r, g, b);
    dst[0 * uv_w_size + i] = (fixed_t)(r - W);
    dst[1 * uv_w_size + i] = (fixed_t)(g - W);
    dst[2 * uv_w_size + i] = (fixed_t)(b - W);
  } while (++i < uv_w);
}

static void StoreGray(const fixed_y_t* WEBP_COUNTED_BY(3 * w) rgb,
                      fixed_y_t* WEBP_COUNTED_BY(w) y, int w) {
  const size_t w_size = (size_t)w;
  int i = 0;
  assert(w > 0);
  do {
    y[i] = SharpYuvRGBToGray(rgb[0 * w_size + i], rgb[1 * w_size + i],
                             rgb[2 * w_size + i]);
  } while (++i < w);
}

//------------------------------------------------------------------------------

static WEBP_INLINE fixed_y_t Filter2(int A, int B, int W0, int bit_depth) {
  const int v0 = (A * 3 + B + 2) >> 2;
  return clip_bit_depth(v0 + W0, bit_depth);
}

//------------------------------------------------------------------------------

static WEBP_INLINE int Shift(int v, int shift) {
  return (shift >= 0) ? (v << shift) : (v >> -shift);
}

static int SaturateInt(int64_t v) {
  return (v < INT_MIN) ? INT_MIN : (v > INT_MAX) ? INT_MAX : (int)v;
}

// Returns v shifted by 'shift' (left if shift >= 0, right otherwise),
// saturating to the int range instead of overflowing.
static int ShiftSaturated(int v, int shift) {
  return SaturateInt((shift >= 0) ? ((int64_t)v * (1LL << shift))
                                  : (v >> -shift));
}

// (coeff * yuv_max + rgb_round) / rgb_max, saturated to int range.
static int ScaleCoeff(int coeff, int yuv_max, int rgb_round, int rgb_max) {
  return SaturateInt(((int64_t)coeff * yuv_max + rgb_round) / rgb_max);
}

static void ImportOneRow(const uint8_t* const r_ptr, const uint8_t* const g_ptr,
                         const uint8_t* const b_ptr, int rgb_step,
                         int rgb_bit_depth, int pic_width, int w,
                         fixed_y_t* WEBP_RESTRICT const WEBP_COUNTED_BY(3 * w)
                             dst) {
  // Convert the rgb_step from a number of bytes to a number of uint8_t or
  // uint16_t values depending the bit depth.
  const int step = (rgb_bit_depth > 8) ? rgb_step / 2 : rgb_step;
  const size_t w_size = (size_t)w;
  const int shift = GetPrecisionShift(rgb_bit_depth);
  const int max_val = (1 << rgb_bit_depth) - 1;
  int i = 0;
  assert(w == ((pic_width + 1) & ~1));

  if (rgb_bit_depth == 8) {
    do {
      const ptrdiff_t off = (ptrdiff_t)i * step;
      dst[i + 0 * w_size] = Shift(r_ptr[off], shift);
      dst[i + 1 * w_size] = Shift(g_ptr[off], shift);
      dst[i + 2 * w_size] = Shift(b_ptr[off], shift);
    } while (++i < pic_width);
  } else if (rgb_bit_depth < 16) {
    do {
      const ptrdiff_t off = (ptrdiff_t)i * step;
      int r = ((const uint16_t*)r_ptr)[off];
      int g = ((const uint16_t*)g_ptr)[off];
      int b = ((const uint16_t*)b_ptr)[off];
      dst[i + 0 * w_size] = Shift(r > max_val ? max_val : r, shift);
      dst[i + 1 * w_size] = Shift(g > max_val ? max_val : g, shift);
      dst[i + 2 * w_size] = Shift(b > max_val ? max_val : b, shift);
    } while (++i < pic_width);
  } else {  // rgb_bit_depth == 16
    do {
      const ptrdiff_t off = (ptrdiff_t)i * step;
      int r = ((const uint16_t*)r_ptr)[off];
      int g = ((const uint16_t*)g_ptr)[off];
      int b = ((const uint16_t*)b_ptr)[off];
      dst[i + 0 * w_size] = Shift(r, shift);
      dst[i + 1 * w_size] = Shift(g, shift);
      dst[i + 2 * w_size] = Shift(b, shift);
    } while (++i < pic_width);
  }

  if (pic_width & 1) {  // replicate rightmost pixel
    dst[pic_width + 0 * w_size] = dst[pic_width + 0 * w_size - 1];
    dst[pic_width + 1 * w_size] = dst[pic_width + 1 * w_size - 1];
    dst[pic_width + 2 * w_size] = dst[pic_width + 2 * w_size - 1];
  }
}

static void InterpolateTwoRows(
    const fixed_y_t* const WEBP_COUNTED_BY(2 * w) best_y,
    const fixed_t* WEBP_COUNTED_BY(3 * (w >> 1)) prev_uv,
    const fixed_t* WEBP_COUNTED_BY(3 * (w >> 1)) cur_uv,
    const fixed_t* WEBP_COUNTED_BY(3 * (w >> 1)) next_uv, int w,
    fixed_y_t* WEBP_COUNTED_BY(3 * w) out1,
    fixed_y_t* WEBP_COUNTED_BY(3 * w) out2, int bit_depth) {
  const size_t w_size = (size_t)w;
  const size_t uv_w = (size_t)(w >> 1);
  const int len = (w - 1) >> 1;  // length to filter
  int k;
  for (k = 0; k < 3; ++k) {  // process each R/G/B segments in turn
    const size_t off = (size_t)k * w_size;
    const size_t uv_off = (size_t)k * uv_w;
    // special boundary case for i==0
    out1[off] = Filter2(cur_uv[uv_off], prev_uv[uv_off], best_y[0], bit_depth);
    out2[off] =
        Filter2(cur_uv[uv_off], next_uv[uv_off], best_y[w_size], bit_depth);

    SharpYuvFilterRow(cur_uv + uv_off, prev_uv + uv_off, len, best_y + 0 + 1,
                      out1 + off + 1, bit_depth);
    SharpYuvFilterRow(cur_uv + uv_off, next_uv + uv_off, len,
                      best_y + w_size + 1, out2 + off + 1, bit_depth);

    // special boundary case for i == w - 1 when w is even
    if (!(w & 1)) {
      out1[off + w_size - 1] =
          Filter2(cur_uv[uv_off + uv_w - 1], prev_uv[uv_off + uv_w - 1],
                  best_y[w_size - 1 + 0], bit_depth);
      out2[off + w_size - 1] =
          Filter2(cur_uv[uv_off + uv_w - 1], next_uv[uv_off + uv_w - 1],
                  best_y[w_size - 1 + w_size], bit_depth);
    }
  }
}

static int ConvertWRGBToYUV(const fixed_y_t* best_y, const fixed_t* best_uv,
                            uint8_t* y_ptr, int y_stride, uint8_t* u_ptr,
                            int u_stride, uint8_t* v_ptr, int v_stride,
                            int rgb_bit_depth, int yuv_bit_depth, int width,
                            int height,
                            const SharpYuvConversionMatrix* yuv_matrix) {
  int j;
  const fixed_t* const best_uv_base = best_uv;
  const int w = (width + 1) & ~1;
  const int h = (height + 1) & ~1;
  const int uv_w = w >> 1;
  const int uv_h = h >> 1;
  const size_t w_size = (size_t)w;
  const size_t three_uv_w = 3 * (size_t)uv_w;
  const int sfix = GetPrecisionShift(rgb_bit_depth);

  best_uv = best_uv_base;
  j = 0;
  do {
    SharpYuvConvertRowY(best_y, best_uv, width, uv_w, yuv_matrix->rgb_to_y,
                        sfix, yuv_bit_depth, y_ptr);
    best_y += w_size;
    best_uv += (j & 1) ? three_uv_w : 0;
    if (j + 1 < height) y_ptr += y_stride;
  } while (++j < height);

  best_uv = best_uv_base;
  j = 0;
  do {
    // Note r, g and b values here are off by W, but a constant offset on all
    // 3 components doesn't change the value of u and v with a YCbCr matrix.
    SharpYuvConvertRowUV(best_uv, uv_w, yuv_matrix->rgb_to_u,
                         yuv_matrix->rgb_to_v, sfix, yuv_bit_depth, u_ptr,
                         v_ptr);
    best_uv += three_uv_w;
    if (j + 1 < uv_h) {
      u_ptr += u_stride;
      v_ptr += v_stride;
    }
  } while (++j < uv_h);
  return 1;
}

//------------------------------------------------------------------------------
// Main function

static int SafeAddSize(size_t a, size_t b, size_t* out) {
  if (a > SIZE_MAX - b) return 0;
  *out = a + b;
  return 1;
}

static int SafeMulSize(size_t a, size_t b, size_t* out) {
  if (a != 0 && b > SIZE_MAX / a) return 0;
  *out = a * b;
  return 1;
}

static void* WEBP_SIZED_BY_OR_NULL(nmemb* size)
    SafeMalloc(uint64_t nmemb, size_t size) {
  size_t total_size;
  if (nmemb != (size_t)nmemb) return NULL;
  if (!SafeMulSize((size_t)nmemb, size, &total_size)) return NULL;
  return WEBP_UNSAFE_FORGE_BIDI_INDEXABLE(void*, malloc(total_size),
                                          total_size);
}

static int DoSharpArgbToYuv(const uint8_t* r_ptr, const uint8_t* g_ptr,
                            const uint8_t* b_ptr, int rgb_step, int rgb_stride,
                            int rgb_bit_depth, uint8_t* y_ptr, int y_stride,
                            uint8_t* u_ptr, int u_stride, uint8_t* v_ptr,
                            int v_stride, int yuv_bit_depth, int width,
                            int height,
                            const SharpYuvConversionMatrix* yuv_matrix,
                            SharpYuvTransferFunctionType transfer_type) {
  // we expand the right/bottom border if needed
  const int w = (width + 1) & ~1;
  const int h = (height + 1) & ~1;
  const int uv_w = w >> 1;
  const int uv_h = h >> 1;
  const size_t w_size = (size_t)w;
  const size_t h_size = (size_t)h;
  const size_t uv_w_size = (size_t)uv_w;
  const size_t uv_h_size = (size_t)uv_h;
  const int y_bit_depth = rgb_bit_depth + GetPrecisionShift(rgb_bit_depth);
  uint64_t prev_diff_y_sum = ~(uint64_t)0;
  int j, iter;
  size_t two_w, three_w, three_w_bytes;
  size_t three_uv_w, three_uv_w_bytes;
  size_t tmp_buffer_size, best_y_base_size, target_y_base_size;
  size_t best_rgb_y_size, best_uv_base_size, target_uv_base_size;
  size_t best_rgb_uv_size, total_nmemb, total_bytes;
  fixed_y_t* WEBP_BIDI_INDEXABLE tmp_buffer = NULL;
  fixed_y_t* WEBP_BIDI_INDEXABLE best_y_base;
  fixed_y_t* WEBP_BIDI_INDEXABLE target_y_base;
  fixed_y_t* WEBP_BIDI_INDEXABLE best_rgb_y;
  fixed_t* WEBP_BIDI_INDEXABLE best_uv_base;
  fixed_t* WEBP_BIDI_INDEXABLE target_uv_base;
  fixed_t* WEBP_BIDI_INDEXABLE best_rgb_uv;
  fixed_y_t* WEBP_BIDI_INDEXABLE best_y;
  fixed_y_t* WEBP_BIDI_INDEXABLE target_y;
  fixed_t* WEBP_BIDI_INDEXABLE best_uv;
  fixed_t* WEBP_BIDI_INDEXABLE target_uv;
  uint64_t diff_y_threshold;
  int ok;
  assert(w > 0);
  assert(h > 0);
  assert(sizeof(fixed_y_t) == sizeof(fixed_t));

  if (!SafeMulSize(w_size, 2, &two_w) || !SafeMulSize(w_size, 3, &three_w) ||
      !SafeMulSize(three_w, sizeof(*tmp_buffer), &three_w_bytes) ||
      !SafeMulSize(three_w, 2, &tmp_buffer_size) ||
      !SafeMulSize(w_size, h_size, &best_y_base_size) ||
      !SafeMulSize(uv_w_size, 3, &three_uv_w) ||
      !SafeMulSize(three_uv_w, sizeof(*best_uv), &three_uv_w_bytes) ||
      !SafeMulSize(three_uv_w, uv_h_size, &best_uv_base_size)) {
    return 0;
  }
  target_y_base_size = best_y_base_size;
  best_rgb_y_size = two_w;
  target_uv_base_size = best_uv_base_size;
  best_rgb_uv_size = three_uv_w;

  total_nmemb = 0;
  if (!SafeAddSize(total_nmemb, tmp_buffer_size, &total_nmemb) ||
      !SafeAddSize(total_nmemb, best_y_base_size, &total_nmemb) ||
      !SafeAddSize(total_nmemb, target_y_base_size, &total_nmemb) ||
      !SafeAddSize(total_nmemb, best_rgb_y_size, &total_nmemb) ||
      !SafeAddSize(total_nmemb, best_uv_base_size, &total_nmemb) ||
      !SafeAddSize(total_nmemb, target_uv_base_size, &total_nmemb) ||
      !SafeAddSize(total_nmemb, best_rgb_uv_size, &total_nmemb) ||
      !SafeMulSize(total_nmemb, sizeof(*tmp_buffer), &total_bytes)) {
    return 0;
  }
  tmp_buffer = (fixed_y_t*)SafeMalloc(1, total_bytes);
  if (tmp_buffer == NULL) {
    ok = 0;
    goto End;
  }
  diff_y_threshold = (uint64_t)3 * (uint64_t)w * (uint64_t)h;
  best_y_base = tmp_buffer + tmp_buffer_size;
  target_y_base = best_y_base + best_y_base_size;
  best_rgb_y = target_y_base + target_y_base_size;
  best_uv_base = (fixed_t*)(best_rgb_y + best_rgb_y_size);
  target_uv_base = best_uv_base + best_uv_base_size;
  best_rgb_uv = target_uv_base + target_uv_base_size;
  best_y = best_y_base;
  target_y = target_y_base;
  best_uv = best_uv_base;
  target_uv = target_uv_base;

  // Import RGB samples to W/RGB representation.
  for (j = 0; j < height; j += 2) {
    const int is_last_row = (j == height - 1);
    fixed_y_t* WEBP_BIDI_INDEXABLE const src1 = tmp_buffer;
    fixed_y_t* WEBP_BIDI_INDEXABLE const src2 = tmp_buffer + three_w;

    // prepare two rows of input
    ImportOneRow(r_ptr, g_ptr, b_ptr, rgb_step, rgb_bit_depth, width, w, src1);
    if (!is_last_row) {
      ImportOneRow(r_ptr + rgb_stride, g_ptr + rgb_stride, b_ptr + rgb_stride,
                   rgb_step, rgb_bit_depth, width, w, src2);
    } else {
      memcpy(src2, src1, three_w_bytes);
    }
    StoreGray(src1, best_y + 0, w);
    StoreGray(src2, best_y + w_size, w);

    UpdateW(src1, target_y, w, y_bit_depth, transfer_type);
    UpdateW(src2, target_y + w_size, w, y_bit_depth, transfer_type);
    UpdateChroma(src1, src2, target_uv, uv_w, y_bit_depth, transfer_type);
    memcpy(best_uv, target_uv, three_uv_w_bytes);
    best_y += two_w;
    best_uv += three_uv_w;
    target_y += two_w;
    target_uv += three_uv_w;
    if (height - j > 2) {
      r_ptr += rgb_stride;
      r_ptr += rgb_stride;
      g_ptr += rgb_stride;
      g_ptr += rgb_stride;
      b_ptr += rgb_stride;
      b_ptr += rgb_stride;
    }
  }

  // Iterate and resolve clipping conflicts.
  for (iter = 0; iter < kNumIterations; ++iter) {
    const fixed_t* WEBP_BIDI_INDEXABLE cur_uv = best_uv_base;
    const fixed_t* WEBP_BIDI_INDEXABLE prev_uv = best_uv_base;
    uint64_t diff_y_sum = 0;

    best_y = best_y_base;
    best_uv = best_uv_base;
    target_y = target_y_base;
    target_uv = target_uv_base;
    j = 0;
    do {
      fixed_y_t* WEBP_BIDI_INDEXABLE const src1 = tmp_buffer;
      fixed_y_t* WEBP_BIDI_INDEXABLE const src2 = tmp_buffer + three_w;
      {
        const fixed_t* WEBP_BIDI_INDEXABLE const next_uv =
            cur_uv + ((j < h - 2) ? three_uv_w : 0);
        InterpolateTwoRows(best_y, prev_uv, cur_uv, next_uv, w, src1, src2,
                           y_bit_depth);
        prev_uv = cur_uv;
        cur_uv = next_uv;
      }

      UpdateW(src1, best_rgb_y, w, y_bit_depth, transfer_type);
      UpdateW(src2, best_rgb_y + w_size, w, y_bit_depth, transfer_type);
      UpdateChroma(src1, src2, best_rgb_uv, uv_w, y_bit_depth, transfer_type);

      // update two rows of Y and one row of RGB
      if (two_w <= (size_t)INT_MAX) {
        diff_y_sum += SharpYuvUpdateY(target_y, best_rgb_y, best_y, (int)two_w,
                                      y_bit_depth);
      } else {
        diff_y_sum +=
            SharpYuvUpdateY(target_y, best_rgb_y, best_y, w, y_bit_depth);
        diff_y_sum += SharpYuvUpdateY(target_y + w_size, best_rgb_y + w_size,
                                      best_y + w_size, w, y_bit_depth);
      }
      if (three_uv_w <= (size_t)INT_MAX) {
        SharpYuvUpdateRGB(target_uv, best_rgb_uv, best_uv, (int)three_uv_w);
      } else {
        SharpYuvUpdateRGB(target_uv, best_rgb_uv, best_uv, uv_w);
        SharpYuvUpdateRGB(target_uv + uv_w_size, best_rgb_uv + uv_w_size,
                          best_uv + uv_w_size, uv_w);
        SharpYuvUpdateRGB(target_uv + 2 * uv_w_size,
                          best_rgb_uv + 2 * uv_w_size, best_uv + 2 * uv_w_size,
                          uv_w);
      }

      best_y += two_w;
      best_uv += three_uv_w;
      target_y += two_w;
      target_uv += three_uv_w;
      j += 2;
    } while (j < h);
    // test exit condition
    if (diff_y_sum < diff_y_threshold) break;
    if (iter > 0 && diff_y_sum > prev_diff_y_sum) break;
    prev_diff_y_sum = diff_y_sum;
  }

  // final reconstruction
  ok = ConvertWRGBToYUV(best_y_base, best_uv_base, y_ptr, y_stride, u_ptr,
                        u_stride, v_ptr, v_stride, rgb_bit_depth, yuv_bit_depth,
                        width, height, yuv_matrix);

End:
  free(tmp_buffer);
  return ok;
}

#if defined(WEBP_USE_THREAD) && !defined(_WIN32)
#include <pthread.h>  // NOLINT

#define LOCK_ACCESS                                                 \
  static pthread_mutex_t sharpyuv_lock = PTHREAD_MUTEX_INITIALIZER; \
  if (pthread_mutex_lock(&sharpyuv_lock)) return
#define UNLOCK_ACCESS_AND_RETURN                \
  do {                                          \
    (void)pthread_mutex_unlock(&sharpyuv_lock); \
    return;                                     \
  } while (0)
#else  // !(defined(WEBP_USE_THREAD) && !defined(_WIN32))
#define LOCK_ACCESS \
  do {              \
  } while (0)
#define UNLOCK_ACCESS_AND_RETURN return
#endif  // defined(WEBP_USE_THREAD) && !defined(_WIN32)

// Hidden exported init function.
// By default SharpYuvConvert calls it with SharpYuvGetCPUInfo. If needed,
// users can declare it as extern and call it with an alternate VP8CPUInfo
// function.
extern VP8CPUInfo SharpYuvGetCPUInfo;
SHARPYUV_EXTERN void SharpYuvInit(VP8CPUInfo cpu_info_func);
void SharpYuvInit(VP8CPUInfo cpu_info_func) {
  static volatile VP8CPUInfo sharpyuv_last_cpuinfo_used =
      (VP8CPUInfo)&sharpyuv_last_cpuinfo_used;
  LOCK_ACCESS;
  // Only update SharpYuvGetCPUInfo when called from external code to avoid a
  // race on reading the value in SharpYuvConvert().
  if (cpu_info_func != (VP8CPUInfo)&SharpYuvGetCPUInfo) {
    SharpYuvGetCPUInfo = cpu_info_func;
  }
  if (sharpyuv_last_cpuinfo_used == SharpYuvGetCPUInfo) {
    UNLOCK_ACCESS_AND_RETURN;
  }

  SharpYuvInitDsp();
  SharpYuvInitGammaTables();

  sharpyuv_last_cpuinfo_used = SharpYuvGetCPUInfo;
  UNLOCK_ACCESS_AND_RETURN;
}

// The exported functions below keep the __single pointers that sharpyuv.h
// declares.
int SharpYuvConvert(const void* WEBP_SINGLE r_ptr,
                    const void* WEBP_SINGLE g_ptr,
                    const void* WEBP_SINGLE b_ptr, int rgb_step, int rgb_stride,
                    int rgb_bit_depth, void* WEBP_SINGLE y_ptr, int y_stride,
                    void* WEBP_SINGLE u_ptr, int u_stride,
                    void* WEBP_SINGLE v_ptr, int v_stride, int yuv_bit_depth,
                    int width, int height,
                    const SharpYuvConversionMatrix* WEBP_SINGLE yuv_matrix) {
  SharpYuvOptions options;
  if (!SharpYuvOptionsInit(yuv_matrix, &options)) return 0;
  return SharpYuvConvertWithOptions(
      r_ptr, g_ptr, b_ptr, rgb_step, rgb_stride, rgb_bit_depth, y_ptr, y_stride,
      u_ptr, u_stride, v_ptr, v_stride, yuv_bit_depth, width, height, &options);
}

int SharpYuvOptionsInitInternal(
    const SharpYuvConversionMatrix* WEBP_SINGLE yuv_matrix,
    SharpYuvOptions* WEBP_SINGLE options, int version) {
  const int major = (version >> 24);
  const int minor = (version >> 16) & 0xff;
  if (options == NULL || yuv_matrix == NULL ||
      (major == SHARPYUV_VERSION_MAJOR && major == 0 &&
       minor != SHARPYUV_VERSION_MINOR) ||
      (major != SHARPYUV_VERSION_MAJOR)) {
    return 0;
  }
  options->yuv_matrix = yuv_matrix;
  options->transfer_type = kSharpYuvTransferFunctionBt709;
  return 1;
}

int SharpYuvConvertWithOptions(const void* WEBP_SINGLE r_ptr,
                               const void* WEBP_SINGLE g_ptr,
                               const void* WEBP_SINGLE b_ptr, int rgb_step,
                               int rgb_stride, int rgb_bit_depth,
                               void* WEBP_SINGLE y_ptr, int y_stride,
                               void* WEBP_SINGLE u_ptr, int u_stride,
                               void* WEBP_SINGLE v_ptr, int v_stride,
                               int yuv_bit_depth, int width, int height,
                               const SharpYuvOptions* WEBP_SINGLE options) {
  const SharpYuvConversionMatrix* yuv_matrix;
  SharpYuvTransferFunctionType transfer_type;
  SharpYuvConversionMatrix scaled_matrix;
  int rgb_max;
  int rgb_round;
  int yuv_max;
  int sfix;

  if (width < 1 || height < 1 || width == INT_MAX || height == INT_MAX ||
      r_ptr == NULL || g_ptr == NULL || b_ptr == NULL || y_ptr == NULL ||
      u_ptr == NULL || v_ptr == NULL || options == NULL ||
      options->yuv_matrix == NULL || (int)options->transfer_type <= 0 ||
      (int)options->transfer_type == 2 || (int)options->transfer_type == 3 ||
      options->transfer_type >= kSharpYuvTransferFunctionNum) {
    return 0;
  }
  if (rgb_bit_depth != 8 && rgb_bit_depth != 10 && rgb_bit_depth != 12 &&
      rgb_bit_depth != 16) {
    return 0;
  }
  if (yuv_bit_depth != 8 && yuv_bit_depth != 10 && yuv_bit_depth != 12) {
    return 0;
  }
  yuv_matrix = options->yuv_matrix;
  transfer_type = options->transfer_type;
  rgb_max = (1 << rgb_bit_depth) - 1;
  rgb_round = 1 << (rgb_bit_depth - 1);
  yuv_max = (1 << yuv_bit_depth) - 1;
  sfix = GetPrecisionShift(rgb_bit_depth);
  if (rgb_bit_depth > 8 && (rgb_step % 2 != 0 || rgb_stride % 2 != 0)) {
    // Step/stride should be even for uint16_t buffers.
    return 0;
  }
  {
    const size_t yuv_bytes = (yuv_bit_depth > 8) ? 2 : 1;
    const size_t uv_width = ((size_t)width + 1) / 2;
    const size_t uv_height = ((size_t)height + 1) / 2;
    const uint64_t abs_step =
        (uint64_t)((rgb_step < 0) ? -(int64_t)rgb_step : (int64_t)rgb_step);
    const uint64_t abs_stride =
        (uint64_t)((rgb_stride < 0) ? -(int64_t)rgb_stride
                                    : (int64_t)rgb_stride);
    size_t min_y_stride, min_uv_stride, min_rgb_stride, tmp_size;

    if (y_stride < 0 || u_stride < 0 || v_stride < 0 || abs_step == 0 ||
        abs_step != (size_t)abs_step || abs_stride != (size_t)abs_stride) {
      return 0;
    }
    if (!SafeMulSize((size_t)width, yuv_bytes, &min_y_stride) ||
        !SafeMulSize(uv_width, yuv_bytes, &min_uv_stride) ||
        !SafeMulSize((size_t)width, (size_t)abs_step, &min_rgb_stride)) {
      return 0;
    }
    if ((size_t)y_stride < min_y_stride || (size_t)u_stride < min_uv_stride ||
        (size_t)v_stride < min_uv_stride ||
        (size_t)abs_stride < min_rgb_stride) {
      return 0;
    }
    if (!SafeMulSize((size_t)height, (size_t)abs_stride, &tmp_size) ||
        !SafeMulSize((size_t)height, (size_t)y_stride, &tmp_size) ||
        !SafeMulSize(uv_height, (size_t)u_stride, &tmp_size) ||
        !SafeMulSize(uv_height, (size_t)v_stride, &tmp_size)) {
      return 0;
    }
  }
  if (yuv_bit_depth > 8 &&
      (y_stride % 2 != 0 || u_stride % 2 != 0 || v_stride % 2 != 0)) {
    // Stride should be even for uint16_t buffers.
    return 0;
  }
  // The address of the function pointer is used to avoid a read race.
  SharpYuvInit((VP8CPUInfo)&SharpYuvGetCPUInfo);

  // Add scaling factor to go from rgb_bit_depth to yuv_bit_depth, to the
  // rgb->yuv conversion matrix.
  if (rgb_bit_depth == yuv_bit_depth) {
    WEBP_UNSAFE_MEMCPY(&scaled_matrix, yuv_matrix, sizeof(scaled_matrix));
  } else {
    int i;
    for (i = 0; i < 3; ++i) {
      // int64_t intermediate + saturation: the matrix is caller-supplied,
      // so coeff * yuv_max can overflow int for extreme coefficients.
      scaled_matrix.rgb_to_y[i] =
          ScaleCoeff(yuv_matrix->rgb_to_y[i], yuv_max, rgb_round, rgb_max);
      scaled_matrix.rgb_to_u[i] =
          ScaleCoeff(yuv_matrix->rgb_to_u[i], yuv_max, rgb_round, rgb_max);
      scaled_matrix.rgb_to_v[i] =
          ScaleCoeff(yuv_matrix->rgb_to_v[i], yuv_max, rgb_round, rgb_max);
    }
  }
  // Also incorporate precision change scaling.
  scaled_matrix.rgb_to_y[3] = ShiftSaturated(yuv_matrix->rgb_to_y[3], sfix);
  scaled_matrix.rgb_to_u[3] = ShiftSaturated(yuv_matrix->rgb_to_u[3], sfix);
  scaled_matrix.rgb_to_v[3] = ShiftSaturated(yuv_matrix->rgb_to_v[3], sfix);

  return DoSharpArgbToYuv(
      (const uint8_t*)r_ptr, (const uint8_t*)g_ptr, (const uint8_t*)b_ptr,
      rgb_step, rgb_stride, rgb_bit_depth, (uint8_t*)y_ptr, y_stride,
      (uint8_t*)u_ptr, u_stride, (uint8_t*)v_ptr, v_stride, yuv_bit_depth,
      width, height, &scaled_matrix, transfer_type);
}

//------------------------------------------------------------------------------
