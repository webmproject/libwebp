// Copyright 2014 Google Inc.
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
//  Test and time some dsp functions

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "absl/crc/crc32c.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/random/random.h"
#include "absl/strings/str_cat.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "gtest/gtest.h"
#include "src/dec/common_dec.h"
#include "src/dsp/cpu.h"
#include "src/dsp/dsp.h"
#include "src/dsp/lossless.h"
#include "src/dsp/lossless_common.h"
#include "src/enc/cost_enc.h"
#include "src/enc/vp8i_enc.h"
#include "src/webp/encode.h"
#include "tests/test_utils.h"

using std::vector;

ABSL_FLAG(int, num_tests, 100, "number of test loops to perform.");

namespace {

class DspTest : public ::testing::TestWithParam<VP8CPUInfo> {
  void SetUp() override {
    VP8GetCPUInfo = GetParam();
    VP8DspInit();
    VP8EncDspInit();
    VP8EncDspCostInit();
    WebPInitAlphaProcessing();
    VP8LEncDspInit();
    WebPInitConvertARGBToYUV();
  }
};

void TestIntraPred(const char name[], VP8PredFunc pred_funcs[], int num_funcs,
                   const char* const signatures[], int num_pixels_per_test) {
  std::mt19937 rnd(301);
  uint8_t src[17 * BPS], ref_src[17 * BPS];
  for (int i = 0; i < 17 * BPS; ++i) {
    ref_src[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  const int kNumTests = static_cast<int>(1.e8 / num_pixels_per_test);

  for (int k = 0; k < num_funcs; ++k) {
    memcpy(src, ref_src, sizeof(src));
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
      pred_funcs[k](src + BPS + 1);
    }
    const uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
    const std::string crc = GetCRC32C(src);
    LOG(INFO) << "Mode " << name << "[" << k << "]: " << elapsed_time
              << " ms     CRC32C: " << crc;
    EXPECT_EQ(signatures[k], crc);
  }
}

void TestEncIntraPred4(const char name[], VP8Intra4Preds pred_func,
                       const char signature[], int num_pixels_per_test) {
  std::mt19937 rnd(301);
  // Left samples are top[-5 .. -2], top_left is top[-1], top are
  // located at top[0..3], and top right is top[4..7] = 13 pixels. Note
  // VP8EncIterator::i4_top_ is 20 bytes (i4_boundary_[37] + 17), 16 bytes are
  // filled, see VP8IteratorStartI4(). This should be kept in sync with those
  // variables and function, 16 simplifies the load in SIMD.
  uint8_t boundary[16];
  for (int i = 0; i < sizeof(boundary); ++i) {
    boundary[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  // offsets in the encoder assume luma16 and chroma blocks precede luma4.
  uint8_t src[56 * BPS];
  for (int i = 0; i < sizeof(src); ++i) {
    src[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  const int kNumTests = static_cast<int>(1.e8 / num_pixels_per_test);

  const uint64_t start_time = absl::ToUnixMillis(absl::Now());
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    pred_func(src, boundary + 5);
  }
  const uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
  const std::string crc = GetCRC32C(src);
  LOG(INFO) << "Mode " << name << "[0]: " << elapsed_time
            << " ms     CRC32C: " << crc;
  EXPECT_EQ(signature, crc);
}

const int kAlignCst = 15;

uint8_t* DoAlign(uint8_t* mem) {
  return reinterpret_cast<uint8_t*>(
      reinterpret_cast<uintptr_t>(mem + kAlignCst) & ~kAlignCst);
}

void TestEncIntraPred(const char name[], VP8IntraPreds pred_func,
                      const char* const signatures[4],
                      int num_pixels_per_test) {
  std::mt19937 rnd(301);
  int src_size, left_size, top_size;
  if (pred_func == VP8EncPredLuma16) {
    src_size = 32 * BPS;
    left_size = top_size = 16;
  } else {
    ASSERT_EQ(pred_func, VP8EncPredChroma8);
    // offsets in the encoder assume luma16 blocks precede chroma.
    src_size = 48 * BPS;
    left_size = 32;
    top_size = 24;
  }

  std::unique_ptr<uint8_t[]> left_mem(new uint8_t[left_size + 1 + kAlignCst]);
  std::unique_ptr<uint8_t[]> top_mem(new uint8_t[top_size + kAlignCst]);
  uint8_t* const left = DoAlign(left_mem.get() + 1);
  uint8_t* const top = DoAlign(top_mem.get());
  std::unique_ptr<uint8_t[]> src(new uint8_t[src_size]);
  std::unique_ptr<uint8_t[]> ref_src(new uint8_t[src_size]);

  for (int i = 0; i < src_size; ++i) {
    ref_src[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  for (int i = 0; i < top_size; ++i) {
    top[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  for (int i = -1; i < left_size; ++i) {
    left[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  const uint8_t* boundary[4][2] = {
      {left, top}, {left, NULL}, {NULL, top}, {NULL, NULL}};
  const int kNumTests = static_cast<int>(1.e8 / num_pixels_per_test);
  for (int k = 0; k < 4; ++k) {
    memcpy(src.get(), ref_src.get(), src_size);
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
      pred_func(src.get(), boundary[k][0], boundary[k][1]);
    }
    const uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
    const std::string crc = GetCRC32C(src, src_size);
    LOG(INFO) << "Mode " << name << "[" << k << "]: " << elapsed_time
              << " ms     CRC32C: " << crc;
    EXPECT_EQ(signatures[k], crc);
  }
}

void TestSetResidual(int expected_checksum, int kNumTests) {
  std::mt19937 rnd(301);
  const int kNumLoops = 2000;
  int checksum = 0;
  uint64_t elapsed_time = 0;
  for (int k = 0; k < kNumTests; ++k) {
    int16_t block[16];
    for (int n = 0; n < 16; ++n) {
      block[n] = (absl::Uniform<int32_t>(rnd, 0, 16) < n)
                     ? 0
                     : absl::Uniform<int32_t>(rnd, 0, 65536) - 32768;
    }
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    VP8Residual res;
    res.first = k & 1;
    if (res.first) block[0] = 0;
    for (int num_tests = 0; num_tests < kNumLoops; ++num_tests) {
      VP8SetResidualCoeffs(block, &res);
    }
    elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
    checksum += res.last;
  }
  LOG(INFO) << "VP8SetResidualCoeffs: checksum = " << checksum
            << "   elapsed = " << elapsed_time << " ms.";
  EXPECT_EQ(expected_checksum, checksum);
}

void TestGetResidualCost(uint32_t expected_checksum, int kNumTests) {
  std::mt19937 rnd(301);
  const int kNumLoops = 2000;
  uint32_t checksum = 0;
  uint64_t elapsed_time = 0;
  VP8Residual res;
  // set up some fake costs values
  uint16_t local_costs[MAX_VARIABLE_LEVEL + 1];
  const uint16_t*(cost_map[16])[NUM_CTX];
  for (int i = 0; i < std::size(local_costs); ++i) {
    local_costs[i] = absl::Uniform<int32_t>(rnd, 0, 30);
  }
  for (int i = 0; i < 16; ++i) {
    for (int ctx = 0; ctx < NUM_CTX; ++ctx) {
      cost_map[i][ctx] = local_costs;
    }
  }
  res.prob = const_cast<ProbaArray*>(&VP8CoeffsProba0[0][0]);
  res.costs = cost_map;
  res.stats = NULL;
  res.coeff_type = 0;
  for (int k = 0; k < kNumTests; ++k) {
    int16_t block[16];
    res.first = k & 1;
    for (int n = res.first; n < 16; ++n) {
      block[n] = (absl::Uniform<int32_t>(rnd, 0, 16) < n)
                     ? 0
                     : absl::Uniform<int32_t>(rnd, 0, MAX_LEVEL);
      if (absl::Uniform<int32_t>(rnd, 0, 2)) block[n] = -block[n];
    }
    if (res.first) block[0] = 0;

    VP8SetResidualCoeffs(block, &res);
    int cost;
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int num_tests = 0; num_tests < kNumLoops; ++num_tests) {
      cost = VP8GetResidualCost(0, &res);
      cost += VP8GetResidualCost(1, &res);
      cost += VP8GetResidualCost(2, &res);
    }
    elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
    checksum += cost;
  }
  LOG(INFO) << "VP8SetResidualCoeffs: checksum = " << checksum
            << "   elapsed = " << elapsed_time << " ms.";
  EXPECT_EQ(expected_checksum, checksum);
}

}  //  namespace

TEST_P(DspTest, TestApplyAlpha) {
  std::mt19937 rnd(301);
  uint64_t elapsed_time = 0;
  const int h = 597;
  const int kMinW = 2000, kMaxW = 2048;  // we test all values systematically
  int test_type = 0;                     // 0=with alpha, 1=without (all 0xff)
  std::unique_ptr<uint32_t[]> base_data(new uint32_t[kMaxW * h]);
  for (int i = 0; i < kMaxW * h; ++i) {
    base_data[i] =
        absl::Uniform<int32_t>(rnd, 0, 1u << 24) |
        (static_cast<uint32_t>(absl::Uniform<int32_t>(rnd, 0, 256)) << 24);
  }
  uint64_t crc = 0x54267421af53f317ull;
  for (test_type = 0; test_type <= 1; ++test_type) {
    for (int w = kMinW; w <= kMaxW; ++w) {
      std::unique_ptr<uint32_t[]> data(new uint32_t[w * h]);
      // jitter things a bit
      const int offset = absl::Uniform<int32_t>(rnd, 0, kMaxW - w);
      if (test_type == 1) {
        memcpy(&data[0], &base_data[offset], w * h * sizeof(data[0]));
      } else {
        for (int k = 0; k < w * h; ++k) {
          data[k] = base_data[k + offset] | 0xff000000u;
        }
      }
      const uint64_t start_time = absl::ToUnixMillis(absl::Now());
      uint8_t* const rgba = reinterpret_cast<uint8_t*>(data.get());
      WebPApplyAlphaMultiply(rgba, 0, w, h, w);
      WebPApplyAlphaMultiply(rgba, 1, w, h, w);
      elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
      for (int k = 0; k < w * h; ++k) {
        crc ^= data[k] * ((0x73 * crc) >> 17);
      }
    }
  }
  LOG(INFO) << "Elapsed time: " << elapsed_time << "ms.";
  EXPECT_EQ(0x207165c6d393791dull, crc);
}

TEST_P(DspTest, TestMultRow) {
  const int H = 256;
  const int kMinW = 256, kMaxW = 512 + 48;
  const size_t bps = kMaxW + 13;  // max line stride
  std::unique_ptr<uint8_t[]> data(new uint8_t[H * bps]);
  std::unique_ptr<uint8_t[]> alpha(new uint8_t[H * bps]);
  for (bool inverse : {false, true}) {
    uint64_t elapsed_time = 0;
    absl::crc32c_t crc{0};
    for (int N = 0; N < absl::GetFlag(FLAGS_num_tests) / 20; ++N) {
      for (int w = kMaxW; w >= kMinW; --w) {
        for (int y = 0; y < H; ++y) {
          for (int x = 0; x < w; ++x) {
            data[y * w + x] = (w - 1 - x) & 0xff;
            alpha[y * w + x] = y;
          }
        }
        const uint64_t start_time = absl::ToUnixMillis(absl::Now());
        for (int y = 0; y < H; ++y) {
          WebPMultRow(&data[y * w], &alpha[y * w], w, inverse);
        }
        elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
        for (int y = 0; y < H; ++y) {
          crc = ExtendCRC32C(crc, &data[y * w], kMaxW * sizeof(data[0]));
        }
      }
    }
    LOG(INFO) << "WebPMultRow(" << (inverse ? "inverse" : "forward")
              << "): Elapsed time " << elapsed_time << "ms.";
    static const char* const kSignatures[] = {"49880849", "a018d243"};
    EXPECT_EQ(kSignatures[inverse], absl::StrCat(crc));
  }
}

TEST_P(DspTest, TestMultARGBRow) {
  const int H = 256;
  const int kMinW = 128, kMaxW = 128 + 32;  // we test all values systematically
  const int bps = kMaxW + 7;                // max line stride
  std::unique_ptr<uint32_t[]> data(new uint32_t[bps * H]);
  for (bool inverse : {false, true}) {
    uint64_t elapsed_time = 0;
    absl::crc32c_t crc{0};
    for (int N = 0; N < absl::GetFlag(FLAGS_num_tests) / 10; ++N) {
      for (int w = kMaxW; w >= kMinW; --w) {
        for (int y = 0; y < H; ++y) {
          for (int x = 0, k = 0; x < w; ++x) {
            const uint32_t alpha = (w - 1 - x) & 0xff;
            data[y * w + x] =
                (alpha << 24) | (k << 16) | ((k + 1) << 8) | ((k + 2) << 0);
            k += 3;
          }
        }
        const uint64_t start_time = absl::ToUnixMillis(absl::Now());
        for (int y = 0; y < H; ++y) {
          WebPMultARGBRow(&data[y * w], w, inverse);
        }
        elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
        for (int y = 0; y < H; ++y) {
          crc = ExtendCRC32C(crc, &data[y * w], w * sizeof(data[0]));
        }
      }
    }
    LOG(INFO) << "WebPMultARGBRow(" << (inverse ? "inverse" : "forward")
              << "): Elapsed time " << elapsed_time << "ms.";
    static const char* const kSignatures[] = {"7b5ccdbc", "85c3c1d2"};
    EXPECT_EQ(kSignatures[inverse], absl::StrCat(crc));
  }
}

TEST_P(DspTest, TestDispatchAlpha) {
  absl::crc32c_t crc{0};
  std::mt19937 rnd(301);
  uint64_t elapsed_time = 0;
  const int h = 1023;
  const int kMinW = 2000, kMaxW = 2043;  // we test all values systematically
  const int bps = 2043;                  // max line stride
  const int kNumTests = 10;
  std::unique_ptr<uint32_t[]> data(new uint32_t[bps * h]);
  std::unique_ptr<uint8_t[]> alpha(new uint8_t[bps * h]);
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    for (int i = 0; i < bps * h; ++i) {
      data[i] = absl::Uniform<int32_t>(rnd, 0, 1 << 24) << 8;
      alpha[i] = absl::Uniform<int32_t>(rnd, 0, 256);
    }
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int w = kMinW; w <= kMaxW; ++w) {
      WebPDispatchAlpha(&alpha[0], bps, w, h,
                        reinterpret_cast<uint8_t*>(&data[0]),
                        bps * sizeof(data[0]));
    }
    elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
    crc = ExtendCRC32C(crc, &data[0], bps * h * sizeof(data[0]));
  }
  LOG(INFO) << "WebPDispatchAlpha: Elapsed time " << elapsed_time << "ms.";
  EXPECT_EQ("d18e58a5", absl::StrCat(crc));
  for (int i = 0; i < bps * h; ++i) {
    CHECK_EQ(data[i] & 0xff, alpha[i]);
  }
}

// Test that we detect all non-0xff position. Not really a speed-related
// test, but it's handy to keep it around here, near TestDispatchAlpha().
TEST_P(DspTest, TestDispatchAlphaReturnValue) {
  // needs to be larger than spans in SSE2 (or AVX2) implementation, so that we
  // test both the optimized loop and the left-overs.
  const int kSize = 32 + 15;
  // WebPDispatchAlpha assumes the last 3 bytes after the last alpha value are
  // not addressable. Hence the '- 3' in the rgba[] size below.
  uint8_t alpha[kSize], rgba[kSize * sizeof(uint32_t) - 3] = {0};
  for (int pos = 0; pos <= kSize; ++pos) {
    memset(alpha, 0xff, sizeof(alpha));
    if (pos < kSize) alpha[pos] = 0x34;  // insert a non-trivial alpha
    for (int w = 1; w < kSize; ++w) {
      const int has_alpha = (w > pos) ? 1 : 0;
      CHECK_EQ(WebPDispatchAlpha(alpha, 0, w, 1, rgba, 0), has_alpha);
    }
  }
}

TEST_P(DspTest, TestExtractAlpha) {
  absl::crc32c_t crc{0};
  std::mt19937 rnd(301);
  uint64_t elapsed_time = 0;
  const int h = 1023;
  const int kMinW = 2000, kMaxW = 2043;  // we test all values systematically
  const int bps = 2043;                  // max line stride
  const int kNumTests = 20;
  std::unique_ptr<uint32_t[]> data(new uint32_t[bps * h]);
  std::unique_ptr<uint8_t[]> alpha(new uint8_t[bps * h]);
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    for (int i = 0; i < bps * h; ++i) {
      data[i] = (absl::Uniform<int32_t>(rnd, 0, 1 << 24) << 8) |
                absl::Uniform<int32_t>(rnd, 0, 256);
      alpha[i] = absl::Uniform<int32_t>(rnd, 0, 256);
    }
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int w = kMinW; w <= kMaxW; ++w) {
      WebPExtractAlpha(reinterpret_cast<uint8_t*>(&data[0]),
                       bps * sizeof(data[0]), w, h, &alpha[0], bps);
    }
    elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
    crc = ExtendCRC32C(crc, &alpha[0], bps * h * sizeof(alpha[0]));
  }
  LOG(INFO) << "WebPExtractAlpha: Elapsed time " << elapsed_time << "ms.";
  EXPECT_EQ("ccc2f1cb", absl::StrCat(crc));
  for (int i = 0; i < bps * h; ++i) {
    CHECK_EQ(data[i] & 0xff, alpha[i]);
  }
}

TEST_P(DspTest, TestExtractGreen) {
  absl::crc32c_t crc{0};
  std::mt19937 rnd(301);
  uint64_t elapsed_time = 0;
  const int kSizeMax = 1023 * 2099;
  const int kSlack = 100;
  const int kNumTests = 20;
  std::unique_ptr<uint32_t[]> data(new uint32_t[kSizeMax]);
  std::unique_ptr<uint8_t[]> alpha(new uint8_t[kSizeMax]);
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    for (int i = 0; i < kSizeMax; ++i) {
      data[i] = (absl::Uniform<int32_t>(rnd, 0, 1 << 24) << 8) |
                absl::Uniform<int32_t>(rnd, 0, 256);
      alpha[i] = absl::Uniform<int32_t>(rnd, 0, 256);
    }
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int size = kSizeMax - kSlack; size <= kSizeMax; ++size) {
      WebPExtractGreen(data.get(),
                       &alpha[absl::Uniform<int32_t>(rnd, 0, kSizeMax - size)],
                       size);
    }
    elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
    crc = ExtendCRC32C(crc, alpha.get(), kSizeMax);
  }
  LOG(INFO) << "WebPExtractGreen: Elapsed time " << elapsed_time << "ms.";
  EXPECT_EQ("02f1a1f0", absl::StrCat(crc));
  for (int i = 0; i < kSizeMax; ++i) {
    CHECK_EQ((data[i] >> 8) & 0xff, alpha[i]) << "Error at position " << i;
  }
}

// Test that we detect all non-0xff position in WebPExtractAlpha too.
TEST_P(DspTest, TestExtractAlphaReturnValue) {
  // needs to be larger than spans in SSE2 (or AVX2) implementation, so that we
  // test both the optimized loop and the left-overs.
  const int kSize = 32 + 15;
  // WebPExtractAlpha assumes the last 3 bytes after the last alpha value are
  // not addressable. Hence the '- 3' in the rgba[] size below.
  uint8_t alpha[kSize], rgba[kSize * sizeof(uint32_t) - 3] = {0};
  for (int pos = 0; pos <= kSize; ++pos) {
    memset(rgba, 0xff, sizeof(rgba));
    if (pos < kSize) rgba[4 * pos] = 0x34;  // insert a non-trivial alpha
    for (int w = 1; w < kSize; ++w) {
      const int has_trivial_alpha = (w > pos) ? 0 : 1;
      CHECK_EQ(WebPExtractAlpha(rgba, 0, w, 1, alpha, 0), has_trivial_alpha);
      for (int i = 0; i < w; ++i) CHECK_EQ(alpha[i], rgba[4 * i]);
    }
  }
}

TEST_P(DspTest, TestDispatchAlphaToGreen) {
  absl::crc32c_t crc{0};
  std::mt19937 rnd(301);
  uint64_t elapsed_time = 0;
  const int h = 1023;
  const int kMinW = 2000, kMaxW = 2043;  // we test all values systematically
  const int bps = 2043;                  // max line stride
  const int kNumTests = 10;
  std::unique_ptr<uint32_t[]> data(new uint32_t[bps * h]);
  std::unique_ptr<uint8_t[]> alpha(new uint8_t[bps * h]);
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    for (int i = 0; i < bps * h; ++i) {
      alpha[i] = absl::Uniform<int32_t>(rnd, 0, 256);
    }
    const uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int w = kMinW; w <= kMaxW; ++w) {
      WebPDispatchAlphaToGreen(&alpha[0], bps, w, h, &data[0], bps);
    }
    elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
    crc = ExtendCRC32C(crc, &data[0], bps * h * sizeof(data[0]));
  }
  LOG(INFO) << "WebPDispatchAlphaToGreen: Elapsed time " << elapsed_time
            << "ms.";
  EXPECT_EQ("2f8c0cf5", absl::StrCat(crc));
  for (int i = 0; i < bps * h; ++i) CHECK_EQ(data[i], alpha[i] << 8);
}

TEST_P(DspTest, TestSSENxN) {
  std::mt19937 rnd(301);
  uint64_t elapsed_time = 0;
  uint8_t src[16 * BPS + 4], dst[16 * BPS + 4];  // with extra padding
  for (int j = 0; j < 16; ++j) {
    for (int i = 0; i < 16; ++i) {
      // use extreme values
      src[i + j * BPS] = absl::Uniform<int32_t>(rnd, 0, 2) ? 255 : 0;
      dst[i + j * BPS] = absl::Uniform<int32_t>(rnd, 0, 2) ? 255 : 0;
    }
  }
  const int kNumTests = 100;
  int sum;
  const uint64_t start_time = absl::ToUnixMillis(absl::Now());
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    for (int n = 0; n < 100000; ++n) {
      sum = VP8SSE16x16(src, dst);
      sum += VP8SSE16x8(src, dst);
      sum += VP8SSE8x8(src, dst);
      sum += VP8SSE4x4(src + 12 * BPS + 12, dst + 12 * BPS + 12);
    }
  }
  elapsed_time += absl::ToUnixMillis(absl::Now()) - start_time;
  LOG(INFO) << "SSE NxN: Elapsed time " << elapsed_time << "ms.";
  EXPECT_EQ(14890725, sum);
}

TEST_P(DspTest, TestMean16x4) {
  std::mt19937 rnd(301);
  uint8_t src[BPS * 4];
  for (int n = 0; n < 4 * BPS; ++n) {
    src[n] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  const uint64_t start_time = absl::ToUnixMillis(absl::Now());
  uint32_t dc[4];
  const int kNumTests = 10000000;
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    VP8Mean16x4(src, dc);
  }
  const uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
  LOG(INFO) << "Mean 16x4: Elapsed time " << elapsed_time << "ms.";
  EXPECT_EQ(1778, dc[0]);
  EXPECT_EQ(2439, dc[1]);
  EXPECT_EQ(2425, dc[2]);
  EXPECT_EQ(2034, dc[3]);
}

static void Rand16x16Uint8(uint8_t a[16 * BPS + 4], std::mt19937* const rnd) {
  for (int j = 0; j < 16; ++j) {
    for (int i = 0; i < 16; ++i) {
      a[i + j * BPS] = absl::Uniform<uint8_t>(*rnd);
    }
  }
}

TEST_P(DspTest, TestTDistoNxN) {
  std::mt19937 rnd(301);
  uint8_t a[16 * BPS + 4], b[16 * BPS + 4];  // with extra padding
  Rand16x16Uint8(a, &rnd);
  Rand16x16Uint8(b, &rnd);
  uint16_t w[16];
  // W has to be symmetric.
  for (int j = 0; j < 4; ++j) {
    for (int i = j; i < 4; ++i) {
      w[4 * j + i] = w[4 * i + j] = absl::Uniform<uint8_t>(rnd);
    }
  }
  const int kNumTests = absl::GetFlag(FLAGS_num_tests);
  int sum;
  const uint64_t start_time = absl::ToUnixMillis(absl::Now());
  for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
    for (int n = 0; n < 30000; ++n) {
      sum = VP8TDisto4x4(a, b, w);
      sum += VP8TDisto16x16(a, b, w);
    }
  }
  uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
  LOG(INFO) << "TDistoNxN: Elapsed time " << elapsed_time << "ms. "
            << GetCPUInfoStr(GetParam());
  EXPECT_EQ(43069, sum);
}

static void ElapsedTimeLog(std::string_view name, VP8CPUInfo cpu_info,
                           uint64_t elapsed_time, const vector<int16_t>& out,
                           std::string_view expected_crc) {
  LOG(INFO) << name << ": Elapsed time " << elapsed_time << "ms. "
            << GetCPUInfoStr(cpu_info);
  EXPECT_EQ(expected_crc, GetCRC32C(out));
}

TEST_P(DspTest, TestVP8FTransform) {
  std::mt19937 rnd(301);
  uint8_t src[16 * BPS + 4], ref[16 * BPS + 4];  // with extra padding
  Rand16x16Uint8(src, &rnd);
  Rand16x16Uint8(ref, &rnd);
  const int kNumTests = absl::GetFlag(FLAGS_num_tests);

  // VP8FTransform.
  {
    vector<int16_t> out(16);
    uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
      for (int n = 0; n < 100000; ++n) {
        VP8FTransform(src, ref, out.data());
      }
    }
    uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
    ElapsedTimeLog("VP8FTransform", GetParam(), elapsed_time, out, "6e5ea3e9");
  }

  // VP8FTransform2.
  {
    vector<int16_t> out(32);
    uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
      for (int n = 0; n < 100000; ++n) {
        VP8FTransform2(src, ref, out.data());
      }
    }
    uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
    ElapsedTimeLog("VP8FTransform2", GetParam(), elapsed_time, out, "0bf1c109");
  }

  // VP8FTransformWHT.
  {
    vector<int16_t> src_wht(4 * 64);
    // Data is 12 bit signed according to the C-API.
    for (auto& v : src_wht) v = absl::Uniform<int32_t>(rnd, 0, 1 << 12);
    vector<int16_t> out(16);
    uint64_t start_time = absl::ToUnixMillis(absl::Now());
    for (int num_tests = 0; num_tests < kNumTests; ++num_tests) {
      for (int n = 0; n < 500000; ++n) {
        VP8FTransformWHT(src_wht.data(), out.data());
      }
    }
    uint64_t elapsed_time = absl::ToUnixMillis(absl::Now()) - start_time;
    ElapsedTimeLog("VP8FTransformWHT", GetParam(), elapsed_time, out,
                   "2123bab5");
  }
}

TEST_P(DspTest, TestIntraPredLuma4) {
  static const int kNumFuncsIntra4 = 10;
  static const char* const kSignatures[kNumFuncsIntra4] = {
      "b9ac2e3e", "2721b805", "a95fab75", "dc4280d1", "2268f068",
      "e12a1f0f", "f794547b", "6b6b74ed", "578309d9", "8e78cdbd"};
  TestIntraPred("VP8PredLuma4", VP8PredLuma4, kNumFuncsIntra4, kSignatures,
                4 * 4 * 10);
}

TEST_P(DspTest, TestIntraPredLuma16) {
  static const int kNumFuncsIntra16 = 7;
  static const char* const kSignatures[kNumFuncsIntra16] = {
      "b8454165", "a34c38f3", "010c3b01", "691bc93b",
      "6e943623", "232b35e1", "5089d74b"};
  TestIntraPred("VP8PredLuma16", VP8PredLuma16, kNumFuncsIntra16, kSignatures,
                16 * 16 * 7);
}

TEST_P(DspTest, TestIntraPredChroma8) {
  static const int kNumFuncsChroma8 = 7;
  static const char* const kSignatures[kNumFuncsChroma8] = {
      "51eaf3c3", "f95baa06", "8a6ae572", "de32ba12",
      "16bd72dc", "af2b7961", "889f2f6e"};
  TestIntraPred("VP8PredChroma8", VP8PredChroma8, kNumFuncsChroma8, kSignatures,
                8 * 8 * 7);
}

TEST_P(DspTest, TestEncIntraPredLuma4) {
  static const char kSignature[] = "7e3f7454";
  TestEncIntraPred4("VP8EncPredLuma4", VP8EncPredLuma4, kSignature, 4 * 4 * 20);
}

TEST_P(DspTest, TestEncIntraPredLuma16) {
  static const char* const kSignatures[4] = {"131a9b15", "26c524a4", "f4780e48",
                                             "0ab7fca6"};
  TestEncIntraPred("VP8EncPredLuma16", VP8EncPredLuma16, kSignatures,
                   16 * 16 * 8);
}

TEST_P(DspTest, TestEncIntraPredChroma8) {
  static const char* const kSignatures[4] = {"bf39e8e1", "ca5cd16e", "b7e5b368",
                                             "694ecae3"};
  TestEncIntraPred("VP8EncPredChroma8", VP8EncPredChroma8, kSignatures,
                   8 * 8 * 10);
}

TEST_P(DspTest, TestSetResidual) {
  static const int kCheckSum = 1130339;
  static const int kNumTests = 100000;
  TestSetResidual(kCheckSum, kNumTests);
}

TEST_P(DspTest, TestGetResidualCost) {
  static const uint32_t kCheckSum = 584551655u;
  static const int kNumTests = 5000;
  TestGetResidualCost(kCheckSum, kNumTests);
}

//------------------------------------------------------------------------------
// Lossless DSP tests

namespace {

uint32_t make_color(uint32_t i) {
  return ((i + 0) << 0) | ((i + 1) << 8) | ((i + 2) << 16) | ((i + 3) << 24);
}

}  //  namespace

TEST_P(DspTest, TestTransformColor) {
  absl::BitGen rnd;
  const int kMaxSize = 2703;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests);
  vector<uint32_t> data(kMaxSize);
  for (int i = 0; i < kMaxSize; ++i) {
    data[i] = make_color(i);
  }
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    VP8LMultipliers m;
    m.green_to_red = absl::Uniform<int32_t>(rnd, 0, 256);
    m.green_to_blue = absl::Uniform<int32_t>(rnd, 0, 256);
    m.red_to_blue = absl::Uniform<int32_t>(rnd, 0, 256);
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (int size = 1; size < kMaxSize; ++size) {
      VP8LTransformColor(&m, &data[0], size);
      VP8LTransformColorInverse(&m, &data[0], size, &data[0]);
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
  }
  // Should be idempotent
  for (int i = 0; i < kMaxSize; ++i) {
    EXPECT_EQ(make_color(i), data[i]) << " error at position " << i;
  }
  LOG(INFO) << "TransformColor: " << elapsed << " ms.";
}

TEST_P(DspTest, TestAddSubtractGreenFromBlueAndRed) {
  const int kMaxSize = 2703;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 5;
  vector<uint32_t> data(kMaxSize);
  for (int i = 0; i < kMaxSize; ++i) {
    data[i] = make_color(i);
  }
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (size_t size = 1; size < kMaxSize; ++size) {
      VP8LSubtractGreenFromBlueAndRed(&data[0], size);
      VP8LAddGreenToBlueAndRed(&data[0], size, &data[0]);
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
  }
  // Should be idempotent
  for (int i = 0; i < kMaxSize; ++i) {
    EXPECT_EQ(make_color(i), data[i]) << " error at position " << i;
  }
  LOG(INFO) << "[Add/Subtract]GreenFromBlueAndRed: " << elapsed << " ms.";
}

TEST_P(DspTest, Log) {
  // The bounds are chosen as tight as possible.
  int i = 1;
  // Exact Look-up table.
  for (; i < LOG_LOOKUP_IDX_MAX; ++i) {
    EXPECT_NEAR(std::log2(i),
                (double)VP8LFastLog2(i) / (1ll << LOG_2_PRECISION_BITS), 6e-8)
        << i;
  }
  // Approximation.
  for (; i < APPROX_LOG_MAX; ++i) {
    EXPECT_NEAR(std::log2(i),
                (double)VP8LFastLog2(i) / (1ll << LOG_2_PRECISION_BITS), 2e-2)
        << i;
  }
  // Approximation with correction.
  for (; i < APPROX_LOG_WITH_CORRECTION_MAX; ++i) {
    EXPECT_NEAR(std::log2(i),
                (double)VP8LFastLog2(i) / (1ll << LOG_2_PRECISION_BITS), 5e-5)
        << i;
  }
  // Exact C++ computation.
  for (; i < APPROX_LOG_WITH_CORRECTION_MAX + 100; ++i) {
    EXPECT_NEAR(std::log2(i),
                (double)VP8LFastLog2(i) / (1ll << LOG_2_PRECISION_BITS), 6e-8)
        << i;
  }
}

//------------------------------------------------------------------------------

TEST_P(DspTest, TestCollectColorTransforms) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 16;
  const int kMaxW = kMinDim + extra, kMaxH = kMinDim;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  vector<uint32_t> data(kMaxW * kMaxH);
  for (int i = 0; i < kMaxW * kMaxH; ++i) {
    data[i] = (absl::Uniform<int32_t>(rnd, 0, 1 << 16) << 16) |
              absl::Uniform<int32_t>(rnd, 0, 1 << 16);
  }
  uint32_t histo[256] = {0};
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    const int green_to_red = absl::Uniform<int32_t>(rnd, 0, 256);
    const int green_to_blue = absl::Uniform<int32_t>(rnd, 0, 256);
    const int red_to_blue = absl::Uniform<int32_t>(rnd, 0, 256);
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (size_t h = 1; h * 2 <= kMaxH; h *= 2) {
      for (size_t w = 1; w * 2 <= kMaxW; w *= 2) {
        const int test_w = w + (k % extra);  // include some extra pixels
        VP8LCollectColorRedTransforms(&data[0], kMaxW, test_w, h, green_to_red,
                                      histo);
        VP8LCollectColorBlueTransforms(&data[0], kMaxW, test_w, h,
                                       green_to_blue, red_to_blue, histo);
      }
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
    if (k == 0) {
      EXPECT_EQ("2100a1df", GetCRC32C(histo));
    }
  }
  LOG(INFO) << "CollectColorTransforms: " << elapsed << " ms.";
}

//------------------------------------------------------------------------------

TEST_P(DspTest, TestPredictorsAdd) {
  std::mt19937 rnd(15246);
  const int width = 256, height = 256;  // minimum dimension
  const int kNumTests = (absl::GetFlag(FLAGS_num_tests) < 32)
                            ? 32
                            : absl::GetFlag(FLAGS_num_tests);
  const int kMaxPred = 13;

  vector<uint32_t> src(width * height);
  vector<uint32_t> dst(width * height);
  for (int i = 0; i < src.size(); ++i) {
    src[i] = absl::Uniform<int32_t>(rnd, 0, 1 << 16) |
             (absl::Uniform<int32_t>(rnd, 0, 1 << 16) << 16);
  }

  VP8LDspInit();
  for (int pred = 0; pred <= kMaxPred; ++pred) {
    uint64_t elapsed = 0;
    for (int k = 0; k < kNumTests * 20; ++k) {
      const int test_width = (k % width) | 1;
      const uint64_t start = absl::ToUnixMillis(absl::Now());
      for (int y = 1; y < height; ++y) {
        // note that these functions expects top[-1] and left
        // to be readable, hence the +1 offset.
        VP8LPredictorsAdd[pred](&src[y * width + 1], &src[(y - 1) * width + 1],
                                test_width - 1, &dst[y * width + 1]);
      }
      elapsed += absl::ToUnixMillis(absl::Now()) - start;
      if (k == 32) {
        static const std::string_view kSignatures[kMaxPred + 1] = {
            "c7f47e2e", "54eb9284", "52dee446", "6d45de76", "f8c99317",
            "afe569c2", "d471498b", "9f5d0b91", "4cb89570", "da2cdf29",
            "a3ddf104", "206e0808", "df34bc43", "594ed4fe"};
        EXPECT_EQ(GetCRC32C(dst), kSignatures[pred]);
      }
    }
    LOG(INFO) << "VP8LPredictorsAdd[ " << pred << "]: elapsed " << elapsed
              << " ms.";
  }
}

TEST_P(DspTest, TestPredictorsSub) {
  std::mt19937 rnd(654216);
  const int width = 256, height = 256;
  const int kNumTests = (absl::GetFlag(FLAGS_num_tests) < 32)
                            ? 32
                            : absl::GetFlag(FLAGS_num_tests);
  const int kMaxPred = 13;

  vector<uint32_t> src(width * height);
  vector<uint32_t> dst(width * height);
  for (int i = 0; i < src.size(); ++i) {
    src[i] = absl::Uniform<int32_t>(rnd, 0, 1 << 16) |
             (absl::Uniform<int32_t>(rnd, 0, 1 << 16) << 16);
  }

  VP8LEncDspInit();
  for (int pred = 0; pred <= kMaxPred; ++pred) {
    uint64_t elapsed = 0;
    for (int k = 0; k < kNumTests * 15; ++k) {
      const int test_width = (k % width) | 1;
      const uint64_t start = absl::ToUnixMillis(absl::Now());
      for (int y = 1; y < height; ++y) {
        // note that these functions expects top[-1] and left
        // to be readable, hence the +1 offset.
        VP8LPredictorsSub[pred](&src[y * width + 1], &src[(y - 1) * width + 1],
                                test_width - 1, &dst[y * width + 1]);
      }
      elapsed += absl::ToUnixMillis(absl::Now()) - start;
      if (k == 32) {
        static const std::string_view kSignatures[kMaxPred + 1] = {
            "149743f4", "61d476d8", "e3d10128", "219ae67c", "3db9dcb5",
            "64d5d627", "cecf2125", "9d8de9d9", "8da2e832", "9e16f3eb",
            "b367486a", "469177b7", "a2213690", "96e43aa6"};
        EXPECT_EQ(GetCRC32C(dst), kSignatures[pred]);
      }
    }
    LOG(INFO) << "VP8LPredictorsSub[ " << pred << "]: elapsed " << elapsed
              << " ms.";
  }
}

//------------------------------------------------------------------------------

TEST_P(DspTest, TestEntropy) {
  const int kNumTests = absl::GetFlag(FLAGS_num_tests);
  std::mt19937 rnd(654216);
  vector<uint32_t> histo1(256), histo2(256);
  vector<uint64_t> entropies(kNumTests);

  VP8LEncDspInit();
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    for (size_t i = 0; i < histo1.size(); ++i) {
      histo1[i] = absl::Uniform<uint32_t>(rnd) >> 1;
      histo2[i] = absl::Uniform<uint32_t>(rnd) >> 1;
    }
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    entropies[k] = VP8LCombinedShannonEntropy(histo1.data(), histo2.data());
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
  }
  const std::string crc = GetCRC32C(entropies);

  EXPECT_EQ("c501989a", crc);
  LOG(INFO) << "elapsed " << elapsed << " ms.";
}

//------------------------------------------------------------------------------

TEST_P(DspTest, BundleColorMap) {
  std::mt19937 rnd(15246);
  const int kMaxSize = 256 * 256;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  static const std::string_view kSignatures[] = {"8ad4b0f5", "f225f040",
                                                 "e8a36a75", "1b990897"};
  vector<uint8_t> argb_in(kMaxSize);
  vector<uint32_t> dst(kMaxSize);
  for (auto xbits : {0, 1, 2, 3}) {
    for (auto& i : argb_in) {
      i = absl::Uniform<int32_t>(rnd, 0, 1 << (1 << (3 - xbits)));
    }
    uint64_t elapsed = 0;
    for (int k = 0; k < kNumTests; ++k) {
      const uint64_t start = absl::ToUnixMillis(absl::Now());
      VP8LBundleColorMap(argb_in.data(), kMaxSize, xbits, dst.data());
      elapsed += absl::ToUnixMillis(absl::Now()) - start;
      if (k == 0) {
        EXPECT_EQ(kSignatures[xbits], GetCRC32C(dst));
      }
    }
    LOG(INFO) << "BundleColorMap, xbits = " << xbits << ": " << elapsed
              << " ms.";
  }
}

//------------------------------------------------------------------------------

TEST_P(DspTest, ConvertARGBToY) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra, height = kMinDim;
  const int kMaxSize = width * height;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  vector<uint32_t> argb_in(kMaxSize);
  vector<uint8_t> y_out(kMaxSize);
  for (int i = 0; i < kMaxSize; ++i) {
    argb_in[i] = (absl::Uniform<int32_t>(rnd, 0, 1 << 16) << 16) |
                 absl::Uniform<int32_t>(rnd, 0, 1 << 16);
  }
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    const int stride = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (int y = 0; y < height; ++y) {
      const int local_width = kMinDim + (y % extra);  // test weird width
      WebPConvertARGBToY(&argb_in[y * stride], &y_out[y * stride], local_width);
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
    if (k == 0) {
      EXPECT_EQ("fcf47f04", GetCRC32C(y_out));
    }
  }
  LOG(INFO) << "WebPConvertARGBToY: " << elapsed << " ms.";
}

TEST_P(DspTest, ConvertARGBToUV) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra, height = kMinDim + 1;
  const int kMaxSize = width * height;
  const int kUVStride = ((width + 1) >> 1) + 1;
  const int kMaxUVSize = kUVStride * ((height + 1) >> 1);
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  vector<uint32_t> argb_in(kMaxSize);
  vector<uint8_t> uv_out(kMaxUVSize * 2);
  for (int i = 0; i < kMaxSize; ++i) {
    argb_in[i] = (absl::Uniform<int32_t>(rnd, 0, 1 << 16) << 16) |
                 absl::Uniform<int32_t>(rnd, 0, 1 << 16);
  }
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    const int stride = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    int local_width;
    for (int y = 0; y < height; ++y) {
      // test weird width (but only change every other lines, otherwise the
      // do_store / do_add process will be messed up.
      if (!(y & 1)) {
        local_width = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
      }
      WebPConvertARGBToUV(&argb_in[y * stride],
                          // store U/V rows alternately
                          &uv_out[((y & ~1) + 0) * kUVStride],
                          &uv_out[((y & ~1) + 1) * kUVStride], local_width,
                          !(y & 1));
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
    if (k == 1) {  // at k==1, we did one cycle of store/add
      EXPECT_EQ("77ffe142", GetCRC32C(uv_out));
    }
  }
  LOG(INFO) << "WebPConvertARGBToUV: " << elapsed << " ms.";
}

//------------------------------------------------------------------------------

TEST_P(DspTest, ConvertRGBToY) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra, height = kMinDim;
  const int kMaxSize = 4 * width * height;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  vector<uint8_t> argb_in(kMaxSize);
  vector<uint8_t> y_out(width * height);
  for (int i = 0; i < kMaxSize; ++i) {
    argb_in[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  for (int step : {3, 4}) {
    uint64_t elapsed = 0;
    for (int k = 0; k < kNumTests; ++k) {
      const int stride = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
      const uint64_t start24 = absl::ToUnixMillis(absl::Now());
      for (int y = 0; y < height; ++y) {
        const uint8_t* const src = &argb_in[y * 3 * stride];
        uint8_t* const dst = &y_out[y * stride];
        const int local_width = kMinDim + (y % extra);  // test weird width
        // test both cases
        if (y & 1) {
          WebPConvertRGBToY(src, dst, local_width, step);
        } else {
          WebPConvertBGRToY(src, dst, local_width, step);
        }
      }
      elapsed += absl::ToUnixMillis(absl::Now()) - start24;
      if (k == 0) {
        if (step == 3) {
          EXPECT_EQ("cc0fe908", GetCRC32C(y_out));
        } else {
          EXPECT_EQ("8ded388c", GetCRC32C(y_out));
        }
      }
    }
    LOG(INFO) << "WebPConvert(RGB|BGR)ToY with step " << step << " : "
              << elapsed << " ms.";
  }
}

//------------------------------------------------------------------------------

TEST_P(DspTest, ConvertRGBA32ToUV) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra, height = kMinDim;
  const int kMaxSize = 4 * width * height;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  vector<uint16_t> argb_in(kMaxSize);
  vector<uint8_t> uv_out(2 * width * height);
  for (int i = 0; i < kMaxSize; ++i) {
    argb_in[i] = absl::Uniform<int32_t>(rnd, 0, 256 << 2);
  }
  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    const int stride = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (int y = 0; y < height; ++y) {
      const uint16_t* const src = &argb_in[y * 4 * stride];
      uint8_t* const dst_u = &uv_out[2 * y * stride];
      uint8_t* const dst_v = dst_u + stride;
      const int local_width = kMinDim + (y % extra);  // test weird width
      WebPConvertRGBA32ToUV(src, dst_u, dst_v, local_width);
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
    if (k == 0) {
      EXPECT_EQ("caf8c75c", GetCRC32C(uv_out));
    }
  }
  LOG(INFO) << "WebPConvertRGBA32ToUV: " << elapsed << " ms.";
}

//------------------------------------------------------------------------------

static constexpr struct ConversionCase {
  const char* name;
  int out_bpp;  // byte-per-pixels
  const char* crc;
} kConversionCases[] = {{"VP8LConvertBGRAToRGB", 3, "e54f2c0d"},
                        {"VP8LConvertBGRAToRGBA", 4, "18857c22"},
                        {"VP8LConvertBGRAToRGBA4444", 2, "5608a6e3"},
                        {"VP8LConvertBGRAToRGB565", 2, "b62c456d"},
                        {"VP8LConvertBGRAToBGR", 3, "51291848"}};

class ConversionTest
    : public ::testing::TestWithParam<std::tuple<ConversionCase, VP8CPUInfo>> {
  void SetUp() override {
    VP8GetCPUInfo = std::get<1>(GetParam());
    VP8LDspInit();
  }
};

TEST_P(ConversionTest, TestConversion) {
  std::mt19937 rnd(15246);
  const ConversionCase& test = std::get<0>(GetParam());
  const int out_bpp = test.out_bpp;
  const std::string test_name(test.name);
  const VP8LConvertFunc func =
      (test_name == "VP8LConvertBGRAToRGB")        ? VP8LConvertBGRAToRGB
      : (test_name == "VP8LConvertBGRAToRGBA")     ? VP8LConvertBGRAToRGBA
      : (test_name == "VP8LConvertBGRAToRGBA4444") ? VP8LConvertBGRAToRGBA4444
      : (test_name == "VP8LConvertBGRAToRGB565")   ? VP8LConvertBGRAToRGB565
      : (test_name == "VP8LConvertBGRAToBGR")      ? VP8LConvertBGRAToBGR
                                                   : NULL;  // will fail

  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int height = kMinDim;
  const int max_width = kMinDim + extra;
  const int kMaxSize = max_width * height;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 100;
  vector<uint32_t> bgra_in(kMaxSize);
  for (auto& v : bgra_in) {
    v = (absl::Uniform<int32_t>(rnd, 0, 1 << 16) << 16) |
        absl::Uniform<int32_t>(rnd, 0, 1 << 16);
  }

  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    vector<uint8_t> out(out_bpp * kMaxSize);
    const int local_stride = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    for (int y = 0; y < height; ++y) {
      const int local_width = kMinDim + (y % extra);  // test weird width
      func(&bgra_in[y * local_stride], local_width,
           &out[y * max_width * out_bpp]);
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
    if (k == 0) {
      EXPECT_EQ(test.crc, GetCRC32C(out)) << test.name;
    }
  }
  LOG(INFO) << test.name << ": " << elapsed << " ms.";
}

INSTANTIATE_TEST_SUITE_P(
    ConversionTestInstantiation, ConversionTest,
    ::testing::Combine(::testing::ValuesIn(kConversionCases),
                       ::testing::ValuesIn(kCPUInfos)));

//------------------------------------------------------------------------------

TEST_P(DspTest, TestAccumulateSSE) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra;
  const int height = kMinDim;
  const int kMaxSize = 4 * width * height;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 30;
  vector<uint8_t> src1(kMaxSize), src2(kMaxSize);
  for (int i = 0; i < kMaxSize; ++i) {
    src1[i] = absl::Uniform<int32_t>(rnd, 0, 256);
    src2[i] = absl::Uniform<int32_t>(rnd, 0, 256);
  }
  VP8SSIMDspInit();
  uint64_t elapsed = 0;
  uint64_t sse = 0;
  for (int k = 0; k < kNumTests; ++k) {
    const int stride = kMinDim + extra;
    const uint64_t start = absl::ToUnixMillis(absl::Now());
    const int test_width =
        (k % 8 == 0) ? 1 + absl::Uniform<int32_t>(rnd, 0, 50)
                     : kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
    for (int y = 0; y < height; ++y) {
      sse += VP8AccumulateSSE(&src1[y * stride], &src2[y * stride], test_width);
    }
    elapsed += absl::ToUnixMillis(absl::Now()) - start;
    if (k == 240) {
      EXPECT_EQ(158094883106ull, sse);
    }
  }
  LOG(INFO) << "VP8AccumulateSSE: " << elapsed << " ms.";
}

//------------------------------------------------------------------------------

TEST_P(DspTest, TestPictureDistortion) {
  std::mt19937 rnd(15246);
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra;
  const int height = kMinDim;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) / 2;

  VP8SSIMDspInit();
  for (int use_argb = 0; use_argb <= 1; ++use_argb) {
    WebPPicture pic1, pic2;
    ASSERT_TRUE(WebPPictureInit(&pic1));
    ASSERT_TRUE(WebPPictureInit(&pic2));
    pic1.width = pic2.width = width;
    pic1.height = pic2.height = height;
    pic1.use_argb = pic2.use_argb = use_argb;
    pic1.colorspace = pic2.colorspace = WEBP_YUV420A;
    ASSERT_TRUE(WebPPictureAlloc(&pic1));
    ASSERT_TRUE(WebPPictureAlloc(&pic2));
    FillRandom(&pic1, 52323);
    FillRandom(&pic2, 43644);

    uint64_t elapsed[3] = {0, 0, 0};
    double sse = 0.;
    for (int k = 0; k < kNumTests; ++k) {
      const int test_width =
          (k % 8 == 0) ? 1 + absl::Uniform<int32_t>(rnd, 0, 50)
                       : kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
      const int test_height =
          (k % 8 == 0) ? 1 + absl::Uniform<int32_t>(rnd, 0, 50)
                       : kMinDim - absl::Uniform<int32_t>(rnd, 0, kMinDim / 3);
      WebPPicture tmp1, tmp2;
      CHECK(WebPPictureView(&pic1, 0, 0, test_width, test_height, &tmp1));
      CHECK(WebPPictureView(&pic2, 0, 0, test_width, test_height, &tmp2));

      for (int type = 0; type <= 2; ++type) {
        float results[5];
        const uint64_t start = absl::ToUnixMillis(absl::Now());
        CHECK(WebPPictureDistortion(&tmp1, &tmp2, type, results));
        elapsed[type] += absl::ToUnixMillis(absl::Now()) - start;
        for (int i = 0; i < 5; ++i) sse += results[i];
      }
      if (k == 99) {
        EXPECT_NEAR(sse, use_argb ? 20645.9 : 17550.9, 0.05);
      }
    }
    LOG(INFO) << "WebPPictureDistortion " << (use_argb ? "ARGB" : "YUVA")
              << ": elapsed: ";
    LOG(INFO) << "  type 0: " << elapsed[0] << " ms.";
    LOG(INFO) << "  type 1: " << elapsed[1] << " ms.";
    LOG(INFO) << "  type 2: " << elapsed[2] << " ms.";

    WebPPictureFree(&pic1);
    WebPPictureFree(&pic2);
  }
}

//------------------------------------------------------------------------------

void FillAlpha(WebPPicture* pic, bool with_transparency, int x_pos,
               absl::BitGen* rnd) {
  const int w = pic->width;
  const int h = pic->height;
  for (int y = 0; y < h; ++y) {
    if (pic->use_argb) {
      memset(pic->argb + y * pic->argb_stride, 0xff, w * sizeof(uint32_t));
    } else {
      memset(pic->a + y * pic->a_stride, 0xff, w * sizeof(uint8_t));
    }
  }
  // randomly set some location to a non-opaque value
  if (with_transparency) {
    const int x = x_pos % w;
    const int y = absl::Uniform<int32_t>(*rnd, 0, h);
    const uint32_t a = absl::Uniform<int32_t>(*rnd, 0, 255);
    if (pic->use_argb) {
      pic->argb[x + y * pic->argb_stride] = (a << 24) | 0xffffffu;
    } else {
      pic->a[x + y * pic->a_stride] = a;
    }
  }
}

TEST_P(DspTest, TestHasTransparency) {
  absl::BitGen rnd;
  const int kMinDim = 256;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra;
  const int height = kMinDim;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests) * 200;

  for (int use_argb = 0; use_argb <= 1; ++use_argb) {
    WebPPicture pic;
    ASSERT_TRUE(WebPPictureInit(&pic));
    pic.width = width;
    pic.height = height;
    pic.use_argb = use_argb;
    pic.colorspace = WEBP_YUV420A;
    ASSERT_TRUE(WebPPictureAlloc(&pic));
    FillRandom(&pic, 52323);

    uint64_t elapsed = 0;
    int x_pos = 0;  // we'll test all x-positions turn in turn
    for (int k = 0; k < kNumTests; ++k) {
      const int test_width = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
      const int test_height = kMinDim - absl::Uniform<int32_t>(rnd, 0, extra);
      WebPPicture tmp;
      CHECK(WebPPictureView(&pic, 0, 0, test_width, test_height, &tmp));
      const bool with_transparency = (k != 0);
      FillAlpha(&tmp, with_transparency, x_pos, &rnd);
      const uint64_t start = absl::ToUnixMillis(absl::Now());
      CHECK_EQ(WebPPictureHasTransparency(&tmp), with_transparency)
          << " use_argb = " << use_argb << " x_pos = " << x_pos;
      elapsed += absl::ToUnixMillis(absl::Now()) - start;
      if (with_transparency) ++x_pos;
    }
    LOG(INFO) << "WebPPictureHasTransparency " << (use_argb ? "ARGB" : "YUVA")
              << ": elapsed: ";
    LOG(INFO) << elapsed << " ms.";
    WebPPictureFree(&pic);
  }
}

TEST_P(DspTest, TestReplaceTransparent) {
  absl::BitGen rnd;
  const int kMinDim = 512;  // minimum dimension
  const int extra = 17;     // try strange stride
  const int width = kMinDim + extra;
  const int height = kMinDim;
  const int kNumTests = absl::GetFlag(FLAGS_num_tests);
  const int kNumLoops = 20;

  WebPPicture pic;
  ASSERT_TRUE(WebPPictureInit(&pic));
  pic.width = width;
  pic.height = height;
  pic.use_argb = 1;
  pic.colorspace = WEBP_YUV420A;
  ASSERT_TRUE(WebPPictureAlloc(&pic));

  uint64_t elapsed = 0;
  for (int k = 0; k < kNumTests; ++k) {
    // put some alpha=0 here and there
    FillRandom(&pic, 52323);
    for (int y = 0; y < pic.height; ++y) {
      for (int x = 0; x < pic.width; ++x) {
        if (absl::Uniform<uint8_t>(rnd) < 32) {
          pic.argb[x + y * pic.argb_stride] &= 0xffffffu;
        }
      }
    }
    const int test_width = kMinDim + absl::Uniform<int32_t>(rnd, 0, extra);
    const int test_height = kMinDim - absl::Uniform<int32_t>(rnd, 0, extra);
    WebPPicture tmp;
    CHECK(WebPPictureView(&pic, 0, 0, test_width, test_height, &tmp));
    WebPPicture saved;
    EXPECT_TRUE(WebPPictureCopy(&tmp, &saved));
    for (int loop = 0; loop < kNumLoops; ++loop) {
      const uint64_t start = absl::ToUnixMillis(absl::Now());
      WebPReplaceTransparentPixels(&tmp, 0xbadcafe);
      elapsed += absl::ToUnixMillis(absl::Now()) - start;
    }
    for (int y = 0; y < tmp.height; ++y) {
      for (int x = 0; x < tmp.width; ++x) {
        const uint32_t argb = pic.argb[x + y * pic.argb_stride];
        if ((argb & 0xff000000u) == 0) {
          EXPECT_EQ(argb, 0xadcafe);
        } else {
          EXPECT_EQ(saved.argb[x + y * saved.argb_stride], argb);
        }
      }
    }
    WebPPictureFree(&saved);
  }
  LOG(INFO) << "Elapsed time: " << elapsed << " ms.";
  WebPPictureFree(&pic);
}

//------------------------------------------------------------------------------

INSTANTIATE_TEST_SUITE_P(Tests, DspTest, ::testing::ValuesIn(kCPUInfos));
