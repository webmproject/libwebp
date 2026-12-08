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
# Test alpha-channel

set -e
source "$(dirname "$0")/test_helpers.sh"

datadir="${TEST_DATA_DIR}"
lossless_dir="${TEST_DATA_LOSSLESS_DIR}"
tmp_file_pam="${TEST_TMPDIR}/test.pam"
tmp_file_webp="${TEST_TMPDIR}/test.webp"

# test cropping and alpha-dithering (msan should be green)
"${DEC}" "${datadir}/lossy_alpha1.webp" -crop 1 1 1 1 -alpha_dither -mt
"${DEC}" "${datadir}/lossy_alpha1.webp" -crop 1 1 1 1 -scale 2 2 -alpha_dither

methods=(0 1)
quals=(0 20 70 76 84 100)
filters=("none" "fast" "best")

# test alpha compression for all modes (0,1) and different alpha_q
for method in "${methods[@]}"; do
  for qual in "${quals[@]}"; do
    "${ENC}" -quiet -alpha_cleanup -alpha_method "${method}" -alpha_q "${qual}" \
      "${lossless_dir}/grid.pam" -o "${tmp_file_webp}"
    "${DEC}" "${tmp_file_webp}" -pam -o "${tmp_file_pam}" -alpha_dither
  done
done

# test that alpha_cleanup (opposite of -exact) is effective
if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
  "${ENC}" -quiet "${datadir}/circle-trns-before-plte.png" \
    -o "${TEST_TMPDIR}/test1.webp" -exact
  "${ENC}" -quiet "${datadir}/circle-trns-before-plte.png" \
    -o "${TEST_TMPDIR}/test2.webp"
  diff "${TEST_TMPDIR}/test1.webp" "${TEST_TMPDIR}/test2.webp" && die
fi

# test alpha compression for all modes (0,1) and different alpha_filter
for method in "${methods[@]}"; do
  for filter in "${filters[@]}"; do
    "${ENC}" -quiet -alpha_method "${method}" -alpha_filter "${filter}" \
      -alpha_cleanup "${lossless_dir}/grid.pam" -o "${tmp_file_webp}" \
      -alpha_q 30
    "${DEC}" "${tmp_file_webp}" -pam -o "${tmp_file_pam}.${filter}" -alpha_dither
    cmp -b "${tmp_file_pam}.${filter}" "${tmp_file_pam}.none"
  done
done

# test some invalid param
echo "*** TEST INVALID ALPHA PARAM ***"
input="${lossless_dir}/grid.pam"
expect_failure "${ENC}" -quiet -alpha_method 0 -alpha_q -1 "${input}"
expect_failure "${ENC}" -quiet -alpha_method 0 -alpha_q 101 "${input}"
expect_failure "${ENC}" -quiet -alpha_method -1 -alpha_q 10 "${input}"
expect_failure "${ENC}" -quiet -alpha_method 2 -alpha_q 10 "${input}"
# the following two were triggering an assert due to 16b overflow
expect_failure "${ENC}" -quiet -resize 65535 1 "${input}"
expect_failure "${ENC}" -quiet -resize 65535 129 "${input}"

exit 0
