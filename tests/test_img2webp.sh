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
# Image-to-animated-WebP conversion tests for img2webp.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

DATA_DIR="${TEST_DATA_DIR}"
LOSSLESS_DIR="${TEST_DATA_LOSSLESS_DIR}"
tmp_file1="${TEST_TMPDIR}/test1.webp"
tmp_file2="${TEST_TMPDIR}/test2.webp"
in_file="${TEST_ROOT_DIR}/examples/test.webp"
frame2_file="${LOSSLESS_DIR}/lossless_vec_2_0.webp"
pam_alpha_file="${LOSSLESS_DIR}/grid.pam"
other_dim_file="${DATA_DIR}/small_31x13.webp"
gif_file="${DATA_DIR}/square3loop.GIF"

# Test multi-frame encoding and randomized argument-file parsing.
if shard_should_test; then
  call_img2webp "${tmp_file1}" \
    "${in_file}" \
    -d 50 "${frame2_file}" \
    -lossy -q 20 "${frame2_file}" \
    -kmin 1 -kmax 6 -d 70 \
    -q 23 -m 6 "${in_file}" \
    -loop 3 \
    -lossless -mixed \
    -min_size "${frame2_file}"
  "${MUX}" -info "${tmp_file1}" | grep "Loop Count : 3"
fi

# Test one-image and two-image encoding modes.
if shard_should_test; then
  "${IMG2WEBP}" "${in_file}" -o "${tmp_file1}"
  "${DEC}" "${tmp_file1}" -pam -o "${TEST_TMPDIR}/out.pam" 2>&1 | grep 'lossless'
  "${IMG2WEBP}" -lossy "${in_file}" -o "${tmp_file1}"
  "${DEC}" "${tmp_file1}" -pam -o "${TEST_TMPDIR}/out.pam" 2>&1 | grep 'lossy'
  # -mixed picks lossy over lossless on this photo-like frame.
  "${IMG2WEBP}" -mixed "${in_file}" -o "${tmp_file1}"
  "${DEC}" "${tmp_file1}" -pam -o "${TEST_TMPDIR}/out.pam" 2>&1 | grep 'lossy'
  # Check that both lossless and lossy frames can be forced in one animation.
  "${IMG2WEBP}" -lossless "${in_file}" \
    -lossy "${frame2_file}" \
    -o "${tmp_file1}"
  [[ "$("${MUX}" -info "${tmp_file1}" 2>&1 | \
        grep -c -E 'lossy|lossless')" -eq 2 ]]
  # -loop is a no-op when two identical frames collapse to a single-frame WebP.
  "${IMG2WEBP}" -loop 2 "${in_file}" "${in_file}"

  # Ensure -sharp_yuv and -near_lossless are accepted with and without forcing
  # lossy or lossless.
  "${IMG2WEBP}" -sharp_yuv "${in_file}"
  "${IMG2WEBP}" -lossy -sharp_yuv "${in_file}"
  "${IMG2WEBP}" -near_lossless 60 "${in_file}"
  "${IMG2WEBP}" -lossless -near_lossless 60 "${in_file}"

  "${IMG2WEBP}" -exact -lossless "${pam_alpha_file}" -o "${tmp_file1}"
  "${ENC}" -exact -lossless "${pam_alpha_file}" -o "${tmp_file2}"
  cmp -b "${tmp_file1}" "${tmp_file2}"
  if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
    "${IMG2WEBP}" -exact -lossless \
      "${DATA_DIR}/circle-trns-before-plte.png" -o "${tmp_file1}"
    "${ENC}" -exact -lossless \
      "${DATA_DIR}/circle-trns-before-plte.png" -o "${tmp_file2}"
    cmp -b "${tmp_file1}" "${tmp_file2}"
  fi
fi

# Test help/version flags and missing-input failures.
set +e

if shard_should_test; then
  expect_failure "${IMG2WEBP}"
  expect_failure "${IMG2WEBP}" -v
  "${IMG2WEBP}" -h || die
  "${IMG2WEBP}" -help || die
  "${IMG2WEBP}" -version || die
  expect_failure "${IMG2WEBP}" -o "${TEST_TMPDIR}/foo.webp"
  expect_failure "${IMG2WEBP}" -loop 0
  expect_failure "${IMG2WEBP}" -near_lossless 0
  expect_failure "${IMG2WEBP}" -sharp_yuv
  "${IMG2WEBP}" -lossy "${in_file}" -o "${tmp_file1}" 2>&1 | grep Warning && die
fi

# Test erroneous syntax and error paths.
if shard_should_test; then
  expect_failure "${IMG2WEBP}" /tmp
  expect_failure "${IMG2WEBP}" -loop_count 2
  expect_failure "${IMG2WEBP}" -mix "${in_file}"
  expect_failure "${IMG2WEBP}" -d 0 "${in_file}"
  expect_failure "${IMG2WEBP}" -d -2 "${in_file}"
  expect_failure "${IMG2WEBP}" -loop -1 "${in_file}"
  expect_failure "${IMG2WEBP}" -q -1 "${in_file}"
  expect_failure "${IMG2WEBP}" -q 200 "${in_file}"
  expect_failure "${IMG2WEBP}" -m -1 "${in_file}"
  expect_failure "${IMG2WEBP}" -m 7 "${in_file}"
  expect_failure "${IMG2WEBP}" -near_lossless -1 "${in_file}"
  expect_failure "${IMG2WEBP}" -near_lossless 101 "${in_file}"
  expect_failure "${IMG2WEBP}" -sharp_yuv 1 "${in_file}"
  expect_failure "${IMG2WEBP}" "${in_file}" -o /tmp
  echo "RIFFxxxVP8 badbadbad" > "${TEST_TMPDIR}/bad_input"
  expect_failure "${IMG2WEBP}" "${TEST_TMPDIR}/bad_input"
  expect_failure "${IMG2WEBP}" -v "${TEST_TMPDIR}/bad_input"
  # Mismatched dimensions.
  expect_failure "${IMG2WEBP}" "${in_file}" "${other_dim_file}"
  # GIF is unsupported by img2webp.
  expect_failure "${IMG2WEBP}" "${gif_file}"
  # Extra trailing frame options should produce a warning.
  "${IMG2WEBP}" "${in_file}" -o "${tmp_file1}" -lossy 2>&1 | grep Warning || die
  "${IMG2WEBP}" "${in_file}" -o "${tmp_file1}" -m 6 2>&1 | grep Warning || die
  "${IMG2WEBP}" "${in_file}" -o "${tmp_file1}" "${in_file}" -lossy 2>&1 \
    | grep Warning || die
  "${IMG2WEBP}" "${in_file}" -o "${tmp_file1}" "${in_file}" -m 6 2>&1 \
    | grep Warning || die
fi

shard_finish_test
