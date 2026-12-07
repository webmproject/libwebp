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
# WebP multi-instance encode test (for use with TSan).

set -e

source "$(dirname "$0")/test_helpers.sh"

"${ENC}" -quiet "${TEST_DATA_DIR}/icc_xmp_ex.webp" -resize 320 240 \
  -o "${TEST_TMPDIR}/statue.webp"
"${DEC}" -quiet "${TEST_TMPDIR}/statue.webp" -yuv -o "${TEST_TMPDIR}/input.yuv"

MI_ENC=(
  "${WEBP_BINDIR}/tests/multi_instance_enc"
  --num_threads=10 --num_loops=10 -- -quiet
)
input_yuv="${TEST_TMPDIR}/input.yuv -s 320 240"
input_pam="${TEST_DATA_LOSSLESS_DIR}/peak.pam"

if [[ "${WEBP_HAVE_JPEG:-1}" == "1" ]]; then
  input_jpg="${TEST_TMPDIR}/test.jpg"
  write_synthetic_jpeg "${input_jpg}"
fi
if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
  input_png="${TEST_DATA_DIR}/test_exif_xmp.png"
else
  input_png="${input_pam}"
fi

for fmt in '' '-noalpha' '-lossless' '-near_lossless 0' \
  '-q 99 -pre 2' '-q 99 -pre 4'; do
  if shard_should_test; then
    "${MI_ENC[@]}" ${input_yuv} ${fmt}
    if [[ "${WEBP_HAVE_JPEG:-1}" == "1" ]]; then
      "${MI_ENC[@]}" "${input_jpg}" ${fmt}
    fi
    "${MI_ENC[@]}" "${input_png}" ${fmt}
  fi
done

if shard_should_test; then
  "${MI_ENC[@]}" ${input_yuv} -crop 0 0 10 10
  "${MI_ENC[@]}" ${input_yuv} -resize 100 100
  "${MI_ENC[@]}" "${input_png}" -blend_alpha 0x436513
  "${MI_ENC[@]}" "${input_png}" -sharp_yuv
fi

shard_finish_test
