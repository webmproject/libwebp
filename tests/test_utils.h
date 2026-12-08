// Copyright 2012 Google Inc.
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
// Useful functions and defines for tests

#ifndef WEBP_TESTS_TEST_UTILS_H_
#define WEBP_TESTS_TEST_UTILS_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "absl/crc/crc32c.h"
#include "absl/random/random.h"
#include "absl/strings/string_view.h"
#include "src/dsp/cpu.h"
#include "src/webp/decode.h"

struct WebPPicture;
struct WebPDecBuffer;
struct WebPDecoderConfig;

struct WebPData;

typedef enum {
  INCREMENTAL_NONE = 0,
  INCREMENTAL_APPEND,
  INCREMENTAL_UPDATE
} IncrementalTestType;

//------------------------------------------------------------------------------
// Should be called at beginning of tests to reset the internal pointers.

void ResetDSPFunctionPointers();

//------------------------------------------------------------------------------
#if defined(WEBP_USE_NEON)
// VP8GetCPUInfo variations: C/all (NEON)
extern const VP8CPUInfo kCPUInfosArm[2];
#define kCPUInfos kCPUInfosArm
#else
// VP8GetCPUInfo variations: C/SlowSSSE3/SSE2/SSE4.1/AVX/AVX2/all
extern const VP8CPUInfo kCPUInfosX86[6];
#define kCPUInfos kCPUInfosX86
#endif

extern "C" VP8CPUInfo VP8GetCPUInfo;

//------------------------------------------------------------------------------

int WebPIsRGB4444Mode(WEBP_CSP_MODE mode);

extern const int kModeBpp[];            // bytes-per-pixel for WEBP_CSP_MODE
extern const char* const kModeNames[];  // readable names for each WEBP_CSP_MODE

// Replicates 'upper_bits' bits to the '8-upper_bits' lower ones.
int Dither(int value, int upper_bits);

// Un-multiply 'value' by the 'alpha' transparency value.
int Remultiply(int value, int alpha);

// Convert from RGB565 or rgbA4444 toward RGBA or rgbA.
// The content of 'out' is lost.
void RGB565ToARGB(const WebPDecBuffer& in, WebPPicture* out);
// Convert from RGBA444 or rgbA4444 toward RGBA or rgbA.
// The content of 'out' is lost.
void RGBA4444ToARGB(const WebPDecBuffer& in, WebPPicture* out);

//------------------------------------------------------------------------------
// Some I/O helpers

bool SavePNG(const WebPDecBuffer* pic, const std::string& name);

bool SaveCroppedPNG(const WebPDecBuffer* pic, int top, int left, int width,
                    int height, const std::string& name);

//------------------------------------------------------------------------------
// Picture/Plane comparators

// Returns max absolute difference
int GetMaxAbsDiff(const WebPDecoderConfig* config, const WebPDecBuffer* ref,
                  bool include_boundary,
                  int snap_unit,  // 0 or 1
                  bool dump);

// Compares two planes byte-by-byte. Return true if they are the same.
bool ComparePlane(const uint8_t* src1, const uint8_t* src2, int stride1,
                  int stride2, int length, int height);

// Perform exact comparison of two ARGB[] planes, channel by channel.
// If 'exact' is false, the comparison will omit over fully transparent pixels.
// Return true if they are the same. Otherwise, stops at the first error
// encountered and returns false.
// Strides are in uint32 units.
bool CompareARGBPlane(const uint32_t* src1, const uint32_t* src2, int stride1,
                      int stride2, int width, int height, bool exact);

//------------------------------------------------------------------------------
// Get a uniform random number between a and b

static inline int32_t Uniform(absl::BitGen* const rnd, int32_t a, int32_t b) {
  return a > b ? 0 : a + absl::Uniform<int32_t>(*rnd, 0, b - a);
}

//------------------------------------------------------------------------------
// String writer (picture.custom_ptr should be a 'string*' pointer)

int WebPStringWrite(const uint8_t* data, size_t data_size,
                    const WebPPicture* picture);

//------------------------------------------------------------------------------
// Allocate a picture and fill it with random values (seeded with 'seed' value).
// Returns false in case of allocation failure.

bool FillRandom(WebPPicture* pic, uint32_t seed);

//------------------------------------------------------------------------------
// Read test file (resolved via GetTestDataPath) to WebPData.
// 'data' should later be freed using "delete[] data.bytes".

void ReadData(const std::string& filename, WebPData* data);

//------------------------------------------------------------------------------
// Get CRC32C checksum from given data, coming in various containers.

inline absl::crc32c_t ExtendCRC32C(absl::crc32c_t crc, const void* bytes,
                                   size_t size) {
  if (size == 0) return crc;
  return absl::ExtendCrc32c(
      crc, absl::string_view(static_cast<const char*>(bytes), size));
}

std::string GetCRC32C(absl::string_view str);
std::string GetCRC32C(const uint8_t* bytes, size_t size);
std::string GetCRC32C(const WebPData& data);

template <typename T>
std::string GetCRC32C(const std::unique_ptr<T[]>& v, size_t size) {
  return GetCRC32C(reinterpret_cast<const uint8_t*>(v.get()),
                   size * sizeof(v[0]));
}

template <typename T>
std::string GetCRC32C(const std::vector<T>& v) {
  return GetCRC32C(reinterpret_cast<const uint8_t*>(v.data()),
                   v.size() * sizeof(v[0]));
}

template <size_t SIZE, typename T>
std::string GetCRC32C(const T (&src)[SIZE]) {  // note the '&' !
  return GetCRC32C(reinterpret_cast<const uint8_t*>(&src[0]), sizeof(src));
}

//------------------------------------------------------------------------------
// Log helper.

std::string GetCPUInfoStr(VP8CPUInfo cpu_info);

//------------------------------------------------------------------------------

#endif  // WEBP_TESTS_TEST_UTILS_H_
