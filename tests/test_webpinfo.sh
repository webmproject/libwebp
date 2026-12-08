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
# webpinfo test.

set -e
source "$(dirname "$0")/test_helpers.sh"

DATA_DIR="${TEST_DATA_DIR}"
WEBPINFO="${WEBP_BINDIR}/webpinfo"

valid_files=(
  "${TEST_ROOT_DIR}/examples/test.webp"
  "${DATA_DIR}/test.webp"
  "${DATA_DIR}/icc_xmp_ex.webp"
  "${DATA_DIR}/lossy_alpha1.webp"
  "${DATA_DIR}/anim_blend_test2.webp"
  "${DATA_DIR}/false_positive_vp8x_alpha_flag.webp"
)

invalid_files=(
  "${DATA_DIR}/error_vp8_vp8x.webp"
  "${DATA_DIR}/invalid_anmf_chunk_size.webp"
  "${DATA_DIR}/crbug-310257-x_offset_overflow.webp"
  "${DATA_DIR}/invalid_truncated_riff.webp"
)

declare -a options=(' ' '-diag' '-summary' '-quiet' '-diag -summary'
                    '-diag -quiet' '-summary -quiet' '-diag -summary -quiet'
                    '-diag -bitstream_info')

# Test empty input.
if shard_should_test; then
  "${WEBPINFO}" -version
  "${WEBPINFO}" -h
  "${WEBPINFO}" -H
fi

# Test valid webp files with various command line options.
for f in "${valid_files[@]}"; do
  if shard_should_test; then
    for (( i=0; i < ${#options[@]}; ++i )); do
      echo "${f} options ${options[${i}]}"
      "${WEBPINFO}" ${options[${i}]} "${f}"
    done
  fi
done

# Test multiple input files.
if shard_should_test; then
  "${WEBPINFO}" "${TEST_ROOT_DIR}/examples/test.webp" "${DATA_DIR}/test.webp"
fi

set +e

# Test invalid webp files.
for f in "${invalid_files[@]}"; do
  if shard_should_test; then
    for (( i=0; i < ${#options[@]}; ++i )); do
      echo "${f} options ${options[${i}]}"
      expect_failure "${WEBPINFO}" ${options[${i}]} "${f}"
    done
  fi
done

# Test invalid command line input.
if shard_should_test; then
  expect_failure "${WEBPINFO}"
  expect_failure "${WEBPINFO}" -diag
  expect_failure "${WEBPINFO}" -bad_command
  expect_failure "${WEBPINFO}" /tmp
fi

shard_finish_test
