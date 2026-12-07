// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Regression test verifying that ImgIoUtilReadFromStdin() checks for size_t
// overflow when doubling its buffer size before calling
// realloc(input, max_size + extra_size + 1).

#include <cinttypes>  // IWYU pragma: keep (before namespace for imaxdiv)
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "gtest/gtest.h"

namespace {

// Dummy buffer returned by FakeRealloc() so we can simulate allocations up to
// SIZE_MAX / 2 + 1 across ~50 doubling iterations without allocating real RAM.
uint8_t g_dummy_buf[1];
size_t g_last_realloc_size = 0;
bool g_realloc_overflowed = false;

// Tracks the requested allocation size on each doubling iteration. If
// max_size + extra_size + 1 wraps around size_t (e.g. to 1 when max_size and
// extra_size reach 1ULL << 63), 'size' will be smaller than the previous
// allocation size.
void* FakeRealloc(void* ptr, size_t size) {
  (void)ptr;
  if (size < g_last_realloc_size) {
    g_realloc_overflowed = true;
    return nullptr;
  }
  g_last_realloc_size = size;
  return g_dummy_buf;
}

// Pretends that every fread() call fills the requested 'nmemb' bytes from stdin
// so ImgIoUtilReadFromStdin() continues doubling max_size.
size_t FakeFread(void* ptr, size_t size, size_t nmemb, FILE* stream) {
  (void)ptr;
  (void)size;
  (void)stream;
  return nmemb;
}

// Simulates an infinite stream with no EOF or read errors.
int FakeFeof(FILE* stream) {
  (void)stream;
  return 0;
}

int FakeFerror(FILE* stream) {
  (void)stream;
  return 0;
}

// No-op since FakeRealloc() returns the static g_dummy_buf.
void FakeFree(void* ptr) { (void)ptr; }

// Include imageio_util.c directly with stdio/stdlib functions redirected to
// the fakes above so ImgIoUtilReadFromStdin() is tested in isolation.
#define realloc FakeRealloc
#define fread FakeFread
#define feof FakeFeof
#define ferror FakeFerror
#define free FakeFree
#include "imageio/imageio_util.c"
#undef realloc
#undef fread
#undef feof
#undef ferror
#undef free

TEST(StdinTest, ReadFromStdinOverflow) {
  const uint8_t* data = nullptr;
  size_t data_size = 0;
  g_last_realloc_size = 0;
  g_realloc_overflowed = false;
  // ImgIoUtilReadFromStdin() should detect that max_size + extra_size + 1
  // would overflow size_t and abort with an error before calling realloc().
  EXPECT_FALSE(ImgIoUtilReadFromStdin(&data, &data_size));
  EXPECT_FALSE(g_realloc_overflowed);
}

}  // namespace
