// Copyright 2012 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Misc. common utility functions
//
// Authors: Skal (pascal.massimino@gmail.com)
//          Urvang (urvang@google.com)

#ifndef WEBP_UTILS_UTILS_H_
#define WEBP_UTILS_UTILS_H_

#ifdef HAVE_CONFIG_H
#include "src/webp/config.h"
#endif

#include <assert.h>
#include <limits.h>

#include "src/utils/bounds_safety.h"
#include "src/webp/format_constants.h"
#include "src/webp/mux_types.h"
#include "src/webp/types.h"

WEBP_ASSUME_UNSAFE_INDEXABLE_ABI

#ifdef __cplusplus
extern "C" {
#endif

// Assigns size then bytes. With WEBP_COUNTED_BY_OR_NULL(size) on bytes,
// capacity must be set before the pointer so the counted_by relationship
// stays valid (same order as MemBuffer Remap).
static WEBP_INLINE void WebPDataSet(WebPData* webp_data,
                                    const uint8_t* WEBP_COUNTED_BY_OR_NULL(size)
                                        bytes,
                                    size_t size) {
  if (webp_data != NULL) {
    webp_data->size = size;
    webp_data->bytes = bytes;
  }
}

//------------------------------------------------------------------------------
// Memory allocation

// This is the maximum memory amount that libwebp will ever try to allocate.
#ifndef WEBP_MAX_ALLOCABLE_MEMORY
#if SIZE_MAX > (1ULL << 34)
#define WEBP_MAX_ALLOCABLE_MEMORY (1ULL << 34)
#else
// For 32-bit targets keep this below INT_MAX to avoid valgrind warnings.
#define WEBP_MAX_ALLOCABLE_MEMORY ((1ULL << 31) - (1 << 16))
#endif
#endif  // WEBP_MAX_ALLOCABLE_MEMORY

#ifdef SIZE_MAX
#define WEBP_SIZE_MAX SIZE_MAX
#else
#define WEBP_SIZE_MAX (~(size_t)0)
#endif

#ifdef PTRDIFF_MAX
#define WEBP_PTRDIFF_MAX PTRDIFF_MAX
#else
#define WEBP_PTRDIFF_MAX ((ptrdiff_t)(WEBP_SIZE_MAX >> 1))
#endif

#ifdef UINTPTR_MAX
#define WEBP_UINTPTR_MAX UINTPTR_MAX
#else
#define WEBP_UINTPTR_MAX ((uintptr_t)-1)
#endif

WEBP_NODISCARD static WEBP_INLINE int CheckSizeOverflow(uint64_t size) {
  return size == (size_t)size;
}

// size-checking safe malloc/calloc: verify that the requested size is not too
// large, or return NULL. You don't need to call these for constructs like
// malloc(sizeof(foo)), but only if there's picture-dependent size involved
// somewhere (like: malloc(num_pixels * sizeof(*something))). That's why this
// safe malloc() borrows the signature from calloc(), pointing at the dangerous
// underlying multiply involved.
WEBP_NODISCARD WEBP_EXTERN void* WEBP_SIZED_BY_OR_NULL(nmemb* size)
    WebPSafeMalloc(uint64_t nmemb, size_t size);
// Note that WebPSafeCalloc() expects the second argument type to be 'size_t'
// in order to favor the "calloc(num_foo, sizeof(foo))" pattern.
WEBP_NODISCARD WEBP_EXTERN void* WEBP_SIZED_BY_OR_NULL(nmemb* size)
    WebPSafeCalloc(uint64_t nmemb, size_t size);

// Companion deallocation function to the above allocations.
WEBP_EXTERN void WebPSafeFree(void* const ptr);

//------------------------------------------------------------------------------
// Alignment

#define WEBP_ALIGN_CST 31
#define WEBP_ALIGN(PTR) \
  (((uintptr_t)(PTR) + WEBP_ALIGN_CST) & ~(uintptr_t)WEBP_ALIGN_CST)

// Returns true if 'PTR' is aligned to the boundary required by 'TYPE', and
// false if sizeof(TYPE) is not a power of 2.
// Note: 'TYPE' should be a primitive scalar or pointer type whose alignment
// requirement equals its size. Avoid passing aggregate struct types to this
// macro as sizeof(TYPE) may not equal its alignment requirement.
#define WEBP_IS_ALIGNED(PTR, TYPE)             \
  ((sizeof(TYPE) & (sizeof(TYPE) - 1)) == 0 && \
   ((uintptr_t)(PTR) & (sizeof(TYPE) - 1)) == 0)

#include <string.h>
// memcpy() is the safe way of moving potentially unaligned 32b memory.
static WEBP_INLINE uint32_t WebPMemToUint32(const uint8_t* const ptr) {
  uint32_t A;
  WEBP_UNSAFE_MEMCPY(&A, ptr, sizeof(A));
  return A;
}

static WEBP_INLINE int32_t WebPMemToInt32(const uint8_t* const ptr) {
  return (int32_t)WebPMemToUint32(ptr);
}

static WEBP_INLINE void WebPUint32ToMem(uint8_t* const ptr, uint32_t val) {
  WEBP_UNSAFE_MEMCPY(ptr, &val, sizeof(val));
}

static WEBP_INLINE void WebPInt32ToMem(uint8_t* const ptr, int val) {
  WebPUint32ToMem(ptr, (uint32_t)val);
}

//------------------------------------------------------------------------------
// Reading/writing data.

// Read 16, 24 or 32 bits stored in little-endian order.
static WEBP_INLINE int GetLE16(const uint8_t* const WEBP_COUNTED_BY(2) data) {
  return (int)(data[0] << 0) | (data[1] << 8);
}

static WEBP_INLINE int GetLE24(const uint8_t* const WEBP_COUNTED_BY(3) data) {
  return GetLE16(data) | (data[2] << 16);
}

static WEBP_INLINE uint32_t GetLE32(const uint8_t* const WEBP_COUNTED_BY(4)
                                        data) {
  return GetLE16(data) | ((uint32_t)GetLE16(data + 2) << 16);
}

// Store 16, 24 or 32 bits in little-endian order.
static WEBP_INLINE void PutLE16(uint8_t* const WEBP_COUNTED_BY(2) data,
                                int val) {
  assert(val >= 0 && val < (1 << 16));
  data[0] = (val >> 0) & 0xff;
  data[1] = (val >> 8) & 0xff;
}

static WEBP_INLINE void PutLE24(uint8_t* const WEBP_COUNTED_BY(3) data,
                                int val) {
  assert(val >= 0 && val < (1 << 24));
  PutLE16(data, val & 0xffff);
  data[2] = (val >> 16) & 0xff;
}

static WEBP_INLINE void PutLE32(uint8_t* const WEBP_COUNTED_BY(4) data,
                                uint32_t val) {
  PutLE16(data, (int)(val & 0xffff));
  PutLE16(data + 2, (int)(val >> 16));
}

// use GNU builtins where available.
#if defined(__GNUC__) && \
    ((__GNUC__ == 3 && __GNUC_MINOR__ >= 4) || __GNUC__ >= 4)
// Returns (int)floor(log2(n)). n must be > 0.
static WEBP_INLINE int BitsLog2Floor(uint32_t n) {
  assert(n != 0);
  return 31 ^ __builtin_clz(n);
}
// Counts the number of trailing zeroes. n must be > 0.
static WEBP_INLINE int BitsCtz(uint32_t n) {
  assert(n != 0);
  return __builtin_ctz(n);
}
#elif defined(_MSC_VER) && _MSC_VER > 1310 && \
    (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#pragma intrinsic(_BitScanReverse)
#pragma intrinsic(_BitScanForward)

// Returns (int)floor(log2(n)). n must be > 0.
static WEBP_INLINE int BitsLog2Floor(uint32_t n) {
  unsigned long first_set_bit;  // NOLINT (runtime/int)
  assert(n != 0);
  _BitScanReverse(&first_set_bit, n);
  return first_set_bit;
}
// Counts the number of trailing zeroes. n must be > 0.
static WEBP_INLINE int BitsCtz(uint32_t n) {
  unsigned long first_set_bit;  // NOLINT (runtime/int)
  assert(n != 0);
  _BitScanForward(&first_set_bit, n);
  return first_set_bit;
}
#else                           // default: use the (slow) C-version.
#define WEBP_HAVE_SLOW_CLZ_CTZ  // signal that the Clz/Ctz function are slow
// Returns 31 ^ clz(n) = log2(n). This is the default C-implementation, either
// based on table or not. Can be used as fallback if clz() is not available.
#define WEBP_NEED_LOG_TABLE_8BIT
extern const uint8_t WebPLogTable8bit[256];
static WEBP_INLINE int WebPLog2FloorC(uint32_t n) {
  int log_value = 0;
  assert(n != 0);
  while (n >= 256) {
    log_value += 8;
    n >>= 8;
  }
  return log_value + WebPLogTable8bit[n];
}

// Returns (int)floor(log2(n)). n must be > 0.
static WEBP_INLINE int BitsLog2Floor(uint32_t n) { return WebPLog2FloorC(n); }

// Counts the number of trailing zeroes. n must be > 0.
static WEBP_INLINE int BitsCtz(uint32_t n) {
  int i;
  assert(n != 0);
  for (i = 0; i < 32; ++i, n >>= 1) {
    if (n & 1) return i;
  }
  return 32;
}

#endif

//------------------------------------------------------------------------------
// Pixel copying.

struct WebPPicture;

// Returns 1 if |stride| >= step * width and stride != INT_MIN, 0 otherwise.
// INT_MIN is rejected because it cannot be negated without signed overflow
// (e.g., in WebPFlipBuffer()).
WEBP_NODISCARD static WEBP_INLINE int CheckStride(int stride, int step,
                                                  int width) {
  uint64_t min_stride, abs_stride;
  if (width <= 0 || step <= 0 || stride == INT_MIN) return 0;
  min_stride = (uint64_t)step * (uint64_t)width;
  abs_stride = (stride < 0) ? (uint64_t)-stride : (uint64_t)stride;
  return (abs_stride >= min_stride);
}

// Returns 1 if 'ptr' is non-NULL and its byte stride ('byte_stride', in bytes),
// buffer size ('buf_size'), and memory address bounds are valid for a plane of
// width x height pixels with 'step' bytes per pixel, 0 otherwise.
// Note: unlike CheckMemoryBounds(), this rejects ptr == NULL, takes a byte
// stride rather than an element stride, and enforces 'buf_size'.
WEBP_NODISCARD static WEBP_INLINE int CheckPlaneBounds(const void* ptr,
                                                       int byte_stride,
                                                       int step, int width,
                                                       int height,
                                                       size_t buf_size) {
  uint64_t abs_stride, row_span, width_bytes, total_bytes, addr, addr_max;

  if (ptr == NULL || height <= 0 || !CheckStride(byte_stride, step, width)) {
    return 0;
  }

  abs_stride =
      (byte_stride < 0) ? (uint64_t)-byte_stride : (uint64_t)byte_stride;
  row_span = (uint64_t)(height - 1) * abs_stride;
  width_bytes = (uint64_t)width * step;

  // Check that the total plane size fits in addressable limits
  // (WEBP_PTRDIFF_MAX) and within 'buf_size'.
  // CheckStride() already guarantees width_bytes <= abs_stride <= INT_MAX <=
  // WEBP_PTRDIFF_MAX.
  if (row_span > (uint64_t)WEBP_PTRDIFF_MAX - width_bytes) {
    return 0;
  }

  total_bytes = row_span + width_bytes;
  if (total_bytes > buf_size) return 0;

#if defined(__aarch64__) || defined(_M_ARM64)
  // Mask off AArch64 Top-Byte Ignore (TBI) pointer tags (e.g. HWASan / MTE) so
  // wraparound checks operate on the 56-bit untagged virtual address space.
  addr_max = ((uint64_t)1 << 56) - 1;
  addr = (uint64_t)(uintptr_t)ptr & addr_max;
#else
  addr_max = (uint64_t)WEBP_UINTPTR_MAX;
  addr = (uint64_t)(uintptr_t)ptr;
#endif
  if (addr == 0) return 0;
  if (byte_stride >= 0) {
    if (total_bytes > addr_max || addr > addr_max - total_bytes) return 0;
  } else {
    if (row_span > 0 && addr <= row_span) return 0;
    if (width_bytes > addr_max || addr > addr_max - width_bytes) return 0;
  }
  return 1;
}

// Returns 1 if 'ptr' is NULL (for optional/unallocated planes), or if element
// 'stride' (in units of 'step' bytes) and memory address bounds are valid for
// a plane of width x height pixels with 'step' bytes per pixel, 0 otherwise.
// Note: unlike CheckPlaneBounds(), this accepts ptr == NULL, scales 'stride' by
// 'step', and does not enforce a caller buffer size (passes WEBP_SIZE_MAX).
WEBP_NODISCARD static WEBP_INLINE int CheckMemoryBounds(const void* ptr,
                                                        int stride, int step,
                                                        int width, int height) {
  if (ptr == NULL) return 1;
  if (step <= 0 || stride > INT_MAX / step || stride < -INT_MAX / step) {
    return 0;
  }
  return CheckPlaneBounds(ptr, stride * step, step, width, height,
                          WEBP_SIZE_MAX);
}

// Copy width x height pixels from 'src' to 'dst' honoring the strides.
WEBP_EXTERN void WebPCopyPlane(const uint8_t* src, int src_stride, uint8_t* dst,
                               int dst_stride, int width, int height);

// Copy ARGB pixels from 'src' to 'dst' honoring strides. 'src' and 'dst' are
// assumed to be already allocated and using ARGB data.
WEBP_EXTERN void WebPCopyPixels(const struct WebPPicture* const src,
                                struct WebPPicture* const dst);

//------------------------------------------------------------------------------
// Unique colors.

// Returns count of unique colors in 'pic', assuming pic->use_argb is true.
// If the unique color count is more than MAX_PALETTE_SIZE, returns
// MAX_PALETTE_SIZE+1.
// If 'palette' is not NULL and number of unique colors is less than or equal to
// MAX_PALETTE_SIZE, also outputs the actual unique colors into 'palette'.
// Note: 'palette' is assumed to be an array already allocated with at least
// MAX_PALETTE_SIZE elements.
// TODO(vrabaud) remove whenever we can break the ABI.
WEBP_EXTERN int WebPGetColorPalette(
    const struct WebPPicture* const pic,
    uint32_t* const WEBP_COUNTED_BY_OR_NULL(MAX_PALETTE_SIZE) palette);

//------------------------------------------------------------------------------

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // WEBP_UTILS_UTILS_H_
