#!/bin/bash
# Copyright 2014 Google Inc.
#
# Use of this source code is governed by a BSD-style license
# that can be found in the COPYING file in the root of the source
# tree. An additional intellectual property rights grant can be found
# in the file PATENTS. All contributing project authors may
# be found in the AUTHORS file in the root of the source tree.
# -----------------------------------------------------------------------------
#
# Author: akramarz@google.com
#
# WebP near-lossless encoding test.

set -e

source "$(dirname "$0")/test_helpers.sh"

inputs=("${TEST_DATA_LOSSLESS_DIR}/grid.pam"
        "${TEST_DATA_LOSSLESS_DIR}/peak.pam")
if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
  inputs+=("${TEST_DATA_DIR}/circle-trns-before-plte.png"
           "${TEST_DATA_DIR}/circle-trns-after-plte.png"
           "${TEST_DATA_DIR}/test_exif_xmp.png")
fi

for input in "${inputs[@]}"; do
  if shard_should_test; then
    for m in 0 1 2 3 4 5 6; do
      "${ENC}" -near_lossless 40 -m "${m}" -exact "${input}" \
             -o "${TEST_TMPDIR}/tmp${m}.webp"
      check_min_psnr "${input}" "${TEST_TMPDIR}/tmp${m}.webp" 40
      rm "${TEST_TMPDIR}/tmp${m}.webp"
    done
  fi
done

# check corner cases
ref_input="${TEST_DATA_LOSSLESS_DIR}/peak.pam"
for w in 1 2 3 4 5; do
  if shard_should_test; then
    for h in 1 2 3 4 5; do
      "${ENC}" -near_lossless 40 "${ref_input}" \
             -resize "${w}" "${h}" -o "${TEST_TMPDIR}/tmp.webp" -print_psnr
      "${DEC}" "${TEST_TMPDIR}/tmp.webp"  # just decode
    done
  fi
done

if shard_should_test; then
  # Near-lossless 100 turns off the feature and should match lossless output.
  "${ENC}" -lossless -exact "${ref_input}" \
         -o "${TEST_TMPDIR}/tmp1.webp" -print_ssim
  "${ENC}" -near_lossless 100 -exact "${ref_input}" \
         -o "${TEST_TMPDIR}/tmp2.webp" -print_lsim

  diff "${TEST_TMPDIR}/tmp1.webp" "${TEST_TMPDIR}/tmp2.webp"
fi

shard_finish_test
