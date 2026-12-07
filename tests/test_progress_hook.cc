// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Progress hook granularity (called frequently and enough times).

#include <unordered_set>

#include "gtest/gtest.h"
#include "src/webp/encode.h"
#include "tests/file_utils.h"

namespace {

//-----------------------------------------------------------------------------

struct UserData {
  std::unordered_set<int> percents;
  int last_percent = -1;
};

int ProgressHook(int percent, const WebPPicture* picture) {
  UserData& user_data = *reinterpret_cast<UserData*>(picture->user_data);
  EXPECT_GE(percent, 0);
  EXPECT_LE(percent, 100);
  EXPECT_GT(percent, user_data.last_percent);  // Strictly increasing.
  user_data.percents.insert(percent);
  user_data.last_percent = percent;
  return 1;
}

TEST(WebPEnc, TestProgressGranularity) {
  WebPPicture picture;
  ASSERT_TRUE(testing::LoadPicture("vp80-00-comprehensive-008.webp", &picture,
                                   /*keep_alpha=*/true, /*use_argb=*/false));
  WebPConfig config;
  EXPECT_TRUE(WebPConfigInit(&config));

  for (bool lossless : {false, true}) {
    config.lossless = static_cast<int>(lossless);
    UserData user_data;
    picture.progress_hook = ProgressHook;
    picture.user_data = &user_data;
    EXPECT_TRUE(WebPEncode(&config, &picture));
    // The user progress hook should be called at least 40 times.
    EXPECT_GT(user_data.percents.size(), 40);
  }

  WebPPictureFree(&picture);
}

//-----------------------------------------------------------------------------

}  // namespace
