// Copyright 2025 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// AVX2 variant of methods for lossless decoder
//
// Author: Vincent Rabaud (vrabaud@google.com)

#include "src/dsp/dsp.h"

#if defined(WEBP_USE_AVX2)

#include <immintrin.h>
#include <stddef.h>

#include "src/dsp/cpu.h"
#include "src/dsp/lossless.h"
#include "src/webp/format_constants.h"
#include "src/webp/types.h"

//------------------------------------------------------------------------------
// Predictor Transform

static WEBP_INLINE void Average2_m256i(const __m256i* const a0,
                                       const __m256i* const a1,
                                       __m256i* const avg) {
  // (a + b) >> 1 = ((a + b + 1) >> 1) - ((a ^ b) & 1)
  const __m256i ones = _mm256_set1_epi8(1);
  const __m256i avg1 = _mm256_avg_epu8(*a0, *a1);
  const __m256i one = _mm256_and_si256(_mm256_xor_si256(*a0, *a1), ones);
  *avg = _mm256_sub_epi8(avg1, one);
}

// Batch versions of those functions.

// Predictor0: ARGB_BLACK.
static void PredictorAdd0_AVX2(const uint32_t* in, const uint32_t* upper,
                               int num_pixels, uint32_t* WEBP_RESTRICT out) {
  int i;
  const __m256i black = _mm256_set1_epi32((int)ARGB_BLACK);
  for (i = 0; i + 8 <= num_pixels; i += 8) {
    const __m256i src = _mm256_loadu_si256((const __m256i*)&in[i]);
    const __m256i res = _mm256_add_epi8(src, black);
    _mm256_storeu_si256((__m256i*)&out[i], res);
  }
  if (i != num_pixels) {
    VP8LPredictorsAdd_SSE[0](in + i, NULL, num_pixels - i, out + i);
  }
  (void)upper;
}

// Predictor1: left.
static void PredictorAdd1_AVX2(const uint32_t* in, const uint32_t* upper,
                               int num_pixels, uint32_t* WEBP_RESTRICT out) {
  int i;
  __m256i prev = _mm256_set1_epi32((int)out[-1]);
  for (i = 0; i + 8 <= num_pixels; i += 8) {
    // h | g | f | e | d | c | b | a
    const __m256i src = _mm256_loadu_si256((const __m256i*)&in[i]);
    // g | f | e | 0 | c | b | a | 0
    const __m256i shift0 = _mm256_slli_si256(src, 4);
    // g + h | f + g | e + f | e | c + d | b + c | a + b | a
    const __m256i sum0 = _mm256_add_epi8(src, shift0);
    // e + f | e | 0 | 0 | a + b | a | 0 | 0
    const __m256i shift1 = _mm256_slli_si256(sum0, 8);
    // e + f + g + h | e + f + g | e + f | e | a + b + c + d | a + b + c | a + b
    // | a
    const __m256i sum1 = _mm256_add_epi8(sum0, shift1);
    // Add a + b + c + d to the upper lane.
    const int32_t sum_abcd = _mm256_extract_epi32(sum1, 3);
    const __m256i sum2 = _mm256_add_epi8(
        sum1,
        _mm256_set_epi32(sum_abcd, sum_abcd, sum_abcd, sum_abcd, 0, 0, 0, 0));

    const __m256i res = _mm256_add_epi8(sum2, prev);
    _mm256_storeu_si256((__m256i*)&out[i], res);
    // replicate last res output in prev.
    prev = _mm256_permutevar8x32_epi32(
        res, _mm256_set_epi32(7, 7, 7, 7, 7, 7, 7, 7));
  }
  if (i != num_pixels) {
    VP8LPredictorsAdd_SSE[1](in + i, upper + i, num_pixels - i, out + i);
  }
}

// Macro that adds 32-bit integers from IN using mod 256 arithmetic
// per 8 bit channel.
#define GENERATE_PREDICTOR_1(X, IN)                                           \
  static void PredictorAdd##X##_AVX2(const uint32_t* in,                      \
                                     const uint32_t* upper, int num_pixels,   \
                                     uint32_t* WEBP_RESTRICT out) {           \
    int i;                                                                    \
    for (i = 0; i + 8 <= num_pixels; i += 8) {                                \
      const __m256i src = _mm256_loadu_si256((const __m256i*)&in[i]);         \
      const __m256i other = _mm256_loadu_si256((const __m256i*)&(IN));        \
      const __m256i res = _mm256_add_epi8(src, other);                        \
      _mm256_storeu_si256((__m256i*)&out[i], res);                            \
    }                                                                         \
    if (i != num_pixels) {                                                    \
      VP8LPredictorsAdd_SSE[(X)](in + i, upper + i, num_pixels - i, out + i); \
    }                                                                         \
  }

// Predictor2: Top.
GENERATE_PREDICTOR_1(2, upper[i])
// Predictor3: Top-right.
GENERATE_PREDICTOR_1(3, upper[i + 1])
// Predictor4: Top-left.
GENERATE_PREDICTOR_1(4, upper[i - 1])
#undef GENERATE_PREDICTOR_1

// Due to averages with integers, values cannot be accumulated in parallel for
// predictors 5 to 7.

#define GENERATE_PREDICTOR_2(X, IN)                                           \
  static void PredictorAdd##X##_AVX2(const uint32_t* in,                      \
                                     const uint32_t* upper, int num_pixels,   \
                                     uint32_t* WEBP_RESTRICT out) {           \
    int i;                                                                    \
    for (i = 0; i + 8 <= num_pixels; i += 8) {                                \
      const __m256i Tother = _mm256_loadu_si256((const __m256i*)&(IN));       \
      const __m256i T = _mm256_loadu_si256((const __m256i*)&upper[i]);        \
      const __m256i src = _mm256_loadu_si256((const __m256i*)&in[i]);         \
      __m256i avg, res;                                                       \
      Average2_m256i(&T, &Tother, &avg);                                      \
      res = _mm256_add_epi8(avg, src);                                        \
      _mm256_storeu_si256((__m256i*)&out[i], res);                            \
    }                                                                         \
    if (i != num_pixels) {                                                    \
      VP8LPredictorsAdd_SSE[(X)](in + i, upper + i, num_pixels - i, out + i); \
    }                                                                         \
  }
// Predictor8: average TL T.
GENERATE_PREDICTOR_2(8, upper[i - 1])
// Predictor9: average T TR.
GENERATE_PREDICTOR_2(9, upper[i + 1])
#undef GENERATE_PREDICTOR_2

// Predictor10: average of (average of (L,TL), average of (T, TR)).
#define DO_PRED10(OUT)                                  \
  do {                                                  \
    __m256i avgLTL, avg;                                \
    Average2_m256i(&L, &TL, &avgLTL);                   \
    Average2_m256i(&avgTTR, &avgLTL, &avg);             \
    L = _mm256_add_epi8(avg, src);                      \
    out[i + (OUT)] = (uint32_t)_mm256_cvtsi256_si32(L); \
  } while (0)

#define DO_PRED10_SHIFT                                         \
  do {                                                          \
    /* Rotate the pre-computed values for the next iteration.*/ \
    avgTTR = _mm256_srli_si256(avgTTR, 4);                      \
    TL = _mm256_srli_si256(TL, 4);                              \
    src = _mm256_srli_si256(src, 4);                            \
  } while (0)

static void PredictorAdd10_AVX2(const uint32_t* in, const uint32_t* upper,
                                int num_pixels, uint32_t* WEBP_RESTRICT out) {
  int i, j;
  __m256i L = _mm256_setr_epi32((int)out[-1], 0, 0, 0, 0, 0, 0, 0);
  for (i = 0; i + 8 <= num_pixels; i += 8) {
    __m256i src = _mm256_loadu_si256((const __m256i*)&in[i]);
    __m256i TL = _mm256_loadu_si256((const __m256i*)&upper[i - 1]);
    const __m256i T = _mm256_loadu_si256((const __m256i*)&upper[i]);
    const __m256i TR = _mm256_loadu_si256((const __m256i*)&upper[i + 1]);
    __m256i avgTTR;
    Average2_m256i(&T, &TR, &avgTTR);
    {
      const __m256i avgTTR_bak = avgTTR;
      const __m256i TL_bak = TL;
      const __m256i src_bak = src;
      for (j = 0; j < 4; ++j) {
        DO_PRED10(j);
        DO_PRED10_SHIFT;
      }
      avgTTR = _mm256_permute2x128_si256(avgTTR_bak, avgTTR_bak, 1);
      TL = _mm256_permute2x128_si256(TL_bak, TL_bak, 1);
      src = _mm256_permute2x128_si256(src_bak, src_bak, 1);
      for (; j < 8; ++j) {
        DO_PRED10(j);
        DO_PRED10_SHIFT;
      }
    }
  }
  if (i != num_pixels) {
    VP8LPredictorsAdd_SSE[10](in + i, upper + i, num_pixels - i, out + i);
  }
}
#undef DO_PRED10
#undef DO_PRED10_SHIFT

// Predictor11: select.
#define DO_PRED11(OUT)                                                       \
  do {                                                                       \
    const __m128i TL_lo = _mm_and_si128(TL, mask32);                         \
    const __m128i src_T_lo = _mm_and_si128(src_T, mask32);                   \
    const __m128i L_plus_src = _mm_add_epi8(L, src);                         \
    const __m128i pb = _mm_sad_epu8(L, TL_lo); /* pb = sum |L-TL|*/          \
    const __m128i mask = _mm_cmpgt_epi32(pb, pa);                            \
    L = _mm_blendv_epi8(src_T_lo, L_plus_src, mask); /* (pb > pa)?L+s:T+s */ \
    out[i + (OUT)] = (uint32_t)_mm_cvtsi128_si32(L);                         \
  } while (0)

#define DO_PRED11_SHIFT                                       \
  do {                                                        \
    /* Shift the pre-computed value for the next iteration.*/ \
    src_T = _mm_srli_si128(src_T, 4);                         \
    TL = _mm_srli_si128(TL, 4);                               \
    src = _mm_srli_si128(src, 4);                             \
    pa = _mm_srli_si128(pa, 4);                               \
  } while (0)

static void PredictorAdd11_AVX2(const uint32_t* in, const uint32_t* upper,
                                int num_pixels, uint32_t* WEBP_RESTRICT out) {
  int i;
  const __m128i mask32 = _mm_setr_epi32(-1, 0, 0, 0);
  __m128i L = _mm_cvtsi32_si128((int)out[-1]);
  for (i = 0; i + 8 <= num_pixels; i += 8) {
    const __m256i T256 = _mm256_loadu_si256((const __m256i*)&upper[i]);
    const __m256i TL256 = _mm256_loadu_si256((const __m256i*)&upper[i - 1]);
    const __m256i src256 = _mm256_loadu_si256((const __m256i*)&in[i]);
    const __m256i src_T256 = _mm256_add_epi8(src256, T256);
    __m256i pa256;
    {
      // We can unpack with any value on the upper 32 bits, provided it's the
      // same on both operands (so that their sum of abs diff is zero). Here we
      // use T256.
      const __m256i T_lo = _mm256_unpacklo_epi32(T256, T256);
      const __m256i TL_lo = _mm256_unpacklo_epi32(TL256, T256);
      const __m256i T_hi = _mm256_unpackhi_epi32(T256, T256);
      const __m256i TL_hi = _mm256_unpackhi_epi32(TL256, T256);
      const __m256i s_lo = _mm256_sad_epu8(T_lo, TL_lo);
      const __m256i s_hi = _mm256_sad_epu8(T_hi, TL_hi);
      pa256 = _mm256_packs_epi32(s_lo, s_hi);  // pa = sum |T-TL|
    }
    {
      __m128i src_T = _mm256_castsi256_si128(src_T256);
      __m128i TL = _mm256_castsi256_si128(TL256);
      __m128i src = _mm256_castsi256_si128(src256);
      __m128i pa = _mm256_castsi256_si128(pa256);
      DO_PRED11(0);
      DO_PRED11_SHIFT;
      DO_PRED11(1);
      DO_PRED11_SHIFT;
      DO_PRED11(2);
      DO_PRED11_SHIFT;
      DO_PRED11(3);

      src_T = _mm256_extracti128_si256(src_T256, 1);
      TL = _mm256_extracti128_si256(TL256, 1);
      src = _mm256_extracti128_si256(src256, 1);
      pa = _mm256_extracti128_si256(pa256, 1);
      DO_PRED11(4);
      DO_PRED11_SHIFT;
      DO_PRED11(5);
      DO_PRED11_SHIFT;
      DO_PRED11(6);
      DO_PRED11_SHIFT;
      DO_PRED11(7);
    }
  }
  if (i != num_pixels) {
    VP8LPredictorsAdd_SSE[11](in + i, upper + i, num_pixels - i, out + i);
  }
}
#undef DO_PRED11
#undef DO_PRED11_SHIFT

// Predictor12: ClampedAddSubtractFull.
#define DO_PRED12(DIFF, OUT)                              \
  do {                                                    \
    const __m256i all = _mm256_add_epi16(L, (DIFF));      \
    const __m256i alls = _mm256_packus_epi16(all, all);   \
    const __m256i res = _mm256_add_epi8(src, alls);       \
    out[i + (OUT)] = (uint32_t)_mm256_cvtsi256_si32(res); \
    L = _mm256_unpacklo_epi8(res, zero);                  \
  } while (0)

#define DO_PRED12_SHIFT(DIFF, LANE)                           \
  do {                                                        \
    /* Shift the pre-computed value for the next iteration.*/ \
    if ((LANE) == 0) (DIFF) = _mm256_srli_si256(DIFF, 8);     \
    src = _mm256_srli_si256(src, 4);                          \
  } while (0)

static void PredictorAdd12_AVX2(const uint32_t* in, const uint32_t* upper,
                                int num_pixels, uint32_t* WEBP_RESTRICT out) {
  int i;
  const __m256i zero = _mm256_setzero_si256();
  const __m256i L8 = _mm256_setr_epi32((int)out[-1], 0, 0, 0, 0, 0, 0, 0);
  __m256i L = _mm256_unpacklo_epi8(L8, zero);
  for (i = 0; i + 8 <= num_pixels; i += 8) {
    // Load 8 pixels at a time.
    __m256i src = _mm256_loadu_si256((const __m256i*)&in[i]);
    const __m256i T = _mm256_loadu_si256((const __m256i*)&upper[i]);
    const __m256i T_lo = _mm256_unpacklo_epi8(T, zero);
    const __m256i T_hi = _mm256_unpackhi_epi8(T, zero);
    const __m256i TL = _mm256_loadu_si256((const __m256i*)&upper[i - 1]);
    const __m256i TL_lo = _mm256_unpacklo_epi8(TL, zero);
    const __m256i TL_hi = _mm256_unpackhi_epi8(TL, zero);
    __m256i diff_lo = _mm256_sub_epi16(T_lo, TL_lo);
    __m256i diff_hi = _mm256_sub_epi16(T_hi, TL_hi);
    const __m256i diff_lo_bak = diff_lo;
    const __m256i diff_hi_bak = diff_hi;
    const __m256i src_bak = src;
    DO_PRED12(diff_lo, 0);
    DO_PRED12_SHIFT(diff_lo, 0);
    DO_PRED12(diff_lo, 1);
    DO_PRED12_SHIFT(diff_lo, 1);
    DO_PRED12(diff_hi, 2);
    DO_PRED12_SHIFT(diff_hi, 0);
    DO_PRED12(diff_hi, 3);

    // Process the upper lane.
    diff_lo = _mm256_permute2x128_si256(diff_lo_bak, diff_lo_bak, 1);
    diff_hi = _mm256_permute2x128_si256(diff_hi_bak, diff_hi_bak, 1);
    src = _mm256_permute2x128_si256(src_bak, src_bak, 1);

    DO_PRED12(diff_lo, 4);
    DO_PRED12_SHIFT(diff_lo, 0);
    DO_PRED12(diff_lo, 5);
    DO_PRED12_SHIFT(diff_lo, 1);
    DO_PRED12(diff_hi, 6);
    DO_PRED12_SHIFT(diff_hi, 0);
    DO_PRED12(diff_hi, 7);
  }
  if (i != num_pixels) {
    VP8LPredictorsAdd_SSE[12](in + i, upper + i, num_pixels - i, out + i);
  }
}
#undef DO_PRED12
#undef DO_PRED12_SHIFT

// Due to averages with integers, values cannot be accumulated in parallel for
// predictors 13.

//------------------------------------------------------------------------------
// Subtract-Green Transform

static void AddGreenToBlueAndRed_AVX2(const uint32_t* const src, int num_pixels,
                                      uint32_t* dst) {
  int i;
  const __m256i kCstShuffle = _mm256_set_epi8(
      -1, 29, -1, 29, -1, 25, -1, 25, -1, 21, -1, 21, -1, 17, -1, 17, -1, 13,
      -1, 13, -1, 9, -1, 9, -1, 5, -1, 5, -1, 1, -1, 1);
  for (i = 0; i + 16 <= num_pixels; i += 16) {
    const __m256i in0 = _mm256_loadu_si256((const __m256i*)&src[i]);
    const __m256i in1 = _mm256_loadu_si256((const __m256i*)&src[i + 8]);
    const __m256i g0 = _mm256_shuffle_epi8(in0, kCstShuffle);
    const __m256i g1 = _mm256_shuffle_epi8(in1, kCstShuffle);
    _mm256_storeu_si256((__m256i*)&dst[i], _mm256_add_epi8(in0, g0));
    _mm256_storeu_si256((__m256i*)&dst[i + 8], _mm256_add_epi8(in1, g1));
  }
  for (; i + 8 <= num_pixels; i += 8) {
    const __m256i in = _mm256_loadu_si256((const __m256i*)&src[i]);  // argb
    const __m256i in_0g0g = _mm256_shuffle_epi8(in, kCstShuffle);    // 0g0g
    const __m256i out = _mm256_add_epi8(in, in_0g0g);
    _mm256_storeu_si256((__m256i*)&dst[i], out);
  }
  // fallthrough and finish off with SSE.
  if (i != num_pixels) {
    VP8LAddGreenToBlueAndRed_SSE(src + i, num_pixels - i, dst + i);
  }
}

//------------------------------------------------------------------------------
// Color Transform

static void TransformColorInverse_AVX2(const VP8LMultipliers* const m,
                                       const uint32_t* const src,
                                       int num_pixels, uint32_t* dst) {
// sign-extended multiplying constants, pre-shifted by 5.
#define CST(X) (((int16_t)(m->X << 8)) >> 5)  // sign-extend
  const __m256i mults_rb = _mm256_set1_epi32(
      (int)((uint32_t)CST(green_to_red) << 16 | (CST(green_to_blue) & 0xffff)));
  const __m256i mults_b2 = _mm256_set1_epi32(CST(red_to_blue));
#undef CST
  const __m256i mask_ag = _mm256_set1_epi32((int)0xff00ff00);
  const __m256i perm1 = _mm256_setr_epi8(
      -1, 1, -1, 1, -1, 5, -1, 5, -1, 9, -1, 9, -1, 13, -1, 13, -1, 17, -1, 17,
      -1, 21, -1, 21, -1, 25, -1, 25, -1, 29, -1, 29);
  const __m256i perm2 = _mm256_setr_epi8(
      -1, 2, -1, -1, -1, 6, -1, -1, -1, 10, -1, -1, -1, 14, -1, -1, -1, 18, -1,
      -1, -1, 22, -1, -1, -1, 26, -1, -1, -1, 30, -1, -1);
  int i;
  for (i = 0; i + 16 <= num_pixels; i += 16) {
    const __m256i A0 = _mm256_loadu_si256((const __m256i*)(src + i));
    const __m256i A1 = _mm256_loadu_si256((const __m256i*)(src + i + 8));
    const __m256i B0 = _mm256_shuffle_epi8(A0, perm1);  // argb -> g0g0
    const __m256i B1 = _mm256_shuffle_epi8(A1, perm1);
    const __m256i C0 = _mm256_mulhi_epi16(B0, mults_rb);
    const __m256i C1 = _mm256_mulhi_epi16(B1, mults_rb);
    const __m256i D0 = _mm256_add_epi8(A0, C0);
    const __m256i D1 = _mm256_add_epi8(A1, C1);
    const __m256i E0 = _mm256_shuffle_epi8(D0, perm2);
    const __m256i E1 = _mm256_shuffle_epi8(D1, perm2);
    const __m256i F0 = _mm256_mulhi_epi16(E0, mults_b2);
    const __m256i F1 = _mm256_mulhi_epi16(E1, mults_b2);
    const __m256i G0 = _mm256_add_epi8(D0, F0);
    const __m256i G1 = _mm256_add_epi8(D1, F1);
    const __m256i out0 = _mm256_blendv_epi8(G0, A0, mask_ag);
    const __m256i out1 = _mm256_blendv_epi8(G1, A1, mask_ag);
    _mm256_storeu_si256((__m256i*)&dst[i], out0);
    _mm256_storeu_si256((__m256i*)&dst[i + 8], out1);
  }
  for (; i + 8 <= num_pixels; i += 8) {
    const __m256i A = _mm256_loadu_si256((const __m256i*)(src + i));
    const __m256i B = _mm256_shuffle_epi8(A, perm1);  // argb -> g0g0
    const __m256i C = _mm256_mulhi_epi16(B, mults_rb);
    const __m256i D = _mm256_add_epi8(A, C);
    const __m256i E = _mm256_shuffle_epi8(D, perm2);
    const __m256i F = _mm256_mulhi_epi16(E, mults_b2);
    const __m256i G = _mm256_add_epi8(D, F);
    const __m256i out = _mm256_blendv_epi8(G, A, mask_ag);
    _mm256_storeu_si256((__m256i*)&dst[i], out);
  }
  // Fall-back to SSE-version for left-overs.
  if (i != num_pixels) {
    VP8LTransformColorInverse_SSE(m, src + i, num_pixels - i, dst + i);
  }
}

//------------------------------------------------------------------------------
// Color-space conversion functions

// After shuffling each 128-bit lane from 16 BGRA bytes (4 pixels) to 12 RGB
// bytes (three 32-bit ints), each 256-bit register holds six valid 32-bit ints
// at indices (0, 1, 2, 4, 5, 6). Pack and rotate them by 2 ints per register so
// they can be blended with the same 0xc0/0xf0/0xfc masks as in SSE4.1.
#define ARGB_TO_RGB_AVX2                                                  \
  do {                                                                    \
    const __m256i perm0 = _mm256_setr_epi32(0, 1, 2, 4, 5, 6, -1, -1);    \
    const __m256i perm1 = _mm256_setr_epi32(2, 4, 5, 6, -1, -1, 0, 1);    \
    const __m256i perm2 = _mm256_setr_epi32(5, 6, -1, -1, 0, 1, 2, 4);    \
    const __m256i perm3 = _mm256_setr_epi32(-1, -1, 0, 1, 2, 4, 5, 6);    \
    while (num_pixels >= 32) {                                            \
      const __m256i in0 = _mm256_loadu_si256((const __m256i*)(src + 0));  \
      const __m256i in1 = _mm256_loadu_si256((const __m256i*)(src + 8));  \
      const __m256i in2 = _mm256_loadu_si256((const __m256i*)(src + 16)); \
      const __m256i in3 = _mm256_loadu_si256((const __m256i*)(src + 24)); \
      const __m256i a0 = _mm256_shuffle_epi8(in0, shuf);                  \
      const __m256i a1 = _mm256_shuffle_epi8(in1, shuf);                  \
      const __m256i a2 = _mm256_shuffle_epi8(in2, shuf);                  \
      const __m256i a3 = _mm256_shuffle_epi8(in3, shuf);                  \
      const __m256i b0 = _mm256_permutevar8x32_epi32(a0, perm0);          \
      const __m256i b1 = _mm256_permutevar8x32_epi32(a1, perm1);          \
      const __m256i b2 = _mm256_permutevar8x32_epi32(a2, perm2);          \
      const __m256i b3 = _mm256_permutevar8x32_epi32(a3, perm3);          \
      const __m256i c0 = _mm256_blend_epi32(b0, b1, 0xc0);                \
      const __m256i c1 = _mm256_blend_epi32(b1, b2, 0xf0);                \
      const __m256i c2 = _mm256_blend_epi32(b2, b3, 0xfc);                \
      _mm256_storeu_si256((__m256i*)(dst + 0), c0);                       \
      _mm256_storeu_si256((__m256i*)(dst + 32), c1);                      \
      _mm256_storeu_si256((__m256i*)(dst + 64), c2);                      \
      src += 32;                                                          \
      dst += 96;                                                          \
      num_pixels -= 32;                                                   \
    }                                                                     \
  } while (0)

static void ConvertBGRAToRGB_AVX2(const uint32_t* WEBP_RESTRICT src,
                                  int num_pixels, uint8_t* WEBP_RESTRICT dst) {
  const __m256i shuf =
      _mm256_setr_epi8(2, 1, 0, 6, 5, 4, 10, 9, 8, 14, 13, 12, -1, -1, -1, -1,
                       2, 1, 0, 6, 5, 4, 10, 9, 8, 14, 13, 12, -1, -1, -1, -1);

  ARGB_TO_RGB_AVX2;

  // left-overs
  if (num_pixels > 0) {
    VP8LConvertBGRAToRGB_SSE(src, num_pixels, dst);
  }
}

static void ConvertBGRAToBGR_AVX2(const uint32_t* WEBP_RESTRICT src,
                                  int num_pixels, uint8_t* WEBP_RESTRICT dst) {
  const __m256i shuf =
      _mm256_setr_epi8(0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1,
                       0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1);

  ARGB_TO_RGB_AVX2;

  // left-overs
  if (num_pixels > 0) {
    VP8LConvertBGRAToBGR_SSE(src, num_pixels, dst);
  }
}

#undef ARGB_TO_RGB_AVX2

static void ConvertBGRAToRGBA_AVX2(const uint32_t* WEBP_RESTRICT src,
                                   int num_pixels, uint8_t* WEBP_RESTRICT dst) {
  while (num_pixels >= 8) {
    const __m256i A = _mm256_loadu_si256((const __m256i*)src);
    const __m256i B = _mm256_shuffle_epi8(
        A,
        _mm256_set_epi8(15, 12, 13, 14, 11, 8, 9, 10, 7, 4, 5, 6, 3, 0, 1, 2,
                        15, 12, 13, 14, 11, 8, 9, 10, 7, 4, 5, 6, 3, 0, 1, 2));
    _mm256_storeu_si256((__m256i*)dst, B);
    src += 8;
    dst += 32;
    num_pixels -= 8;
  }
  // left-overs
  if (num_pixels > 0) {
    VP8LConvertBGRAToRGBA_SSE(src, num_pixels, dst);
  }
}

//------------------------------------------------------------------------------
// Entry point

extern void VP8LDspInitAVX2(void);

WEBP_TSAN_IGNORE_FUNCTION void VP8LDspInitAVX2(void) {
  VP8LPredictorsAdd[0] = PredictorAdd0_AVX2;
  VP8LPredictorsAdd[1] = PredictorAdd1_AVX2;
  VP8LPredictorsAdd[2] = PredictorAdd2_AVX2;
  VP8LPredictorsAdd[3] = PredictorAdd3_AVX2;
  VP8LPredictorsAdd[4] = PredictorAdd4_AVX2;
  VP8LPredictorsAdd[8] = PredictorAdd8_AVX2;
  VP8LPredictorsAdd[9] = PredictorAdd9_AVX2;
  VP8LPredictorsAdd[10] = PredictorAdd10_AVX2;
  VP8LPredictorsAdd[11] = PredictorAdd11_AVX2;
  VP8LPredictorsAdd[12] = PredictorAdd12_AVX2;

  VP8LAddGreenToBlueAndRed = AddGreenToBlueAndRed_AVX2;
  VP8LTransformColorInverse = TransformColorInverse_AVX2;
  VP8LConvertBGRAToRGB = ConvertBGRAToRGB_AVX2;
  VP8LConvertBGRAToRGBA = ConvertBGRAToRGBA_AVX2;
  VP8LConvertBGRAToBGR = ConvertBGRAToBGR_AVX2;
}

#else  // !WEBP_USE_AVX2

WEBP_DSP_INIT_STUB(VP8LDspInitAVX2)

#endif  // WEBP_USE_AVX2
