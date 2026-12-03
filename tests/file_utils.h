// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Convenience wrapper functions for reading and writing files
//
// These functions should be used for testing only, production code
// should handle errors appropriately without crashing.

#ifndef WEBP_TESTS_FILE_UTILS_H_
#define WEBP_TESTS_FILE_UTILS_H_

#include <string>

#ifndef WEBP_FILE_UTILS_NO_IMAGEIO
#include "imageio/image_dec.h"
#include "imageio/image_enc.h"
#include "imageio/metadata.h"
#include "src/webp/encode.h"
#endif  // !WEBP_FILE_UTILS_NO_IMAGEIO
#include "absl/strings/string_view.h"

namespace testing {

// Reads the contents of the file into output.
// Replaces any existing data in output, dies on any errors.
void ReadFileToStringOrDie(absl::string_view file_name, std::string* output);

// Writes the contents of string to file.
// Dies on any errors.
void WriteStringToFileOrDie(absl::string_view data,
                            absl::string_view file_name);

#ifndef WEBP_FILE_UTILS_NO_IMAGEIO
// Resolves 'filename' via GetTestDataPath and decodes the image into 'pic'
// using WebPReadImage(). Returns false on error.
bool LoadPicture(absl::string_view filename, WebPPicture* pic,
                 bool keep_alpha = true, bool use_argb = true,
                 Metadata* metadata = nullptr);

// Saves 'pic' in 'format' to 'filename'. Returns false on error.
bool SavePicture(const WebPPicture& pic, WebPOutputFileFormat format,
                 absl::string_view filename);
#endif  // !WEBP_FILE_UTILS_NO_IMAGEIO

// Resolves a relative test data 'filename' by searching TEST_DATA_DIR (or
// WEBP_TEST_DATA_DIR), TEST_DATA_LOSSLESS_DIR (or
// WEBP_TEST_DATA_LOSSLESS_DIR), and TEST_ROOT_DIR (or WEBP_ROOT_DIR),
// prefixed with TEST_SRCDIR when relative. Returns the first existing path,
// or the candidate path under the primary test data directory if none exists.
std::string GetTestDataPath(absl::string_view filename);

// Resolves 'filename' via GetTestDataPath and reads its contents into output.
// Replaces any existing data in output, dies on any errors.
void ReadTestFileToStringOrDie(absl::string_view filename, std::string* output);

}  // namespace testing

#endif  // WEBP_TESTS_FILE_UTILS_H_
