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
# WebP encoding/decoding test on JPEG images.

set -e

source "$(dirname "$0")/test_helpers.sh"

skip_if_disabled WEBP_HAVE_JPEG

base_jpg="${TEST_TMPDIR}/base.jpg"
write_synthetic_jpeg "${base_jpg}"

options="-segments 4 -f 0 -sns 50 -m 4"
verify_file_support "${options}" "${base_jpg}"

# Build a JPEG with EXIF (APP1), ICC (APP2), and XMP (APP1) segments.
ref_base="${TEST_TMPDIR}/ref"
printf '%b' 'II*\x00\x08\x00\x00\x00\x00\x00' > "${ref_base}.exif"
printf '%s' 'Synthetic-ICC-Payload!' > "${ref_base}.icc"
printf '%s' '<x:xmpmeta>test</x:xmpmeta>' > "${ref_base}.xmp"

meta_jpg="${TEST_TMPDIR}/meta.jpg"
{
  # SOI
  printf '%b' '\xff\xd8'
  # APP1 EXIF: 2 (len=18=0x0012) + 6 ("Exif\0\0") + 10 (payload)
  printf '%b' '\xff\xe1\x00\x12Exif\x00\x00'
  cat "${ref_base}.exif"
  # APP2 ICC: 2 (len=38=0x0026) + 14 ("ICC_PROFILE\0\x01\x01") + 22 (payload)
  printf '%b' '\xff\xe2\x00\x26ICC_PROFILE\x00\x01\x01'
  cat "${ref_base}.icc"
  # APP1 XMP: 2 (len=58=0x003a) + 29 ("http://ns.adobe.com/xap/1.0/\0") + 27
  printf '%b' '\xff\xe1\x00\x3ahttp://ns.adobe.com/xap/1.0/\x00'
  cat "${ref_base}.xmp"
  # Rest of base JPEG after SOI
  dd if="${base_jpg}" ibs=2 skip=1 2>/dev/null
} > "${meta_jpg}"

verify_file_support "${options}" "${meta_jpg}"
test_metadata_extraction "${meta_jpg}" "${ref_base}" exif icc xmp
