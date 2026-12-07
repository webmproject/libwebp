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
# WebP encoding test for the cruncher mode (-m 6 -q 100). As it can
# take significant CPU, it needs its own test for sharding.

set -e

source "$(dirname "$0")/test_helpers.sh"

ENC6=("${ENC}" -q 100 -m 6 -lossless -exact)
ENC5=("${ENC}" -q 100 -m 5 -lossless -exact)

inputs=("${TEST_DATA_LOSSLESS_DIR}/grid.pam"
        "${TEST_DATA_LOSSLESS_DIR}/peak.pam")
if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
  inputs+=("${TEST_DATA_DIR}/circle-trns-before-plte.png"
           "${TEST_DATA_DIR}/test_exif_xmp.png")
fi

output="${TEST_TMPDIR}/test.webp"
for input in "${inputs[@]}"; do
  if shard_should_test; then
    # Compression
    "${ENC6[@]}" "${input}" -o "${output}"
    "${GET_DISTO}" -alpha "${input}" "${output}" -exact
    "${ENC5[@]}" "${input}" -o "${output}"
    "${GET_DISTO}" -alpha "${input}" "${output}" -exact
  fi
  if shard_should_test; then
    # Compression with multi-threading
    "${ENC6[@]}" -mt -noasm "${input}" -o "${output}"
    "${GET_DISTO}" -alpha "${input}" "${output}" -exact
    "${ENC5[@]}" -mt -noasm "${input}" -o "${output}"
    "${GET_DISTO}" -alpha "${input}" "${output}" -exact
  fi
done

shard_finish_test
