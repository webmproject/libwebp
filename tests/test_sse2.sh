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
# Author: skal@google.com
#         somnath@google.com
#
# Compare the SSE2 encoding and decoding output against the plain C

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

enc_options="-f 50"
dec_options="-ppm"
webp1="${TEST_TMPDIR}/test1.webp"
webp2="${TEST_TMPDIR}/test2.webp"
ppm1="${TEST_TMPDIR}/test1.ppm"
ppm2="${TEST_TMPDIR}/test2.ppm"

declare -a files
if [[ $# -eq 0 ]]; then
  files=(
    "${TEST_DATA_LOSSLESS_DIR}/peak.pam"
    "${TEST_DATA_DIR}/lossy_extreme_probabilities.webp"
  )
  if [[ "${WEBP_HAVE_PNG:-1}" == "1" ]]; then
    files+=("${TEST_DATA_DIR}/circle-trns-before-plte.png")
  fi
else
  files=( "$@" )
fi

for f in "${files[@]}"; do
  if [[ "${f}" != *.webp ]]; then
    "${ENC}" -noasm ${enc_options} -o "${webp1}" -- "${f}"
    "${ENC}" ${enc_options} -o "${webp2}" -- "${f}"
    diff -- "${webp1}" "${webp2}" || exit 1
    f="${webp1}"
  fi

  "${DEC}" -noasm ${dec_options} -o "${ppm1}" -- "${f}"
  "${DEC}" ${dec_options} -o "${ppm2}" -- "${f}"
  diff -- "${ppm1}" "${ppm2}" || exit 1
done
