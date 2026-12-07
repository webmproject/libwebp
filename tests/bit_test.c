// Copyright 2010 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// test for bit-writer
//
// Author: Skal (pascal.massimino@gmail.com)

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "src/utils/bit_writer_utils.h"

//-----------------------------------------------------------------------------
// super-simplified BitReader from libwebp-decode

typedef struct {
  const uint8_t* buf;      // next byte to be read
  const uint8_t* buf_end;  // end of read buffer
  int eof;                 // true if input is exhausted
  uint32_t range;          // current range minus 1. In [127, 254] interval.
  uint32_t value;          // current value left-shifted by 8
  int left;                // how many unused bits (negated)
} VP8BitReader;

static uint32_t VP8GetBit(VP8BitReader* const br, int prob) {
  const uint32_t split = (br->range * prob) >> 8;
  const uint32_t bit = ((br->value >> 8) > split);
  if (bit) {
    br->range -= split + 1;
    br->value -= (split + 1) << 8;
  } else {
    br->range = split;
  }
  while (br->range < 127) {
    br->value <<= 1;
    if (++br->left > 0) {
      br->eof = (br->buf >= br->buf_end);
      if (!br->eof) {
        br->value |= (*br->buf++) << br->left;
        br->left -= 8;
      }
    }
    br->range = (br->range << 1) + 1;
  }
  return bit;
}

static uint32_t VP8GetValue(VP8BitReader* const br, int bits) {
  uint32_t v = 0;
  while (bits-- > 0) v += v + VP8GetBit(br, 128);
  return v;
}

static void VP8Init(VP8BitReader* const br, const uint8_t* buf, uint32_t size) {
  br->buf = buf + 1;
  br->buf_end = buf + size;
  br->left = 0;
  br->value = buf[0] << 8;
  br->range = 255 - 1;
  br->eof = 0;
}

//-----------------------------------------------------------------------------

#define MAX_TEST1 10000

int Test1() {
  int i, last;
  VP8BitWriter bw;
  VP8BitReader br;
  size_t size;
  const uint8_t* bits;

  VP8BitWriterInit(&bw, 20);
  last = -1;
  for (i = 1; i < MAX_TEST1; ++i) {
    const int n = 1 + (i % 23);
    const int v = (i * 37) % (1 << n);
    const int p = 1 + (i % 254);
    const int b = (i / 7) & 1;
    VP8PutBits(&bw, v, n);
    VP8PutBit(&bw, b, p);
    if (!bw.error) {
      last = i;
    } else {
      break;
    }
  }
  VP8BitWriterFinish(&bw);
  bits = VP8BitWriterBuf(&bw);
  size = VP8BitWriterSize(&bw);

  VP8Init(&br, bits, size);
  for (i = 1; i <= last; ++i) {
    const int n = 1 + (i % 23);
    const int v = (i * 37) % (1 << n);
    const int p = 1 + (i % 254);
    const int b = (i / 7) & 1;
    const int read_v = VP8GetValue(&br, n);
    const int read_b = VP8GetBit(&br, p);
    if (read_v != v || read_b != b) {
      printf("Error! pos: %d / %d  val:%d / %d b:%d\n", i, last, read_v, v,
             read_b);
      return 0;
    }
  }
  free((void*)bits);
  printf("Test1: OK\n");
  return 1;
}

//-----------------------------------------------------------------------------

int main(int argc, const char* argv[]) {
  Test1();
  return 0;
}
