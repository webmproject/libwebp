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
# Author: urvang@google.com
#
# GIF to WebP conversion tests with various command-line options.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

GIF2WEBP="${WEBP_BINDIR}/gif2webp"
WEBPMUX="${MUX}"
ANIMDIFF="${WEBP_BINDIR}/anim_diff"
DATA_DIR="${TEST_DATA_DIR}"
gif_file="${DATA_DIR}/square3loop.GIF"
webp_file="${TEST_ROOT_DIR}/examples/test.webp"
tmp_file="${TEST_TMPDIR}/test.webp"

# Test '-kmin' and '-kmax' parameters.
declare -a options_list1=(
  "-kmin  0 -kmax  0"
  "-kmin  0 -kmax 10"
  "-kmin  1 -kmax  2"
  "-kmin  1 -kmax 10"
  "-kmin  6 -kmax 10"
  "-kmin 10 -kmax  0"
  "-kmin 10 -kmax 30"
  "-kmin 15 -kmax 10"
  "-kmin  0"
  "-kmin  1"
  "-kmin 10"
  "-kmin 30"
  "-kmax  0"
  "-kmax  1"
  "-kmax 10"
  "-kmax 30"
)

for gif2webp_options in "${options_list1[@]}"; do
  "${GIF2WEBP}" "${gif_file}" ${gif2webp_options} -o "${tmp_file}"
  "${WEBPMUX}" -info "${tmp_file}"
done

# Test '-mixed' and '-min_size' parameters.
declare -a options_list2=(
  "-mixed"
  "-min_size"
  "-min_size -lossy"
  "-min_size -mixed"
)
for options in "${options_list2[@]}"; do
  "${GIF2WEBP}" "${gif_file}" ${options} -o "${tmp_file}" >/dev/null 2>&1
  "${WEBPMUX}" -info "${tmp_file}" >/dev/null 2>&1
done

# Test '-loop_compatibility' with '-kmin' / '-kmax'.
for kmin in -1 0 20; do
  "${GIF2WEBP}" "${gif_file}" -loop_compatibility -kmin "${kmin}" -kmax 0 \
    -o "${tmp_file}"
  "${WEBPMUX}" -info "${tmp_file}"
done

# Test multi-threaded, '-sharp_yuv', and '-near_lossless' conversion.
"${GIF2WEBP}" "${gif_file}" -mt -lossy -o "${tmp_file}"
"${ANIMDIFF}" "${gif_file}" "${tmp_file}" -min_psnr 25

"${GIF2WEBP}" "${gif_file}" -sharp_yuv -lossy -o "${tmp_file}"
"${ANIMDIFF}" "${gif_file}" "${tmp_file}" -min_psnr 25

"${GIF2WEBP}" "${gif_file}" -near_lossless 60 -o "${tmp_file}"
"${ANIMDIFF}" "${gif_file}" "${tmp_file}" -min_psnr 35

# Check that a file starting with '-' works.
(cd "${TEST_TMPDIR}" &&
  ln -sf "${gif_file}" -- -input.gif &&
  "${GIF2WEBP}" -o "${tmp_file}" -- -input.gif && rm -- -input.gif)

# Test input from stdin and output to stdout.
"${GIF2WEBP}" -- - < "${gif_file}"
"${GIF2WEBP}" -o - -- - < "${gif_file}" > "${tmp_file}"

# Test misc options.
"${GIF2WEBP}" -h
"${GIF2WEBP}" -version

# Invalid argument tests.
set +e
expect_failure "${GIF2WEBP}" "${webp_file}" -o "${tmp_file}"  # Not a GIF.
expect_failure "${GIF2WEBP}" "${TEST_TMPDIR}/does_not_exist.gif" -o "${tmp_file}"
expect_failure "${GIF2WEBP}" --
expect_failure "${GIF2WEBP}" -- - < /dev/null

# Invalid numerical values.
expect_failure "${GIF2WEBP}" "${gif_file}" -q -lossy
expect_failure "${GIF2WEBP}" "${gif_file}" -kmin -lossy
expect_failure "${GIF2WEBP}" "${gif_file}" -kmax -lossy
expect_failure "${GIF2WEBP}" "${gif_file}" -f -lossy
expect_failure "${GIF2WEBP}" "${gif_file}" -near_lossless -lossy

# Invalid '-metadata' options.
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata al
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata alll
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata no
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata nonee
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata exif
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata ic
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata iccpp
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata xm
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata xmpp
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata ic,xmp
expect_failure "${GIF2WEBP}" "${gif_file}" -metadata xmp,ic

exit 0
