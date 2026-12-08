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
# Tests for anim_dump tool.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

ANIMDUMP="${WEBP_BINDIR}/anim_dump"
DATA_DIR="${TEST_DATA_DIR}"

test_files=(
  "anim_blend_test2.webp"
  "anim_blend_test3.webp"
  "anim_blend_test4.webp"
)

for f in "${test_files[@]}"; do
  if shard_should_test; then
    test_file="${DATA_DIR}/${f}"
    prefix_base="${f%.webp}_"
    "${ANIMDUMP}" -pam -prefix "${prefix_base}pam_" -folder "${TEST_TMPDIR}" \
      "${test_file}"
    if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
      "${ANIMDUMP}" -prefix "${prefix_base}png_" -folder "${TEST_TMPDIR}" \
        "${test_file}"
    fi
    if [[ "${WEBP_HAVE_TIFF:-1}" == "1" ]]; then
      "${ANIMDUMP}" -tiff -prefix "${prefix_base}tif_" -folder "${TEST_TMPDIR}" \
        "${test_file}"
    fi

    for frame in 0 1 2 3; do
      pam_file="${TEST_TMPDIR}/${prefix_base}pam_000${frame}.pam"
      [[ -s "${pam_file}" ]] || die "Missing dumped frame ${pam_file}"
    done
  fi
done

if shard_should_test; then
  # Frames 0 and 1 of anim_blend_test2.webp and anim_blend_test3.webp are
  # identical; verify anim_dump produces byte-exact PAM outputs.
  "${ANIMDUMP}" -pam -prefix cmp2_ -folder "${TEST_TMPDIR}" \
    "${DATA_DIR}/anim_blend_test2.webp"
  "${ANIMDUMP}" -pam -prefix cmp3_ -folder "${TEST_TMPDIR}" \
    "${DATA_DIR}/anim_blend_test3.webp"
  for frame in 0 1; do
    diff "${TEST_TMPDIR}/cmp2_000${frame}.pam" \
      "${TEST_TMPDIR}/cmp3_000${frame}.pam"
  done

  "${ANIMDUMP}" -h
  "${ANIMDUMP}" -version
fi

# Negative tests.
set +e

if shard_should_test; then
  test_file="${DATA_DIR}/anim_blend_test2.webp"
  expect_failure "${ANIMDUMP}"
  expect_failure "${ANIMDUMP}" /tmp
  expect_failure "${ANIMDUMP}" -folder /bad_name "${test_file}"
  expect_failure "${ANIMDUMP}" -bad_option
  expect_failure "${ANIMDUMP}" -folder
  expect_failure "${ANIMDUMP}" -prefix
fi

shard_finish_test
