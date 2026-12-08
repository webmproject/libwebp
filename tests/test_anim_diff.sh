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
# Tests for anim_diff tool.

set -e
source "$(dirname "$0")/test_helpers.sh"

ANIMDIFF="${WEBP_BINDIR}/anim_diff"
GIF2WEBP="${WEBP_BINDIR}/gif2webp"
DATA_DIR="${TEST_DATA_DIR}"

test_files=(
  "anim_blend_test2.webp"
  "anim_blend_test3.webp"
  "anim_blend_test4.webp"
)

for f in "${test_files[@]}"; do
  if shard_should_test; then
    test_file="${DATA_DIR}/${f}"
    "${ANIMDIFF}" "${test_file}" "${test_file}" -dump_frames "${TEST_TMPDIR}"
    for frame in 0 1 2 3; do
      frame_file="${TEST_TMPDIR}/${f}_frame_${frame}.pam"
      [[ -s "${frame_file}" ]] || die "Missing dumped frame ${frame_file}"
    done
    "${ANIMDIFF}" "${test_file}" "${test_file}" -min_psnr 99
    "${ANIMDIFF}" "${test_file}" "${test_file}" -min_psnr 99 -raw_comparison
  fi
done

gif_file="${DATA_DIR}/square3loop.GIF"
if shard_should_test; then
  "${GIF2WEBP}" "${gif_file}" -o "${TEST_TMPDIR}/output_ll.webp"
  "${ANIMDIFF}" "${gif_file}" "${TEST_TMPDIR}/output_ll.webp"

  "${GIF2WEBP}" "${gif_file}" -lossy -q 50 -o "${TEST_TMPDIR}/output_lossy.webp"
  "${ANIMDIFF}" "${gif_file}" "${TEST_TMPDIR}/output_lossy.webp" \
    -min_psnr 25 -raw_comparison

  "${ANIMDIFF}" -h
  "${ANIMDIFF}" -version

  # Frames 0 and 1 of anim_blend_test2.webp and anim_blend_test3.webp are
  # identical; verify anim_diff dumps byte-exact PAM frames for both.
  "${ANIMDIFF}" "${DATA_DIR}/anim_blend_test2.webp" \
    "${DATA_DIR}/anim_blend_test2.webp" -dump_frames "${TEST_TMPDIR}"
  "${ANIMDIFF}" "${DATA_DIR}/anim_blend_test3.webp" \
    "${DATA_DIR}/anim_blend_test3.webp" -dump_frames "${TEST_TMPDIR}"
  for frame in 0 1; do
    diff "${TEST_TMPDIR}/anim_blend_test2.webp_frame_${frame}.pam" \
      "${TEST_TMPDIR}/anim_blend_test3.webp_frame_${frame}.pam"
  done
fi

set +e

if shard_should_test; then
  # Pixel difference between distinct animations.
  expect_failure "${ANIMDIFF}" "${DATA_DIR}/anim_blend_test2.webp" \
    "${DATA_DIR}/anim_blend_test3.webp"

  # Canvas dimension mismatch.
  expect_failure "${ANIMDIFF}" "${DATA_DIR}/test.webp" \
    "${DATA_DIR}/anim_blend_test2.webp"

  # Corrupt WebP.
  expect_failure "${ANIMDIFF}" "${DATA_DIR}/anim_blend_test2.webp" \
    "${DATA_DIR}/invalid_anmf_chunk_size.webp"

  # Unmet PSNR threshold.
  "${GIF2WEBP}" "${gif_file}" -lossy -q 20 -o "${TEST_TMPDIR}/low_q.webp" || die
  expect_failure "${ANIMDIFF}" "${gif_file}" "${TEST_TMPDIR}/low_q.webp" \
    -min_psnr 100
fi

# Invalid command lines.
test_file="${DATA_DIR}/anim_blend_test2.webp"
if shard_should_test; then
  expect_failure "${ANIMDIFF}"
  expect_failure "${ANIMDIFF}" "${test_file}"
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" "${test_file}"
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -dump_frames
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -dump_frames /bad_name
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -min_psnr
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -min_psnr abcd
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -max_diff
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -max_diff .321
  expect_failure "${ANIMDIFF}" "${test_file}" "${test_file}" -max_diff deadbeef
  expect_failure "${ANIMDIFF}" "${test_file}" /tmp
fi

shard_finish_test
