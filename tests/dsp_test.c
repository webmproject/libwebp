// Copyright 2010 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// test for DSP functions
//
// Author: Skal (pascal.massimino@gmail.com)

#include "src/dsp/dsp.h"

// #define DEBUG_INFO

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "src/dsp/cpu.h"

//-----------------------------------------------------------------------------

#define MAX_TEST1 10000

static int Test1() {
  int i, j;
  int16_t in[16 * 16] = {0}, out[16 * 16], dc[16];
  int err = 0;

  for (i = 1; i < MAX_TEST1; ++i) {
    for (j = 0; j < 16; ++j) {
      in[j * 16] = ((23ull * rand() >> 4) % 4096) - 2048;
    }
    VP8FTransformWHT(in, dc);
    VP8TransformWHT(dc, out);
#if defined(DEBUG_INFO)
    {
      for (j = 0; j < 4; ++j) {
        int k;
        for (k = 0; k < 4; ++k) printf("%4d ", in[(j * 4 + k) * 16]);
        printf("    ");
        for (k = 0; k < 4; ++k) printf("%4d ", out[(j * 4 + k) * 16]);
        printf("\n");
      }
      printf("-----\n");
    }
#endif
    for (j = 0; j < 16; ++j) err += (out[j * 16] != in[j * 16]);
  }
  printf("err:%d (%.2f%%)\n", err, 100. * err / 16 / MAX_TEST1);
  return (err == 0);
}

static int Test2() {
  int i;
  int16_t coeffs[16];
  int err = 0;
  uint8_t ref[4 * BPS], src[4 * BPS], src_out[4 * BPS] = {0};

  for (i = 1; i < MAX_TEST1; ++i) {
    int j;
    for (j = 0; j < 4 * BPS; ++j) {
      ref[j] = (23ull * rand() >> 6) % 256;
      src[j] = (17ull * rand() >> 6) % 256;
    }
    VP8FTransform(src, ref, coeffs);
    VP8ITransform(ref, coeffs, src_out, 0);
#if defined(DEBUG_INFO)
    {
      for (j = 0; j < 4; ++j) {
        int k;
        for (k = 0; k < 4; ++k) printf("%4d ", src[j * BPS + k]);
        printf("    ");
        for (k = 0; k < 4; ++k) printf("%4d ", src_out[j * BPS + k]);
        printf("\n");
      }
      for (j = 0; j < 4; ++j) {
        for (k = 0; k < 4; ++k) printf("%4d ", coeffs[j * 4 + k]);
        printf("\n");
      }
      printf("-----\n");
    }
#endif
    for (j = 0; j < 4; ++j) {
      int k;
      for (k = 0; k < 4; ++k) {
        err += (src[j * BPS + k] != src_out[j * BPS + k]);
      }
    }
  }
  printf("err:%d (%.2f%%)\n", err, 100. * err / 16 / MAX_TEST1);
  return (err == 0);
}

//-----------------------------------------------------------------------------

extern VP8CPUInfo VP8GetCPUInfo;

static void TestCPU() {
  // Check all calls are ok, no matter what CPUFeature we use.
  if (VP8GetCPUInfo) {
    VP8GetCPUInfo(kSSE2);
    VP8GetCPUInfo(kSSE3);
    VP8GetCPUInfo(kAVX);
    VP8GetCPUInfo(kAVX2);
    VP8GetCPUInfo(kNEON);
    VP8GetCPUInfo(kMIPS32);
    VP8GetCPUInfo(kMIPSdspR2);
  }
}

static int TestUpsampleLinePair() {
  uint8_t top_y[8] = {128, 128, 128, 128, 128, 128, 128, 128};
  uint8_t u[4] = {128, 128, 128, 128};
  uint8_t v[4] = {128, 128, 128, 128};
  uint8_t top_dst[8 * 4];
  uint8_t bot_dst[8 * 4];
  int alpha_is_last, i;
  for (alpha_is_last = 0; alpha_is_last <= 1; ++alpha_is_last) {
    const WebPUpsampleLinePairFunc upsample =
        WebPGetLinePairConverter(alpha_is_last);
    memset(top_dst, 0, sizeof(top_dst));
    memset(bot_dst, 0xa5, sizeof(bot_dst));
    // When bot_y is NULL, bot_dst must not be written even if bot_dst != NULL.
    upsample(top_y, NULL, u, v, u, v, top_dst, bot_dst, 7);
    for (i = 0; i < (int)sizeof(bot_dst); ++i) {
      if (bot_dst[i] != 0xa5) return 0;
    }
  }
  return 1;
}

//-----------------------------------------------------------------------------

int main(int argc, const char* argv[]) {
  (void)argc;
  (void)argv;
  VP8EncDspInit();
  Test1();
  Test2();
  if (!TestUpsampleLinePair()) return 1;
  TestCPU();
  return 0;
}
