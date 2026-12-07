#!/bin/bash
# Copyright 2026 Google LLC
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
# WebP encoding/decoding test for all quality
#
# this is a rather long-running test, so we keep it isolated.

set -e

source "$(dirname "$0")/test_helpers.sh"

"${ENC}" -quiet "${TEST_DATA_DIR}/icc_xmp_ex.webp" -resize 320 240 \
  -o "${TEST_TMPDIR}/statue.webp"
"${DEC}" -quiet "${TEST_TMPDIR}/statue.webp" -yuv -o "${TEST_TMPDIR}/input.yuv"

input_yuv="${TEST_TMPDIR}/input.yuv -s 320 240"
options="-short -exact -segments 3 -f 0 -sns 0 -crop 11 7 268 211"

# For all methods, iterate on ALL quality factors.
seqs="0 1 2 3 4 5 6"
for m in ${seqs}; do
  if shard_should_test; then
    for q in $(seq 0 100); do
      check_enc_dec_match "${options} -q ${q} -m ${m}" ${input_yuv}
    done
  fi
done

shard_finish_test
