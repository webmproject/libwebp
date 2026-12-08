#!/bin/bash
# Copyright 2011 Google Inc.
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
# WebP-lossless decoding tests.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

for webp_file in "${TEST_DATA_LOSSLESS_DIR}"/lossless_vec_1_*.webp; do
  check_against_reference "${webp_file}" "${TEST_DATA_LOSSLESS_DIR}/grid.pam" \
    -pam
done
for webp_file in "${TEST_DATA_LOSSLESS_DIR}"/lossless_vec_2_*.webp; do
  check_against_reference "${webp_file}" "${TEST_DATA_LOSSLESS_DIR}/peak.pam" \
    -pam
done
