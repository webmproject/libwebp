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
# WebP multi-instance decode test (for use with TSan).

set -e

source "$(dirname "$0")/test_helpers.sh"

MI_DEC=(
  "${WEBP_BINDIR}/tests/multi_instance_dec"
  --num_threads=10 --num_loops=10 -- -quiet
)

lossy_alpha="${TEST_DATA_DIR}/lossy_alpha1.webp"
lossless_img="${TEST_DATA_DIR}/lossless_color_transform.webp"
icc_img="${TEST_DATA_DIR}/icc_xmp_ex.webp"

formats="ppm pam pgm bmp"
if [[ "${WEBP_HAVE_TIFF:-1}" == "1" ]]; then
  formats+=" tiff"
fi
for fmt in ${formats}; do
  "${MI_DEC[@]}" -"${fmt}" "${lossy_alpha}"
  "${MI_DEC[@]}" -"${fmt}" "${lossless_img}"
done

"${MI_DEC[@]}" "${icc_img}" -pgm -dither 50
"${MI_DEC[@]}" "${lossy_alpha}" -nofancy
"${MI_DEC[@]}" "${lossy_alpha}" -nofilter
