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
# WebP encoding/decoding test on PNG images.

set -e

source "$(dirname "$0")/test_helpers.sh"

skip_if_disabled WEBP_HAVE_PNG

WEBPINFO=("${WEBP_BINDIR}/webpinfo" -diag)

png_files=("${TEST_DATA_DIR}/circle-trns-before-plte.png"
           "${TEST_DATA_DIR}/circle-trns-after-plte.png"
           "${TEST_DATA_DIR}/test_exif_xmp.png")
options="-segments 4 -f 0 -sns 50 -m 4"
verify_file_support "${options}" "${png_files[@]}"

# Make sure alpha flag matches bitstream.
TMP_FILE="${TEST_TMPDIR}/test.webp"
for png in "${png_files[@]}"; do
  "${ENC}" "${png}" -metadata all -o "${TMP_FILE}"
  "${WEBPINFO[@]}" "${TMP_FILE}"
  "${ENC}" "${png}" -metadata all -lossless -o "${TMP_FILE}"
  "${WEBPINFO[@]}" "${TMP_FILE}"
done

# Metadata extraction on test_exif_xmp.png (contains EXIF and XMP).
src="${TEST_DATA_DIR}/test_exif_xmp.png"
ref_base="${TEST_TMPDIR}/ref"
"${ENC}" "${src}" -metadata all -o "${TMP_FILE}"
"${MUX}" -get exif "${TMP_FILE}" -o "${ref_base}.exif"
"${MUX}" -get xmp "${TMP_FILE}" -o "${ref_base}.xmp"
[[ -s "${ref_base}.exif" ]] || die "Expected non-empty EXIF payload"
[[ -s "${ref_base}.xmp" ]] || die "Expected non-empty XMP payload"

test_metadata_extraction "${src}" "${ref_base}" exif xmp
