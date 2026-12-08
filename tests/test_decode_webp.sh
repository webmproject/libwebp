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
# Authors: vikasa@google.com
#          urvang@google.com
#
# WebP-lossy decoding tests.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1
set -e

DATA_DIR="${TEST_DATA_DIR}"
LOSSLESS_DIR="${TEST_DATA_LOSSLESS_DIR}"

# Check the -bmp -flip options.
"${DEC}" "${DATA_DIR}/lossy_alpha1.webp" -bmp -flip \
  -o "${TEST_TMPDIR}/flip_lossy.bmp"
"${DEC}" "${LOSSLESS_DIR}/lossless_vec_1_0.webp" -bmp -flip \
  -o "${TEST_TMPDIR}/flip_lossless.bmp"

# Scaling, just validate the options work and decode succeeds
for opt in scale resize; do
  for output_type in ppm pgm pam yuv; do
    "${DEC}" "${DATA_DIR}/lossy_alpha1.webp" -${opt} 1000 307 -${output_type}
    "${DEC}" "${DATA_DIR}/lossy_alpha1.webp" -${opt} 1000 0 -${output_type}
    "${DEC}" "${DATA_DIR}/lossy_alpha1.webp" -${opt} 0 307 -${output_type}
    "${DEC}" "${DATA_DIR}/small_31x13.webp" -${opt} 31 13 -${output_type}
    "${DEC}" "${DATA_DIR}/small_31x13.webp" -${opt} 31 0 -${output_type}
    "${DEC}" "${DATA_DIR}/small_31x13.webp" -${opt} 0 13 -${output_type}
    "${DEC}" "${DATA_DIR}/small_1x1.webp" -${opt} 51 51 -${output_type}
  done
done

# Cover rescaler extreme cases.
check_scaling_decode "${DATA_DIR}/bryce.webp" 71 71
check_scaling_decode "${DATA_DIR}/bryce.webp" 101 101
check_scaling_decode "${DATA_DIR}/small_1x1.webp" 31 31

# Check that -nofilter persists even when scaling to a size where
# bypass_filtering wouldn't be forced due to a large downsampling ratio.
"${DEC}" "${DATA_DIR}/vp80-00-comprehensive-012.webp" -resize 132 0 -pam \
  -o "${TEST_TMPDIR}/tmp0.pam"
"${DEC}" "${DATA_DIR}/vp80-00-comprehensive-012.webp" -resize 132 0 -nofilter \
  -pam -o "${TEST_TMPDIR}/tmp1.pam"
diff -qs "${TEST_TMPDIR}/tmp0.pam" "${TEST_TMPDIR}/tmp1.pam" && die

# check we die correctly on bad input/output files
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -o /tmp
expect_failure "${DEC}" /tmp
expect_failure "${DEC}" --

# test invalid numerical values
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -dither -ppm
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -crop a 2 3 4
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -crop 1 a 3 4
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -crop 1 2 a 4
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -crop 1 2 3 a
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -resize 0 0
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -resize a 10
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -resize 10 a
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -scale 0 0
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -scale a 10
expect_failure "${DEC}" ${DATA_DIR}/small_1x13.webp -scale 10 a

# check that a file starting with '-' works
(cd ${TEST_TMPDIR} &&
  ln -sf ${DATA_DIR}/small_31x13.webp -- -small.webp &&
  "${DEC}" -- -small.webp && rm -- -small.webp)

# test -quiet option
"${DEC}" ${DATA_DIR}/small_31x13.webp -quiet | wc -c | grep "^0" || die
"${DEC}" ${DATA_DIR}/small_31x13.webp -quiet -v | wc -c | grep "^0" || die

# check overflow in external buffer allocation
"${DEC}" ${DATA_DIR}/small_1x13.webp -external_memory 1 -pixel_format YUV \
  -resize 20000000 143

# Headerless decoding: simple VP8 and ALPH+VP8 should succeed.
headerless_decode_simple "${TEST_ROOT_DIR}/examples/test.webp"
headerless_decode_simple "${DATA_DIR}/test.webp"
headerless_decode_ext "${DATA_DIR}/lossy_alpha1.webp"

# Headerless decoding starting at ICCP, ANIM, or ANMF should fail.
expect_failure headerless_decode_ext "${DATA_DIR}/icc_xmp_ex.webp"
expect_failure headerless_decode_ext "${DATA_DIR}/anim_blend_test2.webp"
expect_failure headerless_decode 44 "${DATA_DIR}/anim_blend_test2.webp"

exit 0
