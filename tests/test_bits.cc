// Copyright 2010 Google Inc.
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
//  speed test for boolean decoder

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <vector>

// IWYU pragma: begin_keep
#include "src/utils/bit_reader_inl_utils.h"
// IWYU pragma: end_keep
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/random/random.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "gtest/gtest.h"
#include "src/utils/bit_reader_utils.h"
#include "src/utils/bit_writer_utils.h"
#include "src/utils/palette.h"
#include "src/utils/utils.h"
#include "src/webp/encode.h"
#include "src/webp/types.h"

ABSL_FLAG(int, num_tests, 10,
          "how many tests should be performed. -1=forever.");

TEST(VP8, TestBitIO) {
  absl::BitGen rnd;
  for (int n = 0; n < absl::GetFlag(FLAGS_num_tests); ++n) {
    for (int method = 0; method <= 7; ++method) {  // we generate various proba
      const int kNumBits = 20000;
      std::vector<uint8_t> probas(kNumBits);
      for (int i = 0; i < kNumBits; ++i) {
        probas[i] = (method == 0)   ? 0
                    : (method == 1) ? 255
                    : (method == 2) ? 128
                    : (method == 3) ? absl::Uniform<uint8_t>(rnd)
                    : (method == 4) ? ((i & 1) ? 0 : 255)
                                    :
                                    // alternate between low and high proba:
                        (method == 5)
                        ? ((i & 1) ? absl::Uniform<int32_t>(rnd, 0, 128)
                                   : 255 - absl::Uniform<int32_t>(rnd, 0, 128))
                    : (method == 6)
                        ? ((i & 1) ? absl::Uniform<int32_t>(rnd, 0, 64)
                                   : 255 - absl::Uniform<int32_t>(rnd, 0, 64))
                        : ((i & 1) ? absl::Uniform<int32_t>(rnd, 0, 32)
                                   : 255 - absl::Uniform<int32_t>(rnd, 0, 32));
      }
      for (int bit_method = 0; bit_method <= 3; ++bit_method) {
        std::seed_seq seq{6432};
        absl::BitGen bit_rnd(seq);
        VP8BitWriter bw;
        VP8BitWriterInit(&bw, 0);
        int bit = (bit_method == 0)   ? 0
                  : (bit_method == 1) ? 1
                                      : 0;  // value will be picked later
        for (int i = 0; i < kNumBits; ++i) {
          if (bit_method == 2) {
            bit = (i & 1);
          } else if (bit_method == 3) {
            bit = absl::Uniform<int32_t>(bit_rnd, 0, 2);
          }
          VP8PutBit(&bw, bit, probas[i]);
        }
        VP8BitWriterFinish(&bw);

        // generate a random trailing array
        const int trail_size = 12 + absl::Uniform<int32_t>(bit_rnd, 0, 2000);
        std::unique_ptr<uint8_t[]> trail(new uint8_t[trail_size]);
        for (int k = 0; k < trail_size; ++k) {
          trail[k] = absl::Uniform<int32_t>(bit_rnd, 0, 256);
        }
        CHECK(VP8BitWriterAppend(&bw, trail.get(), trail_size));

        const uint8_t* const buf = VP8BitWriterBuf(&bw);
        const size_t size = VP8BitWriterSize(&bw);
        CHECK_EQ(bw.run, 0);
        VP8BitReader br;
        CHECK(VP8InitBitReader(&br, buf, size));
        bit_rnd = absl::BitGen(seq);
        for (int i = 0; i < kNumBits; ++i) {
          if (bit_method == 2) {
            bit = (i & 1);
          } else if (bit_method == 3) {
            bit = absl::Uniform<int32_t>(bit_rnd, 0, 2);
          }
          CHECK_EQ(VP8GetBit(&br, probas[i], "bit"), bit)
              << "pos: " << i << " / " << kNumBits
              << " bit_method: " << bit_method << " method: " << method
              << " left-bytes-before-end: " << (br.buf_end - br.buf)
              << " EOF: " << br.eof;
        }
        // verify the trail
        CHECK_GE(size, trail_size);
        CHECK(!memcmp(buf + size - trail_size, trail.get(), trail_size));

        VP8BitWriterWipeOut(&bw);
      }
    }
  }
}

TEST(VP8, TestBitReading) {
  static const int kMaxProbas = 8192;      // must be a power-of-2
  static const int kBufferSize = 1 << 18;  // ditto
  std::unique_ptr<uint8_t[]> probas(new uint8_t[kMaxProbas]);
  std::unique_ptr<uint8_t[]> bits(new uint8_t[kBufferSize]);
  std::unique_ptr<uint8_t[]> num_bits(new uint8_t[kBufferSize]);
  std::mt19937 rnd(42142);
  for (int i = 0; i < kMaxProbas; ++i) {
    probas[i] = absl::Uniform<uint8_t>(rnd);
  }
  for (int i = 0; i < kBufferSize; ++i) {
    bits[i] = absl::Uniform<uint8_t>(rnd);
  }
  for (int i = 0; i < kBufferSize; ++i) {
    num_bits[i] = absl::Uniform<int32_t>(rnd, 0, 17);
  }

  VP8BitReader br;

  int64_t start = absl::ToUnixMillis(absl::Now());
  for (int N = 0; N < absl::GetFlag(FLAGS_num_tests); ++N) {
    CHECK(VP8InitBitReader(&br, bits.get(), kBufferSize));
    int32_t sum = 0;
    for (int i = 0; !br.eof; ++i) {
      sum += VP8GetSignedValue(&br, num_bits[i & (kBufferSize - 1)], "value");
    }
    if (N == 0) printf("sum1: 0x%x\n", sum);
    CHECK_EQ(sum, -0x459b9e);
  }
  double elapsed =
      static_cast<double>(absl::ToUnixMillis(absl::Now()) - start) /
      absl::GetFlag(FLAGS_num_tests);
  printf("VP8GetSignedValue() -> Elapsed : %.1lf ms per loop\n", elapsed);

  start = absl::ToUnixMillis(absl::Now());
  for (int N = 0; N < absl::GetFlag(FLAGS_num_tests); ++N) {
    CHECK(VP8InitBitReader(&br, bits.get(), kBufferSize));
    int32_t sum = 0;
    for (int i = 0; !br.eof; ++i) {
      sum += VP8GetBit(&br, probas[i & (kMaxProbas - 1)], "bits");
    }
    if (N == 0) printf("sum2: 0x%x\n", sum);
    CHECK_EQ(sum, 0x1652a7);
  }
  elapsed = static_cast<double>(absl::ToUnixMillis(absl::Now()) - start) /
            absl::GetFlag(FLAGS_num_tests);
  printf("VP8GetBit() -> Elapsed : %.1lf ms per loop\n", elapsed);
}

TEST(VP8, InitBitReaderRejects0xffStartByte) {
  VP8BitReader br;
  uint8_t buf[16] = {0xff};
  // Both short buffers (VP8LoadFinalBytes) and packed buffers (VP8LoadNewBytes)
  // must reject an initial byte of 0xff (> br.range == 254).
  EXPECT_EQ(VP8InitBitReader(&br, buf, 1), 0);
  EXPECT_EQ(VP8InitBitReader(&br, buf, sizeof(buf)), 0);
  buf[0] = 0xfe;
  EXPECT_EQ(VP8InitBitReader(&br, buf, 1), 1);
  EXPECT_EQ(VP8InitBitReader(&br, buf, sizeof(buf)), 1);
}

namespace {

#define MAX_NUM_BIT_READ 25

static const uint8_t kBuf[] = "deadbeaf";

TEST(BitReader, TestPrefetch) {
  VP8LBitReader br;
  VP8LInitBitReader(&br, kBuf, sizeof(kBuf));
  VP8LFillBitWindow(&br);
  CHECK_EQ(0x64, VP8LPrefetchBits(&br) & 0xff);
  VP8LSetBitPos(&br, br.bit_pos + 8);
  CHECK_EQ(0, br.eos);
}

TEST(BitReader, TestPrefetchBits1) {
  VP8LBitReader br;
  const size_t kBufSize = 128;
  uint8_t buf[kBufSize];
  memset(buf, 0xaa, kBufSize);
  VP8LInitBitReader(&br, buf, kBufSize);
  while (!br.eos) {
    int unsafe_reads = 32;
    while (unsafe_reads > 0) {
      CHECK_EQ(0x02, VP8LPrefetchBits(&br) & 0x03);
      VP8LSetBitPos(&br, br.bit_pos + 2);
      unsafe_reads -= 2;
    }
    VP8LFillBitWindow(&br);
  }
  CHECK_EQ(kBufSize, br.pos);
  CHECK_EQ(0, br.bit_pos);
  CHECK_EQ(1, br.eos);
  // Any extra read should be a no-op.
  VP8LReadBits(&br, 1);
  CHECK_EQ(1, br.eos);
}

TEST(BitReader, ReadOneBit) {
  VP8LBitReader br;
  const size_t kBufSize = 128;
  uint8_t buf[kBufSize];
  memset(buf, 0xaa, kBufSize);
  VP8LInitBitReader(&br, buf, kBufSize);
  while (true) {
    CHECK_EQ(0, VP8LReadBits(&br, 1));
    if (br.eos) break;
    CHECK_EQ(1, VP8LReadBits(&br, 1));
    if (br.eos) break;
  }
  EXPECT_EQ(kBufSize, br.pos);
  EXPECT_EQ(0, br.bit_pos);
  EXPECT_EQ(1, br.eos);
  // Any extra read should be a no-op.
  VP8LReadBits(&br, 1);
  EXPECT_EQ(1, br.eos);
}

TEST(BitReader, ReadSeveralBits) {
  VP8LBitReader br;
  const size_t kBufSize = 128;
  uint8_t buf[kBufSize];
  memset(buf, 0xaa, kBufSize);
  VP8LInitBitReader(&br, buf, kBufSize);
  int bits_remaining = 8 * kBufSize;
  int read_bits = 0;
  while (!br.eos) {
    if (read_bits == MAX_NUM_BIT_READ) read_bits = 0;
    VP8LReadBits(&br, read_bits);
    if (!br.eos) {
      bits_remaining -= read_bits;
      ++read_bits;
    }
  }
  EXPECT_EQ(kBufSize, br.pos);
  EXPECT_EQ(4, bits_remaining);
  EXPECT_EQ(0, br.bit_pos);
  EXPECT_EQ(1, br.eos);
  // The last (unsuccessful) read attempt corresponds to n_bits > 4.
  // After which eos flag was set. Any subsequent reads should fail too.
  VP8LReadBits(&br, 1);
  EXPECT_EQ(1, br.eos);
}

TEST(BitReader, ReadBits1) {
  VP8LBitReader br;
  VP8LInitBitReader(&br, kBuf, sizeof(kBuf));
  EXPECT_EQ(0, VP8LReadBits(&br, 0));
  EXPECT_EQ(0, VP8LReadBits(&br, 1));
  EXPECT_EQ(2, VP8LReadBits(&br, 2));
  EXPECT_EQ(4, VP8LReadBits(&br, 3));
  EXPECT_EQ(5, VP8LReadBits(&br, 4));
  EXPECT_EQ(25, VP8LReadBits(&br, 5));
  EXPECT_EQ(2, VP8LReadBits(&br, 6));
  EXPECT_EQ(35, VP8LReadBits(&br, 7));
  EXPECT_EQ(0, br.eos);
}

TEST(BitReader, ReadBits2) {
  VP8LBitReader br;
  VP8LInitBitReader(&br, kBuf, sizeof(kBuf));
  EXPECT_EQ(100, VP8LReadBits(&br, 8));
  EXPECT_EQ(24933, VP8LReadBits(&br, 16));
  EXPECT_EQ(0, br.eos);
}

TEST(BitReader, ReadBits3) {
  VP8LBitReader br;
  VP8LInitBitReader(&br, kBuf, sizeof(kBuf));
  EXPECT_EQ(6382948, VP8LReadBits(&br, 24));
  EXPECT_EQ(0, br.eos);
}

TEST(BitReader, ReadBits4) {
  VP8LBitReader br;
  const size_t kBufSize = 4096;
  uint8_t buf[kBufSize];

  for (int i = 0; i < kBufSize; ++i) buf[i] = (i * i) & 0xff;
  VP8LInitBitReader(&br, buf, kBufSize);

  for (int loop = 0; loop < 16; ++loop) {
    for (int bits = 0; bits < MAX_NUM_BIT_READ; ++bits) {
      VP8LReadBits(&br, bits);
    }
  }

  // check and discard the first 8 bits.
  CHECK_EQ(0x40, VP8LPrefetchBits(&br) & 0xff);
  VP8LSetBitPos(&br, br.bit_pos + 8);

  CHECK_EQ(0, VP8LReadBits(&br, 0));
  CHECK_EQ(1, VP8LReadBits(&br, 1));
  CHECK_EQ(0, VP8LReadBits(&br, 2));
  CHECK_EQ(6, VP8LReadBits(&br, 3));
  CHECK_EQ(3, VP8LReadBits(&br, 4));
  CHECK_EQ(9, VP8LReadBits(&br, 5));
  CHECK_EQ(51, VP8LReadBits(&br, 6));
  CHECK_EQ(2, VP8LReadBits(&br, 7));
  CHECK_EQ(145, VP8LReadBits(&br, 8));
  CHECK_EQ(76, VP8LReadBits(&br, 9));
  CHECK_EQ(524, VP8LReadBits(&br, 10));
  CHECK_EQ(512, VP8LReadBits(&br, 11));
  CHECK_EQ(304, VP8LReadBits(&br, 12));
  CHECK_EQ(294, VP8LReadBits(&br, 13));
  CHECK_EQ(6946, VP8LReadBits(&br, 14));
  CHECK_EQ(14546, VP8LReadBits(&br, 15));
  CHECK_EQ(4416, VP8LReadBits(&br, 16));

  CHECK_EQ(0, br.eos);
}

TEST(BitReader, ReadBitsError) {
  VP8LBitReader br;
  VP8LInitBitReader(&br, kBuf, sizeof(kBuf));
  CHECK_EQ(0, VP8LReadBits(&br, 25));
  CHECK_EQ(1, br.eos);
  VP8LInitBitReader(&br, kBuf, sizeof(kBuf));
  CHECK_EQ(0, br.eos);
  CHECK_EQ(25956, VP8LReadBits(&br, 16));
  VP8LBitReaderSetBuffer(&br, kBuf, 1);
  CHECK_EQ(1, br.eos);
}

TEST(BitWriter, TestBug) {
  absl::BitGen rnd;
  const size_t kNumSymbols = 1000;
  struct {
    int nb_bits;
    uint32_t value;
  } symbols[kNumSymbols];

  for (int test_case = 0; test_case <= 1; ++test_case) {
    // write symbols with large number of bits (more than 16)
    VP8LBitWriter bw;
    CHECK(VP8LBitWriterInit(&bw, 0));
    size_t total_bits = 0;
    for (int i = 0; i < kNumSymbols; ++i) {
      const int nb_bits =
          // use [15..24] bits: regression test. Don't change!
          (test_case == 0)
              ? 15 + absl::Uniform<int32_t>(rnd, 0, 10)
              // test all possible values the reader can handle (unit test)
              : 1 + absl::Uniform<int32_t>(rnd, 0, VP8L_MAX_NUM_BIT_READ);
      symbols[i].nb_bits = nb_bits;
      symbols[i].value = absl::Uniform<int32_t>(rnd, 0, 1 << nb_bits);
      total_bits += nb_bits;
      VP8LPutBits(&bw, symbols[i].value, symbols[i].nb_bits);
    }
    const uint8_t* const output = VP8LBitWriterFinish(&bw);
    const size_t output_size = VP8LBitWriterNumBytes(&bw);
    CHECK_EQ(0, bw.error);
    CHECK_EQ(output_size, (total_bits + 7) >> 3);

    // Read symbols back and check.
    VP8LBitReader br;
    VP8LInitBitReader(&br, output, output_size);
    for (int i = 0; i < kNumSymbols; ++i) {
      CHECK_EQ(VP8LReadBits(&br, symbols[i].nb_bits), symbols[i].value)
          << "Can't read " << symbols[i].nb_bits << " bits "
          << "for symbol #" << i;
    }
    VP8LBitWriterWipeOut(&bw);
    CHECK_EQ(0, br.eos);
  }
}

TEST(BitWriter, Test32BitFlush) {
  VP8LBitWriter bw;
  static constexpr uint8_t expected_correct[] = {0x11, 0x11, 0x11, 0x11, 0x22,
                                                 0x22, 0x22, 0x22, 0x33, 0x33,
                                                 0x33, 0x33, 0x44};

  ASSERT_TRUE(VP8LBitWriterInit(&bw, 16));
  constexpr uint32_t kValue1 = 0x11111111;
  constexpr uint32_t kValue2 = 0x22222222;
  constexpr uint32_t kValue3 = 0x33333333;
  constexpr uint32_t kValue4 = 0x44;
  VP8LPutBits(&bw, kValue1, 32);
  VP8LPutBits(&bw, kValue2, 32);
  VP8LPutBits(&bw, kValue3, 32);
  VP8LPutBits(&bw, kValue4, 8);

  const uint8_t* const buf = VP8LBitWriterFinish(&bw);
  const size_t size = VP8LBitWriterNumBytes(&bw);

  ASSERT_EQ(size, sizeof(expected_correct));
  ASSERT_EQ(memcmp(buf, expected_correct, size), 0);

  VP8LBitWriterWipeOut(&bw);
}

TEST(BitWriter, CloneReusedDestination) {
  VP8LBitWriter src;
  VP8LBitWriter dst;
  ASSERT_TRUE(VP8LBitWriterInit(&src, 64));
  ASSERT_TRUE(VP8LBitWriterInit(&dst, 64));

  for (int i = 0; i < 150; ++i) {
    VP8LPutBits(&src, 0x12345678u, 32);
    VP8LPutBits(&dst, 0xdeadbeefu, 32);
  }
  const size_t dst_capacity_before = dst.end - dst.buf;
  ASSERT_GE(dst_capacity_before, 1024u);
  ASSERT_GT(dst.cur - dst.buf, 512);
  ASSERT_GT(src.cur - src.buf, 512);

  ASSERT_TRUE(VP8LBitWriterClone(&src, &dst));
  EXPECT_EQ(static_cast<size_t>(dst.end - dst.buf), dst_capacity_before);
  EXPECT_EQ(dst.cur - dst.buf, src.cur - src.buf);
  EXPECT_EQ(dst.bits, src.bits);
  EXPECT_EQ(dst.used, src.used);

  const uint8_t* const src_buf = VP8LBitWriterFinish(&src);
  const uint8_t* const dst_buf = VP8LBitWriterFinish(&dst);
  const size_t src_size = VP8LBitWriterNumBytes(&src);
  const size_t dst_size = VP8LBitWriterNumBytes(&dst);
  ASSERT_EQ(src_size, dst_size);
  EXPECT_EQ(memcmp(src_buf, dst_buf, src_size), 0);

  VP8LBitWriterWipeOut(&src);
  VP8LBitWriterWipeOut(&dst);
}

TEST(BitWriter, AppendToZeroSizedBuffer) {
  VP8BitWriter bw;
  const uint8_t dummy = 'x';
  ASSERT_TRUE(VP8BitWriterInit(&bw, 0));
#ifndef NDEBUG
  EXPECT_DEATH(EXPECT_FALSE(VP8BitWriterAppend(&bw, &dummy, 0)), "");
#endif
  EXPECT_TRUE(VP8BitWriterAppend(&bw, &dummy, 1));
  ASSERT_EQ(VP8BitWriterSize(&bw), 1u);
  EXPECT_EQ(VP8BitWriterBuf(&bw)[0], dummy);
  VP8BitWriterWipeOut(&bw);
}

TEST(BitWriter, FlushBitsAtEndBoundary) {
  VP8LBitWriter bw;
  ASSERT_TRUE(VP8LBitWriterInit(&bw, 0));
  for (int i = 0; i < 300; ++i) {
    VP8LPutBits(&bw, 0x12345678u, 32);
  }
  EXPECT_EQ(bw.error, 0);
  EXPECT_NE(VP8LBitWriterFinish(&bw), nullptr);
  EXPECT_EQ(VP8LBitWriterNumBytes(&bw), 300u * 4u);
  VP8LBitWriterWipeOut(&bw);
}

TEST(Utils, SafeAllocZero) {
  EXPECT_EQ(WebPSafeMalloc(0, 1), nullptr);
  EXPECT_EQ(WebPSafeMalloc(1, 0), nullptr);
  EXPECT_EQ(WebPSafeMalloc(0, 0), nullptr);
  EXPECT_EQ(WebPSafeCalloc(0, 1), nullptr);
  EXPECT_EQ(WebPSafeCalloc(1, 0), nullptr);
  EXPECT_EQ(WebPSafeCalloc(0, 0), nullptr);
  EXPECT_EQ(WebPMalloc(0), nullptr);
}

TEST(Utils, PutLE16AndPutLE24) {
  uint8_t b[3] = {0};
  PutLE16(b, 0);
  EXPECT_EQ(GetLE16(b), 0);
  PutLE16(b, (1 << 16) - 1);
  EXPECT_EQ(GetLE16(b), (1 << 16) - 1);

  PutLE24(b, 0);
  EXPECT_EQ(GetLE24(b), 0);
  PutLE24(b, (1 << 24) - 1);
  EXPECT_EQ(GetLE24(b), (1 << 24) - 1);

#ifndef NDEBUG
  EXPECT_DEATH(PutLE16(b, -1), "");
  EXPECT_DEATH(PutLE16(b, 1 << 16), "");
  EXPECT_DEATH(PutLE24(b, -1), "");
  EXPECT_DEATH(PutLE24(b, 1 << 24), "");
#endif
}

TEST(Utils, BitsLog2FloorAndBitsCtz) {
  for (int i = 0; i < 32; ++i) {
    const uint32_t bit = 1u << i;
    EXPECT_EQ(BitsLog2Floor(bit), i);
    EXPECT_EQ(BitsCtz(bit), i);
    EXPECT_EQ(BitsLog2Floor(bit | 1u), i);
    EXPECT_EQ(BitsCtz(bit | 0x80000000u), i);
  }
  EXPECT_EQ(BitsLog2Floor(0xffffffffu), 31);
  EXPECT_EQ(BitsCtz(0xffffffffu), 0);

#ifndef NDEBUG
  EXPECT_DEATH(BitsLog2Floor(0), "");
  EXPECT_DEATH(BitsCtz(0), "");
#endif
}

TEST(Utils, MaxConstantsMatchNumericLimits) {
  EXPECT_EQ(WEBP_SIZE_MAX, std::numeric_limits<size_t>::max());
  EXPECT_EQ(WEBP_PTRDIFF_MAX, std::numeric_limits<ptrdiff_t>::max());
  EXPECT_EQ(WEBP_UINTPTR_MAX, std::numeric_limits<uintptr_t>::max());
}

TEST(Utils, CheckStride) {
  EXPECT_EQ(CheckStride(16, 4, 4), 1);
  EXPECT_EQ(CheckStride(-16, 4, 4), 1);
  EXPECT_EQ(CheckStride(15, 4, 4), 0);
  EXPECT_EQ(CheckStride(-15, 4, 4), 0);
  EXPECT_EQ(CheckStride(16, 0, 4), 0);
  EXPECT_EQ(CheckStride(16, 4, 0), 0);
  EXPECT_EQ(CheckStride(std::numeric_limits<int>::min(), 1, 1), 0);
}

TEST(Utils, CheckPlaneBounds) {
  uint8_t buf[64] = {0};

  // Valid forward and flipped (negative-stride) planes.
  EXPECT_EQ(CheckPlaneBounds(buf, 16, 4, 4, 4, sizeof(buf)), 1);
  EXPECT_EQ(CheckPlaneBounds(buf + 48, -16, 4, 4, 4, sizeof(buf)), 1);
  // Last row only requires width * step bytes, not full stride padding.
  EXPECT_EQ(CheckPlaneBounds(buf, 20, 4, 4, 4, 3 * 20 + 16), 1);
  EXPECT_EQ(CheckPlaneBounds(buf, 20, 4, 4, 4, 3 * 20 + 15), 0);

  // Invalid pointer, dimensions, stride, and buffer size.
  EXPECT_EQ(CheckPlaneBounds(nullptr, 16, 4, 4, 4, sizeof(buf)), 0);
  EXPECT_EQ(CheckPlaneBounds(buf, 16, 4, 0, 4, sizeof(buf)), 0);
  EXPECT_EQ(CheckPlaneBounds(buf, 16, 4, 4, 0, sizeof(buf)), 0);
  EXPECT_EQ(CheckPlaneBounds(buf, 16, 0, 4, 4, sizeof(buf)), 0);
  EXPECT_EQ(CheckPlaneBounds(buf, 12, 4, 4, 4, sizeof(buf)), 0);
  EXPECT_EQ(CheckPlaneBounds(buf, std::numeric_limits<int>::min(), 4, 1, 1,
                             sizeof(buf)),
            0);
  EXPECT_EQ(CheckPlaneBounds(buf, 16, 4, 4, 4, sizeof(buf) - 1), 0);

  // Address underflow / wraparound near pointer boundaries.
  const uint8_t* const low_ptr =
      reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(0x100));
  EXPECT_EQ(CheckPlaneBounds(low_ptr, -512, 4, 4, 2, 1024), 0);
  // Negative-stride row must not land on NULL (addr == row_span).
  EXPECT_EQ(CheckPlaneBounds(low_ptr, -256, 4, 4, 2, 512), 0);
  const uint8_t* const low_ptr_plus_one =
      reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(0x101));
  EXPECT_EQ(CheckPlaneBounds(low_ptr_plus_one, -256, 4, 4, 2, 512), 1);
  // Single row (row_span == 0) does not step backward.
  EXPECT_EQ(CheckPlaneBounds(low_ptr, -256, 4, 4, 1, 512), 1);
  const uint8_t* const high_ptr =
      reinterpret_cast<const uint8_t*>(WEBP_UINTPTR_MAX - 8);
  EXPECT_EQ(CheckPlaneBounds(high_ptr, 16, 4, 4, 1, 64), 0);
}

TEST(Utils, CheckMemoryBoundsElementStride) {
  uint8_t buf[64] = {0};

  // CheckMemoryBounds accepts NULL (optional / unallocated planes).
  EXPECT_EQ(CheckMemoryBounds(nullptr, 0, 4, 0, 0), 1);

  // CheckPlaneBounds with WEBP_SIZE_MAX checks unbounded byte-strided planes.
  EXPECT_EQ(CheckPlaneBounds(buf, 16, 4, 4, 4, WEBP_SIZE_MAX), 1);
  EXPECT_EQ(CheckPlaneBounds(buf, 12, 4, 4, 4, WEBP_SIZE_MAX), 0);
  // Rejects large negative-stride span (addr <= row_span on 64-bit, and
  // row_span > WEBP_PTRDIFF_MAX on 32-bit where ptrdiff_t is 32 bits).
  // Use a deterministic synthetic pointer rather than stack buffer 'buf' so
  // the test does not depend on stack placement or pointer tagging (HWASan).
  const uint8_t* const synth_ptr =
      reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(0x100000));
  EXPECT_EQ(CheckPlaneBounds(synth_ptr, -std::numeric_limits<int>::max(), 4, 2,
                             100000000, WEBP_SIZE_MAX),
            0);
#if defined(__aarch64__) || defined(_M_ARM64)
  // On AArch64 TBI platforms, top-byte tags must not bypass underflow/overflow.
  const uint8_t* const tagged_ptr = reinterpret_cast<const uint8_t*>(
      static_cast<uintptr_t>(0x0500000000001000ULL));
  EXPECT_EQ(CheckPlaneBounds(tagged_ptr, -std::numeric_limits<int>::max(), 4, 2,
                             100000000, WEBP_SIZE_MAX),
            0);
  EXPECT_EQ(CheckPlaneBounds(tagged_ptr, std::numeric_limits<int>::max(), 4, 2,
                             100000000, WEBP_SIZE_MAX),
            0);
#endif
  // Rejects large positive-stride span (exceeds buf_size on 64-bit, and
  // row_span > WEBP_PTRDIFF_MAX on 32-bit).
  EXPECT_EQ(CheckPlaneBounds(buf, std::numeric_limits<int>::max(), 4, 2,
                             100000000, 64),
            0);

  // CheckMemoryBounds takes element stride (multiplied by step).
  EXPECT_EQ(CheckMemoryBounds(buf, 4, 4, 4, 4), 1);
  EXPECT_EQ(CheckMemoryBounds(buf, 3, 4, 4, 4), 0);
  // Element stride * step overflow must be rejected.
  EXPECT_EQ(
      CheckMemoryBounds(buf, std::numeric_limits<int>::max() / 2, 4, 4, 1), 0);
  EXPECT_EQ(CheckMemoryBounds(buf, std::numeric_limits<int>::min(), 1, 1, 1),
            0);
}

TEST(Utils, WebPCopyPlane) {
  const uint8_t src[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  const uint8_t initial[8] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x11, 0x22};
  uint8_t dst[8];

  // Non-positive heights, including INT_MIN, leave dst unchanged.
  const int kNonPositiveHeights[] = {0, -1, std::numeric_limits<int>::min()};
  for (int height : kNonPositiveHeights) {
    std::memcpy(dst, initial, sizeof(dst));
    WebPCopyPlane(src, 4, dst, 4, 4, height);
    EXPECT_EQ(std::memcmp(dst, initial, sizeof(dst)), 0);
  }

  // Positive height copies only 'width' bytes per row, honoring strides.
  std::memcpy(dst, initial, sizeof(dst));
  WebPCopyPlane(src, 4, dst, 4, 3, 2);
  const uint8_t expected[8] = {1, 2, 3, 0xdd, 5, 6, 7, 0x22};
  EXPECT_EQ(std::memcmp(dst, expected, sizeof(dst)), 0);

  // Flipped (negative) strides must not advance past the start of the buffer.
  const uint8_t flipped_src[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
  uint8_t flipped_dst[12];
  std::memset(flipped_dst, 0xee, sizeof(flipped_dst));
  WebPCopyPlane(flipped_src + 8, -4, flipped_dst + 8, -4, 4, 3);
  EXPECT_EQ(std::memcmp(flipped_src, flipped_dst, sizeof(flipped_src)), 0);

  // Padded stride with tight allocation (no trailing stride padding after the
  // last row) must not advance past the end of the buffer.
  const uint8_t tight_src[12] = {1, 2, 3, 4, 0, 0, 0, 0, 5, 6, 7, 8};
  uint8_t tight_dst[12];
  std::memset(tight_dst, 0xaa, sizeof(tight_dst));
  WebPCopyPlane(tight_src, 8, tight_dst, 8, 4, 2);
  const uint8_t tight_expected[12] = {1,    2,    3, 4, 0xaa, 0xaa,
                                      0xaa, 0xaa, 5, 6, 7,    8};
  EXPECT_EQ(std::memcmp(tight_dst, tight_expected, sizeof(tight_dst)), 0);
}

TEST(BitWriter, AppendWraparoundRejected) {
  VP8BitWriter bw;
  ASSERT_TRUE(VP8BitWriterInit(&bw, 16));
  const uint8_t payload[16] = {1, 2,  3,  4,  5,  6,  7,  8,
                               9, 10, 11, 12, 13, 14, 15, 16};
  ASSERT_TRUE(VP8BitWriterAppend(&bw, payload, sizeof(payload)));
  ASSERT_EQ(VP8BitWriterSize(&bw), 16u);

  const size_t huge_size = std::numeric_limits<size_t>::max() - 8;
  EXPECT_FALSE(VP8BitWriterAppend(&bw, payload, huge_size));
  EXPECT_EQ(bw.error, 1);
  EXPECT_EQ(VP8BitWriterSize(&bw), 16u);
  EXPECT_EQ(std::memcmp(VP8BitWriterBuf(&bw), payload, sizeof(payload)), 0);
  VP8BitWriterWipeOut(&bw);

  EXPECT_FALSE(VP8BitWriterInit(&bw, std::numeric_limits<size_t>::max()));
  EXPECT_EQ(bw.error, 1);
  VP8BitWriterWipeOut(&bw);
}

TEST(BitWriter, VP8LRoundingWraparoundAndClone) {
  VP8LBitWriter bw;
  const size_t kHugeSizes[] = {
      std::numeric_limits<size_t>::max() - 1024,
      std::numeric_limits<size_t>::max() - 1023,
      std::numeric_limits<size_t>::max() - 512,
      std::numeric_limits<size_t>::max(),
  };
  for (size_t huge_size : kHugeSizes) {
    EXPECT_FALSE(VP8LBitWriterInit(&bw, huge_size));
    EXPECT_EQ(bw.error, 1);
    EXPECT_EQ(bw.buf, nullptr);
    VP8LBitWriterWipeOut(&bw);
  }

  // Cloning a zeroed (NULL-buf) writer must not pass NULL to memcpy().
  VP8LBitWriter empty;
  std::memset(&empty, 0, sizeof(empty));
  VP8LBitWriter dst;
  ASSERT_TRUE(VP8LBitWriterInit(&dst, 0));
  ASSERT_TRUE(VP8LBitWriterClone(&empty, &dst));
  EXPECT_EQ(VP8LBitWriterNumBytes(&dst), 0u);
  EXPECT_EQ(dst.error, 0);

  VP8LBitWriter src;
  ASSERT_TRUE(VP8LBitWriterInit(&src, 64));
  VP8LPutBits(&src, 0x155u, 9);
  VP8LPutBits(&src, 0x2aau, 10);
  ASSERT_TRUE(VP8LBitWriterClone(&src, &dst));
  uint8_t* const src_out = VP8LBitWriterFinish(&src);
  uint8_t* const dst_out = VP8LBitWriterFinish(&dst);
  ASSERT_NE(src_out, nullptr);
  ASSERT_NE(dst_out, nullptr);
  ASSERT_EQ(VP8LBitWriterNumBytes(&src), VP8LBitWriterNumBytes(&dst));
  EXPECT_EQ(std::memcmp(src_out, dst_out, VP8LBitWriterNumBytes(&src)), 0);

  VP8LBitWriterWipeOut(&src);
  VP8LBitWriterWipeOut(&dst);
}

TEST(BitWriter, VP8LPutBitsFlushBitsResetsStateOnError) {
  VP8LBitWriter bw;
  // Error state with a full buffer triggers the cold resize check and resets
  // bits/used without reallocating.
  ASSERT_TRUE(VP8LBitWriterInit(&bw, 64));
  const size_t initial_cap = static_cast<size_t>(bw.end - bw.buf);
  bw.cur = bw.end;
  bw.error = 1;
  bw.used = VP8L_WRITER_BITS;
  bw.bits = 0x12345678u;

  for (int i = 0; i < 64; ++i) {
    VP8LPutBits(&bw, 0xffu, 8);
    ASSERT_LT(bw.used, VP8L_WRITER_MAX_BITS);
  }
  EXPECT_EQ(bw.error, 1);
  EXPECT_EQ(static_cast<size_t>(bw.end - bw.buf), initial_cap);
  VP8LBitWriterWipeOut(&bw);

  // Error state with an unallocated buffer (buf == end == NULL) must also
  // skip resizing and reset bits/used without dereferencing NULL.
  std::memset(&bw, 0, sizeof(bw));
  bw.error = 1;
  bw.used = VP8L_WRITER_BITS;
  bw.bits = 0x12345678u;
  for (int i = 0; i < 64; ++i) {
    VP8LPutBits(&bw, 0xffu, 8);
    ASSERT_LT(bw.used, VP8L_WRITER_MAX_BITS);
  }
  EXPECT_EQ(VP8LBitWriterFinish(&bw), nullptr);
  EXPECT_EQ(bw.buf, nullptr);
  VP8LBitWriterWipeOut(&bw);
}

TEST(Utils, PaletteSortModifiedZengNoDeltaOverflow) {
  constexpr uint32_t kNumColors = 256;
  constexpr int kWidth = 1024;
  constexpr int kCheckerRows = 4250;
  constexpr int kMidColors = kNumColors - 4;  // 252
  constexpr int kHeight = kCheckerRows + kMidColors * 2 + 2 + kCheckerRows;

  uint32_t palette_in[kNumColors];
  uint32_t palette_out[kNumColors];
  for (uint32_t i = 0; i < kNumColors; ++i) {
    palette_in[i] = 0xff000000u | i;
  }

  std::vector<uint32_t> argb(static_cast<size_t>(kWidth) * kHeight);
  int y = 0;
  // Top checkerboard: highest co-occurrence pair (c0, c1).
  for (; y < kCheckerRows; ++y) {
    uint32_t* const row = argb.data() + static_cast<size_t>(y) * kWidth;
    for (int x = 0; x < kWidth; ++x) {
      row[x] = palette_in[(x ^ y) & 1];
    }
  }
  // Middle strips: each u_k touches only c0 (> kWidth edges), placed before Y.
  for (int k = 0; k < kMidColors; ++k) {
    uint32_t* const sep = argb.data() + static_cast<size_t>(y++) * kWidth;
    std::fill_n(sep, kWidth, palette_in[0]);
    uint32_t* const strip = argb.data() + static_cast<size_t>(y++) * kWidth;
    for (int x = 0; x < kWidth; ++x) {
      strip[x] = (x & 1) ? palette_in[2 + k] : palette_in[0];
    }
  }
  // Separator rows: c0 touches Y along kWidth pixels (< u_k's 2047 edges);
  // X touches only Y.
  std::fill_n(argb.data() + static_cast<size_t>(y++) * kWidth, kWidth,
              palette_in[0]);
  std::fill_n(argb.data() + static_cast<size_t>(y++) * kWidth, kWidth,
              palette_in[254]);
  // Bottom checkerboard: (Y, X) placed last at n = 255 where
  // |delta| = 254 * cooccurrence[X, Y] > INT32_MAX.
  for (; y < kHeight; ++y) {
    uint32_t* const row = argb.data() + static_cast<size_t>(y) * kWidth;
    for (int x = 0; x < kWidth; ++x) {
      row[x] = ((x ^ y) & 1) ? palette_in[255] : palette_in[254];
    }
  }

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.use_argb = 1;
  pic.width = kWidth;
  pic.height = kHeight;
  pic.argb = argb.data();
  pic.argb_stride = kWidth;

  ASSERT_TRUE(
      PaletteSort(kModifiedZeng, &pic, palette_in, kNumColors, palette_out));
  // Output must be a permutation of the 256 unique palette entries.
  bool seen[kNumColors] = {};
  for (uint32_t i = 0; i < kNumColors; ++i) {
    const uint32_t idx = palette_out[i] & 0xffu;
    ASSERT_EQ(palette_out[i], palette_in[idx]);
    EXPECT_FALSE(seen[idx]);
    seen[idx] = true;
  }
}

}  //  namespace
