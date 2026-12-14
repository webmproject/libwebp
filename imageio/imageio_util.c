// Copyright 2016 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
//  Utility functions used by the image decoders.
//

#include "./imageio_util.h"

#if defined(_WIN32)
#include <fcntl.h>  // for _O_BINARY
#include <io.h>     // for _setmode()
#endif
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../examples/unicode.h"
#include "webp/types.h"

#ifdef SIZE_MAX
#define IMGIO_SIZE_MAX SIZE_MAX
#else
#define IMGIO_SIZE_MAX (~(size_t)0)
#endif

#ifdef PTRDIFF_MAX
#define IMGIO_PTRDIFF_MAX PTRDIFF_MAX
#else
#define IMGIO_PTRDIFF_MAX ((ptrdiff_t)(IMGIO_SIZE_MAX >> 1))
#endif

#ifdef UINTPTR_MAX
#define IMGIO_UINTPTR_MAX UINTPTR_MAX
#else
#define IMGIO_UINTPTR_MAX ((uintptr_t)-1)
#endif

// -----------------------------------------------------------------------------
// File I/O

FILE* ImgIoUtilSetBinaryMode(FILE* file) {
#if defined(_WIN32)
  if (_setmode(_fileno(file), _O_BINARY) == -1) {
    fprintf(stderr, "Failed to reopen file in O_BINARY mode.\n");
    return NULL;
  }
#endif
  return file;
}

int ImgIoUtilReadFromStdin(const uint8_t** data, size_t* data_size) {
  static const size_t kBlockSize = 16384;  // default initial size
  size_t max_size = 0;
  size_t size = 0;
  uint8_t* input = NULL;

  if (data == NULL || data_size == NULL) return 0;
  *data = NULL;
  *data_size = 0;

  if (!ImgIoUtilSetBinaryMode(stdin)) return 0;

  while (!feof(stdin)) {
    void* new_data;
    // We double the buffer size each time and read as much as possible.
    const size_t extra_size = (max_size == 0) ? kBlockSize : max_size;
    // Leave room for the terminating '\0' without wrapping the allocation size.
    if (max_size >= (size_t)(-1) - extra_size) goto Error;
    // we allocate one extra byte for the \0 terminator
    new_data = realloc(input, max_size + extra_size + 1);
    if (new_data == NULL) goto Error;
    input = (uint8_t*)new_data;
    max_size += extra_size;
    size += fread(input + size, 1, extra_size, stdin);
    if (size < max_size) break;
  }
  if (ferror(stdin)) goto Error;
  if (input != NULL) input[size] = '\0';  // convenient 0-terminator
  *data = input;
  *data_size = size;
  return 1;

Error:
  free(input);
  fprintf(stderr, "Could not read from stdin\n");
  return 0;
}

int ImgIoUtilReadFile(const char* const file_name, const uint8_t** data,
                      size_t* data_size) {
  int ok;
  uint8_t* file_data;
  size_t file_size;
  FILE* in;
  const int from_stdin = (file_name == NULL) || !WSTRCMP(file_name, "-");

  if (from_stdin) return ImgIoUtilReadFromStdin(data, data_size);

  if (data == NULL || data_size == NULL) return 0;
  *data = NULL;
  *data_size = 0;

  in = WFOPEN(file_name, "rb");
  if (in == NULL) {
    WFPRINTF(stderr, "cannot open input file '%s'\n", (const W_CHAR*)file_name);
    return 0;
  }
  fseek(in, 0, SEEK_END);
  file_size = ftell(in);
  if (file_size == (size_t)-1) {
    fclose(in);
    WFPRINTF(stderr, "error getting size of '%s'\n", (const W_CHAR*)file_name);
    return 0;
  }
  fseek(in, 0, SEEK_SET);
  // we allocate one extra byte for the \0 terminator
  file_data = (uint8_t*)WebPMalloc(file_size + 1);
  if (file_data == NULL) {
    fclose(in);
    WFPRINTF(stderr, "memory allocation failure when reading file %s\n",
             (const W_CHAR*)file_name);
    return 0;
  }
  ok = (fread(file_data, file_size, 1, in) == 1);
  fclose(in);

  if (!ok) {
    WFPRINTF(stderr, "Could not read %d bytes of data from file %s\n",
             (int)file_size, (const W_CHAR*)file_name);
    WebPFree(file_data);
    return 0;
  }
  file_data[file_size] = '\0';  // convenient 0-terminator
  *data = file_data;
  *data_size = file_size;
  return 1;
}

// -----------------------------------------------------------------------------

int ImgIoUtilWriteFile(const char* const file_name, const uint8_t* data,
                       size_t data_size) {
  int ok;
  FILE* out;
  const int to_stdout = (file_name == NULL) || !WSTRCMP(file_name, "-");

  if (data == NULL) {
    return 0;
  }
  out = to_stdout ? ImgIoUtilSetBinaryMode(stdout) : WFOPEN(file_name, "wb");
  if (out == NULL) {
    WFPRINTF(stderr, "Error! Cannot open output file '%s'\n",
             (const W_CHAR*)file_name);
    return 0;
  }
  ok = (fwrite(data, data_size, 1, out) == 1);
  if (out != stdout) fclose(out);
  return ok;
}

// -----------------------------------------------------------------------------

void ImgIoUtilCopyPlane(const uint8_t* src, int src_stride, uint8_t* dst,
                        int dst_stride, int width, int height) {
  int y;
  if (src == NULL || dst == NULL || width <= 0 || height <= 0) return;
  for (y = 0; y < height; ++y, src += (y < height) ? src_stride : 0,
      dst += (y < height) ? dst_stride : 0) {
    memcpy(dst, src, width * sizeof(*dst));
  }
}

// -----------------------------------------------------------------------------

int ImgIoUtilCheckSizeArgumentsOverflow(uint64_t stride, size_t height) {
  // Check that 'stride' is representable as a non-negative int:
  if (stride > INT_MAX) return 0;
  if (stride > 0 && height > IMGIO_SIZE_MAX / stride) return 0;
#if defined(WEBP_MAX_IMAGE_SIZE)
  if (stride * height > WEBP_MAX_IMAGE_SIZE) return 0;
#endif
  return 1;
}

// Standalone plane bounds helper for imageio, which only links public
// WEBP_EXTERN symbols and cannot reach internal libwebp helpers in shared or
// Android builds.
int ImgIoUtilCheckPlaneBounds(const void* ptr, int byte_stride, int step,
                              int width, int height, size_t buf_size) {
  uint64_t min_stride, abs_stride, row_span, width_bytes, total_bytes, addr,
      addr_max;

  if (ptr == NULL || width <= 0 || height <= 0 || step <= 0 ||
      byte_stride == INT_MIN) {
    return 0;
  }

  min_stride = (uint64_t)step * (uint64_t)width;
  abs_stride =
      (byte_stride < 0) ? (uint64_t)-byte_stride : (uint64_t)byte_stride;
  if (abs_stride < min_stride) return 0;

  row_span = (uint64_t)(height - 1) * abs_stride;
  width_bytes = min_stride;
  if (row_span > (uint64_t)IMGIO_PTRDIFF_MAX - width_bytes) {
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
  addr_max = (uint64_t)IMGIO_UINTPTR_MAX;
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

// -----------------------------------------------------------------------------
