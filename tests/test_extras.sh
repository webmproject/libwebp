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
# Tests for misc tools in extras/ directory.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

WEBP_QUALITY="${WEBP_BINDIR}/webp_quality"
input="${TEST_DATA_LOSSLESS_DIR}/grid.pam"
webp_ref="${TEST_DATA_LOSSLESS_DIR}/lossless_vec_1_0.webp"
other_dim="${TEST_DATA_DIR}/small_31x13.webp"
output="${TEST_TMPDIR}/tmp.webp"
output_q50="${TEST_TMPDIR}/tmp_q50.webp"
output_q98="${TEST_TMPDIR}/tmp_q98.webp"
tall_png="${TEST_TMPDIR}/1x65500.png"
wide_png="${TEST_TMPDIR}/65500x1.png"

printf '%b' \
  '\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52' \
  '\x00\x00\x00\x01\x00\x00\xff\xdc\x08\x00\x00\x00\x00\x06\xe8\xde' \
  '\x94\x00\x00\x00\x96\x49\x44\x41\x54\x78\xda\xed\xc1\x01\x0d\x00' \
  '\x00\x00\xc2\xa0\xf7\x4f\x6d\x0e\x37\xa0\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x80\x77\x03\xff\xc7\x00\x01\xaf' \
  '\x57\x60\x92\x00\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82' \
  > "${tall_png}"
printf '%b' \
  '\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52' \
  '\x00\x00\xff\xdc\x00\x00\x00\x01\x08\x00\x00\x00\x00\x8a\xaa\x0c' \
  '\x06\x00\x00\x00\x56\x49\x44\x41\x54\x78\xda\xed\xc1\x01\x0d\x00' \
  '\x00\x00\xc2\xa0\xf7\x4f\x6d\x0f\x07\x14\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' \
  '\x00\x00\x00\x00\x00\x00\x00\x00\x00\xf7\x06\xff\xdd\x00\x01\x73' \
  '\xcb\x93\xb6\x00\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82' \
  > "${wide_png}"

"${ENC}" "${input}" -o "${output_q50}" -q 50
"${ENC}" "${input}" -o "${output_q98}" -q 98

# Simple 'get_disto' coverage tests.
echo "TESTING get_disto"
"${GET_DISTO}" -h
"${GET_DISTO}" "${input}" "${webp_ref}"
"${GET_DISTO}" -ssim "${output_q98}" "${webp_ref}"
"${GET_DISTO}" -psnr "${output_q98}" "${output_q50}"
"${GET_DISTO}" -alpha "${input}" "${input}"
"${GET_DISTO}" "${input}" "${input}" -o "${output}"
"${DEC}" -quiet "${output}"
"${GET_DISTO}" "${input}" "${input}" -scale -o "${output}"
"${DEC}" -quiet "${output}"
"${GET_DISTO}" "${input}" "${input}" -scale -gray
"${GET_DISTO}" "${input}" "${input}" -scale -ssim
"${GET_DISTO}" "${input}" "${input}" -scale -ssim -gray -o "${output}"
"${DEC}" -quiet "${output}"
"${GET_DISTO}" "${input}" "${input}" -ssim
"${GET_DISTO}" "${input}" "${input}" -gray
if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
  "${GET_DISTO}" "${tall_png}" "${tall_png}"
  "${GET_DISTO}" "${wide_png}" "${wide_png}"
fi

# Simple 'webp_quality' coverage tests.
echo "TESTING webp_quality"
"${WEBP_QUALITY}" -h
"${WEBP_QUALITY}" "${webp_ref}"

"${ENC}" "${input}" -o "${output}" -q 98
"${WEBP_QUALITY}" -quiet "${output}"

"${ENC}" "${input}" -o "${output}" -lossless
"${WEBP_QUALITY}" -quiet "${output}" "${output}"

# Negative tests, calling with bad options.
echo "NEGATIVE TESTS"
set +e

expect_failure "${GET_DISTO}"
expect_failure "${GET_DISTO}" "${input}"
expect_failure "${GET_DISTO}" "${TEST_TMPDIR}/bad_file_name.png"
expect_failure "${GET_DISTO}" "${input}" "${TEST_TMPDIR}/bad_file_name.png"
expect_failure "${GET_DISTO}" -bad_option "${input}" "${input}"
expect_failure "${GET_DISTO}" "${input}" -o
expect_failure "${GET_DISTO}" -o "${output}"
# Pictures with different dimensions.
expect_failure "${GET_DISTO}" -psnr "${input}" "${other_dim}"

# Image too large to save as lossless WebP.
if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
  expect_failure "${GET_DISTO}" "${wide_png}" "${wide_png}" -o "${output}"
fi

expect_failure "${WEBP_QUALITY}" "${input}"
expect_failure "${WEBP_QUALITY}" "${TEST_TMPDIR}/bad_file_name.png"

exit 0
