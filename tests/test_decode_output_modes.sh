#!/bin/bash
# Copyright 2011 Google Inc.
#
# Use of this source code is governed by a BSD-style license
# that can be found in the COPYING file in the root of the source
# tree. An additional intellectual property rights grant can be found
# in the file PATENTS. All contributing project authors may
# be found in the AUTHORS file in the root of the source tree.
# -----------------------------------------------------------------------------
#
# Author: skal@google.com
#
# Test all output formats for decoding webp lossy and lossless

set -e

source "$(dirname "$0")/test_helpers.sh"

skip_if_disabled WEBP_HAVE_PNG

"${ENC}" -quiet "${TEST_DATA_DIR}/lossy_alpha1.webp" -crop 450 140 24 24 \
  -o "${TEST_TMPDIR}/24x24.webp"
"${ENC}" -quiet "${TEST_DATA_DIR}/lossy_alpha1.webp" -crop 450 140 24 24 \
  -lossless -o "${TEST_TMPDIR}/24x24.ll.webp"

# test all combinations of output mode / crop / scale / flip:
flags="RGB RGBA BGR BGRA ARGB RGBA_4444 RGB_565 "
flags+="rgbA bgrA Argb rgbA_4444 YUV YUVA"
extra_opts=("-scale 271 127"
            "-scale 273 153 -crop 5 7 19 17"
            "-crop 3 4 13 14 -scale 131 127 -incremental"
            "-crop 5 2 15 14 -scale 131 127 -flip"
            "-crop 7 9 10 14 -flip -incremental"
            "-scale 131 127 -flip")

for ((opt_idx = 0; opt_idx < ${#extra_opts[@]}; opt_idx++)); do
  extra_opt=${extra_opts[${opt_idx}]}
  for file in 24x24.webp 24x24.ll.webp; do
    if shard_should_test; then
      for flag in ${flags}; do
        for ext in 0 1 2; do
          opts="-quiet -external_memory ${ext} ${extra_opt} "
          opts+="-pixel_format ${flag} "
          "${DEC}" "${TEST_TMPDIR}/${file}" -o "${TEST_TMPDIR}/tmp.${ext}" ${opts}
        done
        "${GET_DISTO}" -alpha "${TEST_TMPDIR}/tmp.0" "${TEST_TMPDIR}/tmp.1" -exact
        "${GET_DISTO}" -alpha "${TEST_TMPDIR}/tmp.0" "${TEST_TMPDIR}/tmp.2" -exact
      done
    fi
  done
done

if shard_should_test; then
  # and few bad flags too...
  expect_failure "${DEC}" "${TEST_TMPDIR}/24x24.webp" -pixel_format badbad
  expect_failure "${DEC}" "${TEST_TMPDIR}/24x24.webp" -pixel_format
  expect_failure "${DEC}" "${TEST_TMPDIR}/24x24.webp" -external_memory
  expect_failure "${DEC}" "${TEST_TMPDIR}/24x24.webp" -external_memory -1
  expect_failure "${DEC}" "${TEST_TMPDIR}/24x24.webp" -external_memory 3
  expect_failure "${DEC}" "${TEST_TMPDIR}/24x24.webp" -external_memory blah
fi

shard_finish_test
