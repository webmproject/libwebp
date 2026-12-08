// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <string>

#include "absl/log/check.h"
#include "absl/strings/str_cat.h"
#include "gtest/gtest.h"
#include "src/utils/thread_utils.h"

namespace {

int ThreadHook(void* /*arg1*/, void* return_value) {
  return *reinterpret_cast<int*>(return_value);
}

void Run(WebPWorker* worker, bool synchronous) {
  if (synchronous) {
    WebPGetWorkerInterface()->Execute(worker);
  } else {
    WebPGetWorkerInterface()->Launch(worker);
  }
}

}  // namespace

TEST(TestWorkerInterface, EndWithoutSync) {
  // Create a large number of threads to increase the chances of detecting a
  // race. Doing more work in the hook is no guarantee as any race would occur
  // post hook execution in the main thread loop driver.
  static const int kNumWorkers = 64;
  WebPWorker workers[kNumWorkers];
  int return_value[kNumWorkers];

  for (int n = 0; n < kNumWorkers; ++n) {
    WebPGetWorkerInterface()->Init(&workers[n]);
    return_value[n] = 1;  // return successfully from the hook
    workers[n].hook = ThreadHook;
    workers[n].data2 = &return_value[n];
  }

  for (const bool synchronous : {false, true}) {
    SCOPED_TRACE(absl::StrCat("synchronous: ", synchronous));
    for (int i = 0; i < 2; ++i) {
      for (int n = 0; n < kNumWorkers; ++n) {
        EXPECT_NE(WebPGetWorkerInterface()->Reset(&workers[n]), 0);
      }

      for (int n = 0; n < kNumWorkers; ++n) {
        ::Run(&workers[n], synchronous);
      }

      for (int n = kNumWorkers - 1; n >= 0; --n) {
        WebPGetWorkerInterface()->End(&workers[n]);
      }
    }
  }
}

TEST(TestWorkerInterface, TestAPI) {
  CHECK_EQ(WebPSetWorkerInterface(NULL), 0);
  CHECK(WebPGetWorkerInterface() != NULL);
  for (int i = 0; i < 6; ++i) {
    WebPWorkerInterface worker = *WebPGetWorkerInterface();
    switch (i) {
      default:
      case 0:
        worker.Init = NULL;
        break;
      case 1:
        worker.Reset = NULL;
        break;
      case 2:
        worker.Sync = NULL;
        break;
      case 3:
        worker.Launch = NULL;
        break;
      case 4:
        worker.Execute = NULL;
        break;
      case 5:
        worker.End = NULL;
        break;
    }
    CHECK_EQ(WebPSetWorkerInterface(&worker), 0);
  }
}
