// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Trampoline toward the open-sourced command-line tools, with the ability to
// create instances in multiple threads.

#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/check.h"
#include "src/utils/thread_utils.h"

#if defined(_WIN32) && defined(_UNICODE)
#include <cstddef>
#include <string>

#include "examples/unicode.h"

namespace {

std::vector<std::wstring> BuildWideArgv(int argc, const char* argv[]) {
  std::vector<std::wstring> wide(argc);
  for (int i = 0; i < argc; ++i) {
    if (argv[i] == nullptr) continue;
    const int len = MultiByteToWideChar(CP_ACP, 0, argv[i], -1, nullptr, 0);
    if (len > 0) {
      wide[i].resize(len);
      MultiByteToWideChar(CP_ACP, 0, argv[i], -1, &wide[i][0], len);
      wide[i].pop_back();
    }
  }
  return wide;
}

}  // namespace

#undef INIT_WARGV
#undef GET_WARGV
#undef FREE_WARGV
// absl::ParseCommandLine strips Abseil flags before calling exec_main(), so
// GetCommandLineW() no longer matches the shortened argc/argv. Build wide
// arguments from argv directly while preserving W_CHAR == wchar_t to match
// exampleutil, imagedec, and imageenc.
#define INIT_WARGV(ARGC, ARGV)                                \
  const std::vector<std::wstring> wargv_storage =             \
      BuildWideArgv((ARGC), (ARGV));                          \
  std::vector<const W_CHAR*> wargv(wargv_storage.size());     \
  for (std::size_t wi = 0; wi < wargv_storage.size(); ++wi) { \
    wargv[wi] = wargv_storage[wi].c_str();                    \
  }
#define GET_WARGV(UNUSED, C) wargv[C]
#define FREE_WARGV()
#endif  // defined(_WIN32) && defined(_UNICODE)

#ifdef BUILD_ENC
#define main exec_main
#include "examples/cwebp.c"
#undef main
#else
#define main exec_main
#include "examples/dwebp.c"
#undef main
#endif

ABSL_FLAG(int, num_threads, 1,
          "Number of threads to create and run instances in.");
ABSL_FLAG(int, num_loops, 1, "Number of conversions to perform per-thread.");

namespace {

struct ThreadContext {
  int argc;
  const char** argv;
  int num_loops;
};

int RunLoop(void* data1, void* /*data2*/) {
  const auto* const ctx = static_cast<const ThreadContext*>(data1);
  for (int i = 0; i < ctx->num_loops; ++i) {
    if (exec_main(ctx->argc, ctx->argv) != 0) return 0;
  }
  return 1;
}

}  // namespace

int main(int argc, char* argv[]) {
  std::vector<char*> args = absl::ParseCommandLine(argc, argv);
  const int num_threads = absl::GetFlag(FLAGS_num_threads);
  const int num_loops = absl::GetFlag(FLAGS_num_loops);
  CHECK_GE(num_threads, 1);
  CHECK_GE(num_loops, 1);

  ThreadContext ctx = {
      static_cast<int>(args.size()),
      const_cast<const char**>(args.data()),
      num_loops,
  };

  const WebPWorkerInterface* const winterface = WebPGetWorkerInterface();
  std::vector<WebPWorker> workers(num_threads);
  for (int n = 0; n < num_threads; ++n) {
    winterface->Init(&workers[n]);
    workers[n].data1 = &ctx;
    workers[n].data2 = nullptr;
    workers[n].hook = RunLoop;
    CHECK(winterface->Reset(&workers[n]));
  }

  // Launch all pre-spawned workers back-to-back to maximize initialization
  // contention, where there have been problems in the past.
  for (int n = 0; n < num_threads; ++n) {
    winterface->Launch(&workers[n]);
  }

  int ok = 1;
  for (int n = 0; n < num_threads; ++n) {
    ok &= winterface->Sync(&workers[n]);
    winterface->End(&workers[n]);
  }

  return !ok;
}
