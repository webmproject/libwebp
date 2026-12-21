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

# Writes a minimal 43-byte GIF89a with the given screen and frame dimensions
# (and a 1x1 LZW payload) to $1.
write_synthetic_gif() {
  local -r out="$1"
  local -r sw="$2" sh="$3" fw="$4" fh="$5"
  local sw_bytes sh_bytes fw_bytes fh_bytes
  printf -v sw_bytes '\\x%02x\\x%02x' $((sw & 0xff)) $(((sw >> 8) & 0xff))
  printf -v sh_bytes '\\x%02x\\x%02x' $((sh & 0xff)) $(((sh >> 8) & 0xff))
  printf -v fw_bytes '\\x%02x\\x%02x' $((fw & 0xff)) $(((fw >> 8) & 0xff))
  printf -v fh_bytes '\\x%02x\\x%02x' $((fh & 0xff)) $(((fh >> 8) & 0xff))
  printf '%b' \
    '\x47\x49\x46\x38\x39\x61' \
    "${sw_bytes}" "${sh_bytes}" \
    '\x80\x00\x00\x00\x00\x00\xff\xff\xff' \
    '\x21\xf9\x04\x00\x0a\x00\x00\x00' \
    '\x2c\x00\x00\x00\x00' \
    "${fw_bytes}" "${fh_bytes}" '\x00' \
    '\x02\x02\x4c\x01\x00\x3b' > "${out}"
}

# Test boundary canvas dimensions at WEBP_MAX_DIMENSION (16383).
max_dim_gif="${TEST_TMPDIR}/max_dim.gif"
write_synthetic_gif "${max_dim_gif}" 16383 1 1 1
"${GIF2WEBP}" "${max_dim_gif}" -o "${tmp_file}"
"${WEBPMUX}" -info "${tmp_file}" | grep -q "Canvas size: 16383 x 1"

write_synthetic_gif "${max_dim_gif}" 1 16383 1 1
"${GIF2WEBP}" "${max_dim_gif}" -o "${tmp_file}"
"${WEBPMUX}" -info "${tmp_file}" | grep -q "Canvas size: 1 x 16383"

# Invalid argument tests.
set +e
expect_failure "${GIF2WEBP}" "${webp_file}" -o "${tmp_file}"  # Not a GIF.
expect_failure "${GIF2WEBP}" "${TEST_TMPDIR}/does_not_exist.gif" -o "${tmp_file}"
expect_failure "${GIF2WEBP}" --
expect_failure "${GIF2WEBP}" -- - < /dev/null

# Invalid canvas dimensions (<= 0 or > WEBP_MAX_DIMENSION) must be rejected
# before allocating canvases, including after the 0x0 screen header fallback.
check_invalid_canvas_gif() {
  local -r sw="$1" sh="$2" fw="$3" fh="$4"
  local -r bad_gif="${TEST_TMPDIR}/invalid_canvas.gif"
  local -r err_log="${TEST_TMPDIR}/invalid_canvas.err"
  write_synthetic_gif "${bad_gif}" "${sw}" "${sh}" "${fw}" "${fh}"
  "${GIF2WEBP}" "${bad_gif}" -o "${tmp_file}" 2> "${err_log}"
  expect_normal_failure
  grep -q "Invalid canvas dimension:" "${err_log}" || {
    echo "Missing canvas dimension error for ${sw}x${sh} (${fw}x${fh}). Got:"
    cat "${err_log}"
    die "Invalid canvas GIF check failed"
  }
}

check_invalid_canvas_gif 20000 20000 1 1
check_invalid_canvas_gif 16384 1 1 1
check_invalid_canvas_gif 1 16384 1 1
check_invalid_canvas_gif 0 0 16384 1
check_invalid_canvas_gif 0 0 1 16384
check_invalid_canvas_gif 0 0 0 0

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
