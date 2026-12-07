// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
//  Tests for multithread

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "absl/base/attributes.h"
#include "absl/base/const_init.h"
#include "absl/cleanup/cleanup.h"
#include "absl/synchronization/mutex.h"
#include "gtest/gtest.h"
#include "src/dec/vp8_dec.h"
#include "src/utils/thread_utils.h"
#include "src/webp/decode.h"
#include "tests/file_utils.h"

//-----------------------------------------------------------------------------
//  Test to specifically exercise fix of bug at
//  https://bugs.chromium.org/p/webp/issues/detail?id=385#c3

static const std::array<uint8_t, 59> kImg = {
    0x56, 0x03, 0x00, 0x9D, 0x01, 0x2A, 0x23, 0x42, 0x20, 0x00, 0x00, 0x20,
    0x20, 0x00, 0x00, 0x00, 0x00, 0xEF, 0xEF, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x24, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF};

class ThreadTest : public ::testing::TestWithParam<bool> {};

TEST_P(ThreadTest, TestThread) {
  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  const auto config_cleaner =
      absl::MakeCleanup([&config] { WebPFreeDecBuffer(&config.output); });
  config.options.use_threads = 1;

  WebPIDecoder* idec = WebPIDecode(kImg.data(), kImg.size(), &config);
  ASSERT_NE(idec, nullptr);

  if (GetParam()) {
    (void)WebPIUpdate(idec, kImg.data(), kImg.size());
  } else {
    (void)WebPIAppend(idec, kImg.data(), kImg.size());
  }

  WebPIDelete(idec);
}

INSTANTIATE_TEST_SUITE_P(ThreadTestInstantation, ThreadTest, ::testing::Bool());

//-----------------------------------------------------------------------------
// Counting teardown() calls. Concerns IDecError() called after
// VP8ExitCritical() failure. A large picture must be used to enable
// multithreading.

namespace {

// Overridden worker interface to simulate a failure at counted Sync step
int (*Sync)(WebPWorker* const worker);
int sync_counter;
ABSL_CONST_INIT absl::Mutex sync_counter_mutex(absl::kConstInit);
int fail_sync_at_count;

int OverriddenSync(WebPWorker* const worker) {
  const absl::WriterMutexLock lock(sync_counter_mutex);
  ++sync_counter;
  // Call original hook but simulate failure when needed for test
  return Sync(worker) && (sync_counter != fail_sync_at_count);
}

// Counting teardown() calls, should be exactly one
void IncrementTeardown(const VP8Io* const io) {
  int* const teardown_counter = reinterpret_cast<int*>(io->opaque);
  ++*teardown_counter;
}

void CountTeardownCalls(const uint8_t* const webp_data, size_t webp_size,
                        WebPDecoderConfig* const config, int fail_sync_at,
                        int* const nb_user_abort) {
  {
    const absl::WriterMutexLock lock(sync_counter_mutex);
    fail_sync_at_count = fail_sync_at;
    sync_counter = 0;
  }

  WebPIDecoder* const idec = WebPIDecode(webp_data, webp_size, config);
  ASSERT_NE(idec, nullptr);
  const auto idec_cleaner = absl::MakeCleanup([idec] { WebPIDelete(idec); });

  int teardown_counter = 0;
  ASSERT_TRUE(WebPISetIOHooks(idec, nullptr, nullptr, IncrementTeardown,
                              reinterpret_cast<void*>(&teardown_counter)));

  // This may or may not USER_ABORT depending on the total number of Sync()
  // calls compared to fail_sync_at
  VP8StatusCode status = WebPIAppend(idec, webp_data, webp_size);
  ASSERT_TRUE((status == VP8_STATUS_OK) || (status == VP8_STATUS_USER_ABORT))
      << "Status: " << status;
  if (status == VP8_STATUS_USER_ABORT) {
    if (nb_user_abort != nullptr) ++*nb_user_abort;
  }

  ASSERT_EQ(teardown_counter, 1) << "Fail at " << fail_sync_at << " Sync calls";
}

void TestTeardownCallsCount(const std::string& input_webp, int fail_sync_from,
                            int fail_sync_to, int* const nb_user_abort) {
  const WebPWorkerInterface default_interface = *WebPGetWorkerInterface();
  WebPWorkerInterface interface = *WebPGetWorkerInterface();
  Sync = interface.Sync;  // Save the original hook for later call
  interface.Sync = OverriddenSync;
  EXPECT_TRUE(WebPSetWorkerInterface(&interface));
  const auto interface_cleaner = absl::MakeCleanup([default_interface] {
    EXPECT_TRUE(WebPSetWorkerInterface(&default_interface));
  });

  std::string input_image;
  testing::ReadTestFileToStringOrDie(input_webp, &input_image);

  const size_t webp_size = input_image.size();
  const uint8_t* const webp_data =
      reinterpret_cast<const uint8_t*>(input_image.data());

  WebPDecoderConfig config;
  ASSERT_TRUE(WebPInitDecoderConfig(&config));
  const auto config_cleaner =
      absl::MakeCleanup([&config] { WebPFreeDecBuffer(&config.output); });
  config.options.use_threads = 1;

  for (int at = fail_sync_from; at <= fail_sync_to; ++at) {
    CountTeardownCalls(webp_data, webp_size, &config, at, nb_user_abort);
  }
}

}  //  namespace

TEST(ThreadTest, TestTeardownCallsCountPlacebo) {
  int nb_user_abort = 0;
  TestTeardownCallsCount("bryce.webp", -1, -1, &nb_user_abort);
  EXPECT_EQ(nb_user_abort, 0);  // No simulated Sync() failure
}

TEST(ThreadTest, TestTeardownCallsCount) {
  // A range of values is tested because it's unknown when
  // WebPWorkerInterface.Sync() should exactly fail.
  const int range_low = 130, range_high = 140;  // Currently it's 136
  int nb_user_abort = 0;
  TestTeardownCallsCount("bryce.webp", range_low, range_high, &nb_user_abort);

  // We check the bounds of the range to ensure WebPWorkerInterface.Sync()
  // failed once inside VP8ExitCritical()
  EXPECT_GT(nb_user_abort, 0) << "Not an issue; please decrease tested range "
                              << "(WebPWorkerInterface.Sync() never failed)";
  EXPECT_LT(nb_user_abort, range_high - range_low + 1)
      << "Not an issue; please increase tested range "
      << "(WebPWorkerInterface.Sync() always failed and thus might not "
      << "have failed inside VP8ExitCritical())";
}
