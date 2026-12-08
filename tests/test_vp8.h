// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for VP8 decoding unit tests.

#ifndef WEBP_TESTS_TEST_VP8_H_
#define WEBP_TESTS_TEST_VP8_H_

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "absl/log/check.h"
#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/dec/vp8_dec.h"
#include "src/dec/webpi_dec.h"
#include "src/webp/decode.h"
#include "src/webp/types.h"
#include "tests/file_utils.h"

inline int ParseWebPAndVP8Headers(VP8Decoder* const dec, VP8Io* const io,
                                  int have_all_data) {
  WebPHeaderStructure headers;
  headers.data = io->data;
  headers.data_size = io->data_size;
  headers.have_all_data = have_all_data;

  // Parse WebP headers.
  if (WebPParseHeaders(&headers) != VP8_STATUS_OK) return 0;
  if (headers.is_lossless) return 0;

  // Parse VP8 frame header.
  io->data = headers.data + headers.offset;
  io->data_size = headers.data_size - headers.offset;
  CHECK(headers.data_size >= headers.offset);  // WebPParseHeaders' guarantee.
  return VP8GetHeaders(dec, io);
}

struct Params {
  std::string out;
  std::string ref;
  std::string webp;
  int u_offset, v_offset;
  int check_point;       // for testing
  uint8_t* some_memory;  // some allocated block of memory
};

inline int CustomSetup(VP8Io* io) {
  Params* const p = reinterpret_cast<Params*>(io->opaque);
  p->check_point = 1;
  // Make sure we call Setup() and TearDown() symmetrically, without leak.
  p->some_memory = new uint8_t[137];
  return 1;
}

inline void CustomTearDown(const VP8Io* io) {
  Params* const p = reinterpret_cast<Params*>(io->opaque);
  p->check_point |= 2;
  delete[] p->some_memory;
}

inline int CustomPut(const VP8Io* io) {
  Params* const p = reinterpret_cast<Params*>(io->opaque);
  const int mb_w = io->mb_w;
  const int mb_h = io->mb_h;
  const int y_stride = io->width;
  const int uv_stride = (io->width + 1) / 2;
  const int uv_offset = (io->mb_y / 2) * uv_stride;
  uint8_t* const base = reinterpret_cast<uint8_t*>(&p->out[0]);
  uint8_t* const y = base + io->mb_y * y_stride;
  uint8_t* const u = base + p->u_offset + uv_offset;
  uint8_t* const v = base + p->v_offset + uv_offset;
  for (int j = 0; j < mb_h; ++j) {
    memcpy(y + j * y_stride, io->y + j * io->y_stride, mb_w);
  }
  for (int j = 0; j < (mb_h + 1) / 2; ++j) {
    memcpy(u + j * uv_stride, io->u + j * io->uv_stride, (mb_w + 1) / 2);
    memcpy(v + j * uv_stride, io->v + j * io->uv_stride, (mb_w + 1) / 2);
  }
  return 1;
}

inline void DecodeVP8WithCustomIo(VP8Decoder* const dec,
                                  const char* const filename,
                                  bool omit_filtering, VP8Io* const io,
                                  Params* const p) {
  testing::ReadTestFileToStringOrDie(filename, &p->webp);
  CHECK(VP8InitIo(io));
  io->put = CustomPut;
  io->setup = CustomSetup;
  io->teardown = CustomTearDown;
  io->data = reinterpret_cast<const uint8_t*>(p->webp.data());
  io->data_size = p->webp.size();
  io->opaque = p;
  io->bypass_filtering = omit_filtering;
  p->check_point = -1;

  CHECK(ParseWebPAndVP8Headers(dec, io, 1));
  const int uv_width = (io->width + 1) / 2;
  const int uv_height = (io->height + 1) / 2;
  p->out.resize(io->width * io->height + 2 * uv_width * uv_height);
  p->u_offset = io->width * io->height;
  p->v_offset = p->u_offset + uv_width * uv_height;
  CHECK_EQ(VP8Decode(dec, nullptr), 0);  // passing nullptr io is not allowed
  CHECK_EQ(VP8Status(dec), VP8_STATUS_INVALID_PARAM);
  CHECK_EQ(p->check_point, -1);
  printf("File: %s, Status message: %s\n", filename, VP8StatusMessage(dec));
  CHECK_EQ(VP8Decode(dec, io), 1);  // decode for good
  CHECK_EQ(p->check_point, 3);
}

struct DecodingTestCase {
  const char* filename;
  int width, height;
};

class DecodingTest : public ::testing::TestWithParam<DecodingTestCase> {};

inline void RunDecodingTest(const DecodingTestCase& test_case) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.filename, &webp);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
  const int data_size = webp.size();

  int w, h;
  CHECK(WebPGetInfo(data, data_size, nullptr, nullptr));
  CHECK(WebPGetInfo(data, data_size, &w, &h));
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);
  const int uv_w = (w + 1) / 2;
  const int uv_h = (h + 1) / 2;
  // try to pass bogus data and check we fail.
  CHECK(!WebPGetInfo(data + data_size / 2, data_size / 2, nullptr, nullptr));

  // test decoding partial data (should fail)
  CHECK(WebPDecodeRGB(data, data_size / 3, &w, &h) == nullptr);
  CHECK(WebPDecodeRGBA(data, data_size / 3, &w, &h) == nullptr);
  CHECK(WebPDecodeBGR(data, data_size / 3, &w, &h) == nullptr);
  CHECK(WebPDecodeBGRA(data, data_size / 3, &w, &h) == nullptr);

  // test normal decoding
  uint8_t* result_rgb = WebPDecodeRGB(data, data_size, nullptr, nullptr);
  CHECK(result_rgb);
  WebPFree(result_rgb);
  result_rgb = WebPDecodeRGB(data, data_size, &w, &h);
  CHECK(result_rgb);
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);

  uint8_t* result_rgba = WebPDecodeRGBA(data, data_size, nullptr, nullptr);
  CHECK(result_rgba);
  WebPFree(result_rgba);
  result_rgba = WebPDecodeRGBA(data, data_size, &w, &h);
  CHECK(result_rgba);
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);

  uint8_t* result_argb = WebPDecodeARGB(data, data_size, nullptr, nullptr);
  CHECK(result_argb);
  WebPFree(result_argb);
  result_argb = WebPDecodeARGB(data, data_size, &w, &h);
  CHECK(result_argb);
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);

  // Test BGR variants
  uint8_t* result_bgr = WebPDecodeBGR(data, data_size, nullptr, nullptr);
  CHECK(result_bgr);
  WebPFree(result_bgr);
  result_bgr = WebPDecodeBGR(data, data_size, &w, &h);
  CHECK(result_bgr);
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);

  uint8_t* result_bgra = WebPDecodeBGRA(data, data_size, nullptr, nullptr);
  CHECK(result_bgra);
  WebPFree(result_bgra);
  result_bgra = WebPDecodeBGRA(data, data_size, &w, &h);
  CHECK(result_bgra);
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);

  int num_errors = 0;
  for (int pos = 0; pos < w * h; ++pos) {
    for (int c = 0; c < 3; ++c) {
      num_errors += (result_rgb[3 * pos + c] != result_rgba[4 * pos + c]);
      num_errors += (result_rgba[4 * pos + 3] != 0xff);
      num_errors += (result_bgr[3 * pos + 2 - c] != result_rgb[3 * pos + c]);
      num_errors += (result_bgra[4 * pos + 2 - c] != result_rgba[4 * pos + c]);
      num_errors += (result_bgra[4 * pos + 3] != 0xff);
      num_errors += (result_argb[4 * pos + 1 + c] != result_rgba[4 * pos + c]);
      num_errors += (result_argb[4 * pos + 0] != result_rgba[4 * pos + 3]);
    }
  }
  CHECK_EQ(num_errors, 0);

  uint8_t *u = nullptr, *v = nullptr;
  int stride = -1, uv_stride = -1;
  uint8_t* result_yuv =
      WebPDecodeYUV(data, data_size, &w, &h, &u, &v, &stride, &uv_stride);

  CHECK(result_yuv);
  CHECK_EQ(w, test_case.width);
  CHECK_EQ(h, test_case.height);
  CHECK_GE(stride, test_case.width);
  CHECK_GE(uv_stride, uv_w);
  CHECK(u != nullptr);
  CHECK(v != nullptr);
  WebPFree(result_yuv);
  result_yuv =
      WebPDecodeYUV(data, data_size, nullptr, &h, &u, &v, &stride, &uv_stride);
  CHECK(result_yuv);
  WebPFree(result_yuv);
  result_yuv =
      WebPDecodeYUV(data, data_size, &w, nullptr, &u, &v, &stride, &uv_stride);
  CHECK(result_yuv);

  // check error reporting on nullptr buffer passed.
  CHECK(WebPDecodeRGBInto(data, data_size, nullptr, 543, 4 * test_case.width) ==
        nullptr);
  CHECK(WebPDecodeRGBAInto(data, data_size, nullptr, 283,
                           4 * test_case.width) == nullptr);
  CHECK(WebPDecodeARGBInto(data, data_size, nullptr, 513,
                           4 * test_case.width) == nullptr);
  CHECK(WebPDecodeBGRInto(data, data_size, nullptr, 147, 4 * test_case.width) ==
        nullptr);
  CHECK(WebPDecodeBGRAInto(data, data_size, nullptr, 148,
                           4 * test_case.width) == nullptr);
  CHECK(WebPDecodeYUVInto(data, data_size, nullptr, 27, 64, nullptr, 13, 32,
                          nullptr, 13, 32) == nullptr);
  const int y_plane_size = stride * (h - 1) + w;
  const int uv_plane_size = uv_stride * (uv_h - 1) + uv_w;
  CHECK(WebPDecodeYUVInto(data, data_size, result_yuv, y_plane_size, stride,
                          nullptr, uv_plane_size, uv_stride, v, uv_plane_size,
                          uv_stride) == nullptr);
  CHECK(WebPDecodeYUVInto(data, data_size, result_yuv, y_plane_size, stride, u,
                          uv_plane_size, uv_stride, nullptr, uv_plane_size,
                          uv_stride) == nullptr);
  CHECK(WebPDecodeYUV(data, data_size, &w, &h, nullptr, &v, &stride,
                      &uv_stride) == nullptr);
  CHECK(WebPDecodeYUV(data, data_size, &w, &h, &u, nullptr, &stride,
                      &uv_stride) == nullptr);
  CHECK(WebPDecodeYUV(data, data_size, &w, &h, &u, &v, nullptr, &uv_stride) ==
        nullptr);
  CHECK(WebPDecodeYUV(data, data_size, &w, &h, &u, &v, &stride, nullptr) ==
        nullptr);

  // try to decode in some too-small buffer, and check we report error
  CHECK(WebPDecodeRGBInto(data, data_size, result_rgb, w * (h - 1) * 2,
                          w * 3) == nullptr);
  CHECK(WebPDecodeRGBAInto(data, data_size, result_rgba, w * (h - 1) * 3,
                           w * 4) == nullptr);
  CHECK(WebPDecodeARGBInto(data, data_size, result_rgba, w * (h - 1) * 3,
                           w * 4) == nullptr);
  CHECK(WebPDecodeBGRInto(data, data_size, result_rgb, w * (h - 1) * 2,
                          w * 3) == nullptr);
  CHECK(WebPDecodeBGRAInto(data, data_size, result_rgba, w * (h - 1) * 3,
                           w * 4) == nullptr);
  CHECK(WebPDecodeYUVInto(data, data_size, result_yuv, w * (h - 1) / 2, stride,
                          u, uv_w * uv_h, uv_stride, v, uv_w * uv_h,
                          uv_stride) == nullptr)
      << "Y plane is too short. Shouldn't decode ok.";
  CHECK(WebPDecodeYUVInto(data, data_size, result_yuv, w * h, stride, u,
                          uv_w * (uv_h - 1), uv_stride, v, uv_w * uv_h,
                          uv_stride) == nullptr)
      << "U plane is too short. Shouldn't decode ok.";
  CHECK(WebPDecodeYUVInto(data, data_size, result_yuv, w * h, stride, u,
                          uv_w * uv_h, uv_stride, v, uv_w * (uv_h - 1),
                          uv_stride) == nullptr)
      << "V plane is too short. Shouldn't decode ok.";

  // test the "Into" variants
  const int tmp_size3 = 3 * w * h;
  const int tmp_size4 = 4 * w * h;
  std::unique_ptr<uint8_t[]> tmp(new uint8_t[tmp_size4]);
  std::unique_ptr<uint8_t[]> tmp_y(new uint8_t[stride * (h - 1) + w]);
  std::unique_ptr<uint8_t[]> tmp_u(new uint8_t[uv_plane_size]);
  std::unique_ptr<uint8_t[]> tmp_v(new uint8_t[uv_plane_size]);

  CHECK_EQ(WebPDecodeRGBInto(data, data_size, tmp.get(), tmp_size3, w * 3),
           tmp.get());
  CHECK(!memcmp(tmp.get(), result_rgb, tmp_size3));
  CHECK_EQ(WebPDecodeBGRInto(data, data_size, tmp.get(), tmp_size3, w * 3),
           tmp.get());
  CHECK(!memcmp(tmp.get(), result_bgr, tmp_size3));

  CHECK_EQ(WebPDecodeRGBAInto(data, data_size, tmp.get(), tmp_size4, w * 4),
           tmp.get());
  CHECK(!memcmp(tmp.get(), result_rgba, tmp_size4));
  CHECK_EQ(WebPDecodeARGBInto(data, data_size, tmp.get(), tmp_size4, w * 4),
           tmp.get());
  CHECK(!memcmp(tmp.get(), result_argb, tmp_size4));
  CHECK_EQ(WebPDecodeBGRAInto(data, data_size, tmp.get(), tmp_size4, w * 4),
           tmp.get());
  CHECK(!memcmp(tmp.get(), result_bgra, tmp_size4));

  CHECK_EQ(tmp_y.get(),
           WebPDecodeYUVInto(data, data_size, tmp_y.get(), y_plane_size, stride,
                             tmp_u.get(), uv_plane_size, uv_stride, tmp_v.get(),
                             uv_plane_size, uv_stride));
  for (int y = 0; y < h; ++y) {
    CHECK(!memcmp(tmp_y.get() + y * stride, result_yuv + y * stride, w));
  }
  for (int y = 0; y < (h + 1) / 2; ++y) {
    CHECK(!memcmp(tmp_u.get() + y * uv_stride, u + y * uv_stride, uv_w));
    CHECK(!memcmp(tmp_v.get() + y * uv_stride, v + y * uv_stride, uv_w));
  }

  WebPFree(result_rgb);
  WebPFree(result_rgba);
  WebPFree(result_argb);
  WebPFree(result_bgr);
  WebPFree(result_bgra);
  WebPFree(result_yuv);
}

struct CorruptionTestCase {
  const char* filename;
};

class CorruptionTest : public ::testing::TestWithParam<CorruptionTestCase> {
 public:
  inline static VP8Decoder* dec_ = nullptr;
  static void SetUpTestSuite() { dec_ = VP8New(); }
  static void TearDownTestSuite() {
    VP8Delete(dec_);
    dec_ = nullptr;
  }
};

inline void RunCorruptionTest(VP8Decoder* const dec,
                              const CorruptionTestCase& test_case,
                              int num_tests) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.filename, &webp);

  VP8Io io;
  CHECK(VP8InitIo(&io));

  Params p;
  io.opaque = &p;

  // try some corruption tests. We shouldn't be crashing.
  for (int test_num = 0; test_num < num_tests; ++test_num) {
    absl::BitGen rnd;

    // generate ~30 random bit errors in the headers
    const int max_pos = (webp.size() > 100) ? 100 : webp.size();
    p.webp = webp;
    io.data = reinterpret_cast<const uint8_t*>(p.webp.data());
    io.data_size = p.webp.size();
    for (int k = 0; k < 30; ++k) {
      p.webp[absl::Uniform<int32_t>(rnd, 0, max_pos)] ^=
          1 << absl::Uniform<int32_t>(rnd, 0, 8);
    }
    // try to decode (and recover!)
    if (!ParseWebPAndVP8Headers(dec, &io, 1)) {
      const int status = VP8Status(dec);
      printf("Header: Status = %d. Message:%s\n", status,
             VP8StatusMessage(dec));
    }
    if (!VP8Decode(dec, &io)) {
      const int status = VP8Status(dec);
      printf("Decode: Status = %d. Message:%s\n", status,
             VP8StatusMessage(dec));
    }
  }
}

struct CrasherTestCase {
  const char* filename;
  bool expected_result;
  bool rgba;
};

class CrasherTest : public ::testing::TestWithParam<CrasherTestCase> {
 public:
  inline static VP8Decoder* dec_ = nullptr;
  static void SetUpTestSuite() { dec_ = VP8New(); }
  static void TearDownTestSuite() {
    VP8Delete(dec_);
    dec_ = nullptr;
  }
};

inline void RunCrasherTest(VP8Decoder* const dec,
                           const CrasherTestCase& test_case) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.filename, &webp);

  if (!test_case.rgba) {
    VP8Io io;
    CHECK(VP8InitIo(&io));
    io.data = reinterpret_cast<const uint8_t*>(webp.data());
    io.data_size = webp.size();

    // We mainly care about crashing vs. surviving in this decoding call.
    EXPECT_NO_FATAL_FAILURE(VP8Clear(dec));
    const bool ok = ParseWebPAndVP8Headers(dec, &io, 1) && VP8Decode(dec, &io);
    CHECK_EQ(ok, test_case.expected_result)
        << "unexpected result for: " << test_case.filename;
  } else {
    const uint8_t* data = reinterpret_cast<const uint8_t*>(webp.data());
    const size_t data_size = webp.size();
    int w, h;
    uint8_t* const rgba = WebPDecodeRGBA(data, data_size, &w, &h);
    CHECK_EQ(rgba != nullptr, test_case.expected_result)
        << "unexpected result for: " << test_case.filename;
    free(rgba);
  }
}

struct TruncationTestCase {
  const char* filename;
  bool full_truncation;
};

class TruncationTest : public ::testing::TestWithParam<TruncationTestCase> {
 public:
  inline static VP8Decoder* dec_ = nullptr;
  static void SetUpTestSuite() { dec_ = VP8New(); }
  static void TearDownTestSuite() {
    VP8Delete(dec_);
    dec_ = nullptr;
  }
};

inline void RunTruncationTest(VP8Decoder* const dec,
                              const TruncationTestCase& test_case) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.filename, &webp);

  if (!test_case.full_truncation) {
    VP8Io io;
    CHECK(VP8InitIo(&io));
    io.data = reinterpret_cast<const uint8_t*>(webp.data());
    io.data_size = webp.size() * 90 / 100;
    CHECK_EQ(VP8Decode(dec, &io), 0);
  } else {
    for (size_t i = 0; i < webp.size() / 2; ++i) {
      VP8Io io;
      CHECK(VP8InitIo(&io));
      io.data = reinterpret_cast<const uint8_t*>(webp.data());
      io.data_size = i;
      CHECK_EQ(VP8Decode(dec, &io), 0);
    }
  }
}

struct PutAbortTestCase {
  const char* input_name;
};

class PutAbortTest : public ::testing::TestWithParam<PutAbortTestCase> {
 public:
  inline static VP8Decoder* dec_ = nullptr;
  static void SetUpTestSuite() { dec_ = VP8New(); }
  static void TearDownTestSuite() {
    VP8Delete(dec_);
    dec_ = nullptr;
  }
};

struct PutAbortParams {
  int counter;  // counter for testing
  int state;
  bool abort_setup;      // whether to abort setup() or not
  uint8_t* some_memory;  // some allocated block of memory
};

inline uint8_t* PutAbortDummyPtr1() {
  return reinterpret_cast<uint8_t*>(reinterpret_cast<void*>(0x1234));
}

inline uint8_t* PutAbortDummyPtr2() {
  return reinterpret_cast<uint8_t*>(reinterpret_cast<void*>(0x4321));
}

inline int PutAbortSetup(VP8Io* io) {
  PutAbortParams* const p = reinterpret_cast<PutAbortParams*>(io->opaque);
  p->state = 1;
  if (p->abort_setup) {
    // teardown() won't be called if we abort here. So we must not allocate
    // some memory here, or it'll leak.
    p->some_memory = PutAbortDummyPtr2();
    return 0;
  }
  // We won't abort setup, so any later failure (decoding or in PutAbortPut())
  // will call teardown() and reclaim the following memory:
  p->some_memory = new uint8_t[137];
  return 1;
}

inline int PutAbortPut(const VP8Io* io) {
  PutAbortParams* const p = reinterpret_cast<PutAbortParams*>(io->opaque);
  p->state |= 2;
  --p->counter;
  return (p->counter > 0);
}

inline void PutAbortTearDown(const VP8Io* io) {
  PutAbortParams* const p = reinterpret_cast<PutAbortParams*>(io->opaque);
  p->state |= 4;
  delete[] p->some_memory;
  p->some_memory = nullptr;
}

inline void RunPutAbortTest(VP8Decoder* const dec,
                            const PutAbortTestCase& test_case) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(test_case.input_name, &webp);

  PutAbortParams opaque;
  opaque.abort_setup = false;

  VP8Io io;
  CHECK(VP8InitIo(&io));
  io.setup = PutAbortSetup;
  io.put = PutAbortPut;
  io.teardown = PutAbortTearDown;
  io.data = reinterpret_cast<const uint8_t*>(webp.data());
  io.data_size = webp.size();
  io.opaque = reinterpret_cast<void*>(&opaque);

  opaque.state = 0;
  opaque.counter = 0;
  opaque.some_memory = PutAbortDummyPtr1();
  CHECK(ParseWebPAndVP8Headers(dec, &io, 1));
  CHECK_EQ(opaque.state, 0);
  CHECK_EQ(opaque.counter, 0);
  CHECK_EQ(opaque.some_memory, PutAbortDummyPtr1());

  opaque.counter = io.height / 16 / 2;  // decode half of the picture then abort
  CHECK_EQ(VP8Decode(dec, &io), 0);     // check for abort
  CHECK_EQ(VP8Status(dec), VP8_STATUS_USER_ABORT);
  CHECK_EQ(opaque.counter, 0);
  CHECK_EQ(opaque.state, 7);
  CHECK_EQ(opaque.some_memory, nullptr);
  VP8Clear(dec);

  opaque.state = 0;
  opaque.counter = io.height / 16 * 2;  // never abort
  opaque.some_memory = PutAbortDummyPtr1();
  CHECK_NE(VP8Decode(dec, &io), 0);  // check ok
  CHECK_EQ(VP8Status(dec), VP8_STATUS_OK);
  CHECK_GT(opaque.counter, 0);
  CHECK_EQ(opaque.state, 7);
  CHECK_EQ(opaque.some_memory, nullptr);
  VP8Clear(dec);

  opaque.state = 0;
  opaque.counter = io.height / 16 * 2;  // never abort
  opaque.some_memory = PutAbortDummyPtr1();
  opaque.abort_setup = true;         // abort on setup
  CHECK_EQ(VP8Decode(dec, &io), 0);  // check for abort
  CHECK_EQ(VP8Status(dec), VP8_STATUS_INVALID_PARAM);
  CHECK_GT(opaque.counter, 0);
  CHECK_EQ(opaque.state, 1);
  CHECK_EQ(opaque.some_memory, PutAbortDummyPtr2());
  VP8Clear(dec);

  // Try (and fail) to decode a broken bitstream and check we don't leak memory.
  opaque.abort_setup = false;
  opaque.state = 0;
  opaque.counter = io.height / 16 * 2;  // never abort
  opaque.some_memory = PutAbortDummyPtr1();
  io.data_size /= 2;                 // truncate bitstream to trigger error
  CHECK_EQ(VP8Decode(dec, &io), 0);  // check that decoding failed
  CHECK_GT(opaque.counter, 0);
  VP8Clear(dec);
}

#endif  // WEBP_TESTS_TEST_VP8_H_
