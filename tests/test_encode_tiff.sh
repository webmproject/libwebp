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
# WebP encoding/decoding test on TIFF images.

set -e

source "$(dirname "$0")/test_helpers.sh"

skip_if_disabled WEBP_HAVE_TIFF

rgb_tif="${TEST_TMPDIR}/test_rgb.tif"
rgba_tif="${TEST_TMPDIR}/test_rgba.tif"
alpha_tif="${TEST_TMPDIR}/test_alpha_rt.tif"
alpha_webp="${TEST_TMPDIR}/alpha_rt.webp"
ref_pam="${TEST_TMPDIR}/ref.pam"
out_pam="${TEST_TMPDIR}/out.pam"

"${DEC}" -quiet "${TEST_ROOT_DIR}/examples/test.webp" -tiff -o "${rgb_tif}"
"${DEC}" -quiet "${TEST_DATA_DIR}/lossy_alpha1.webp" -tiff -o "${rgba_tif}"

options="-segments 4 -f 0 -sns 50 -m 4"
verify_file_support "${options}" "${rgb_tif}" "${rgba_tif}"

# 4-channel RGBA TIFF lossless roundtrip (binary alpha avoids libtiff
# premultiplication rounding on semi-transparent pixels).
printf 'P7\nWIDTH 2\nHEIGHT 2\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n\377\000\000\377\000\377\000\377\000\000\377\377\000\000\000\000' \
  > "${ref_pam}"
"${ENC}" -quiet -exact -lossless "${ref_pam}" -o "${alpha_webp}"
"${DEC}" -quiet "${alpha_webp}" -tiff -o "${alpha_tif}"
"${ENC}" "${alpha_tif}" -exact -lossless -o - \
  | "${DEC}" -pam -o "${out_pam}" -- -
cmp -b "${ref_pam}" "${out_pam}"
