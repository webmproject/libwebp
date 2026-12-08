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
# WebP encoding/decoding test on WebP images.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

files="${TEST_ROOT_DIR}/examples/test.webp"
files+=" ${TEST_DATA_DIR}/test.webp"
files+=" ${TEST_DATA_DIR}/icc_xmp_ex.webp"
files+=" ${TEST_DATA_DIR}/lossy_alpha1.webp"
files+=" ${TEST_DATA_LOSSLESS_DIR}/lossless_vec_1_0.webp"
files+=" ${TEST_DATA_LOSSLESS_DIR}/lossless_vec_2_0.webp"
options="-segments 4 -f 0 -sns 50 -m 4"
verify_file_support "${options}" ${files}

if [[ -x "${MUX}" ]]; then
  src="${TEST_DATA_DIR}/icc_xmp_ex.webp"
  ref_base="${TEST_TMPDIR}/icc_xmp_ref"
  "${MUX}" -get icc "${src}" -o "${ref_base}.icc"
  "${MUX}" -get xmp "${src}" -o "${ref_base}.xmp"
  [[ -s "${ref_base}.icc" ]] || die "Expected non-empty ICC metadata"
  [[ -s "${ref_base}.xmp" ]] || die "Expected non-empty XMP metadata"
  test_metadata_extraction "${src}" "${ref_base}" icc xmp
fi
