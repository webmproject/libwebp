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
# Author: vikasa@google.com
#
# WebP Mux creation, extraction, and CLI argument tests.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

DIR="${TEST_DATA_DIR}"
SIMPLE_WEBP="${TEST_ROOT_DIR}/examples/test.webp"
UNKNOWN_WEBP="${DIR}/test.webp"
ICC_XMP_WEBP="${DIR}/icc_xmp_ex.webp"
ALPHA_WEBP="${DIR}/lossy_alpha1.webp"
ANIM_WEBP="${DIR}/anim_blend_test2.webp"

tmp_img="${TEST_TMPDIR}/tmp.webp"
tmp_frgm="${TEST_TMPDIR}/tmp_frgm.webp"
tmp_icc_file="${TEST_TMPDIR}/test.icc"
tmp_xmp_file="${TEST_TMPDIR}/test.xmp"
tmp_img_err="${TEST_TMPDIR}/tmp_err.webp"
tmp_log="${TEST_TMPDIR}/tmp_log.txt"

# Extract ICC & XMP from reference container, re-mux onto simple WebP, verify
# round-trip extraction and stripping.
call_mux "${tmp_icc_file}" -get icc "${ICC_XMP_WEBP}"
call_mux "${tmp_xmp_file}" -get xmp "${ICC_XMP_WEBP}"

call_mux "${tmp_img}" -set icc "${tmp_icc_file}" "${SIMPLE_WEBP}"
call_mux "${tmp_img}" -set xmp "${tmp_xmp_file}" "${tmp_img}"

call_mux "${TEST_TMPDIR}/out.icc" -get icc "${tmp_img}"
diff "${tmp_icc_file}" "${TEST_TMPDIR}/out.icc" || exit 1
call_mux "${TEST_TMPDIR}/out.xmp" -get xmp "${tmp_img}"
diff "${tmp_xmp_file}" "${TEST_TMPDIR}/out.xmp" || exit 1

call_mux "${tmp_img}" -strip icc "${tmp_img}"
call_mux "${tmp_img}" -strip xmp "${tmp_img}"
diff "${SIMPLE_WEBP}" "${tmp_img}" || exit 1

# Check that filenames starting with '-' work with -info/-set/-get/-strip.
(cd "${TEST_TMPDIR}" &&
  ln -sf "${SIMPLE_WEBP}" -- -input.webp &&
  call_mux none -info -input.webp && rm -- -input.webp)

for m in icc xmp; do
  meta_var="tmp_${m}_file"
  meta_file="${!meta_var}"
  (cd "${TEST_TMPDIR}" &&
    ln -sf "${meta_file}" -- -input.meta &&
    call_mux "${tmp_img}" -set "${m}" -input.meta "${tmp_img}" &&
    rm -- -input.meta)
  (cd "${TEST_TMPDIR}" &&
    ln -sf "${tmp_img}" -- -input.webp &&
    call_mux "${TEST_TMPDIR}/dash.${m}" -get "${m}" -- -input.webp &&
    diff "${meta_file}" "${TEST_TMPDIR}/dash.${m}" &&
    rm -- -input.webp)
  (cd "${TEST_TMPDIR}" &&
    ln -sf "${ICC_XMP_WEBP}" -- -input.webp &&
    call_mux "${tmp_img}" -strip "${m}" -- -input.webp &&
    rm -- -input.webp)
done

# Extract individual frames (including frame 0 = last frame) from an animation.
for cnt in 1 2 3 4; do
  call_mux "${tmp_frgm}_${cnt}" -get frame "${cnt}" "${ANIM_WEBP}"
done
call_mux "${tmp_frgm}_last" -get frame 0 "${ANIM_WEBP}"
diff "${tmp_frgm}_4" "${tmp_frgm}_last" || exit 1

# Re-create an animation with mixed dispose/blend options, loop, bgcolor, and
# duration updates.
call_mux "${tmp_img}" \
  -frame "${tmp_frgm}_1" +33+0+0+0 \
  -frame "${tmp_frgm}_2" +34+0+0+0-b \
  -frame "${tmp_frgm}_3" +35+0+0+1+b \
  -frame "${tmp_frgm}_4" +36+0+0+1-b \
  -bgcolor 127,128,129,130
call_mux "${tmp_img}" -set icc "${tmp_icc_file}" "${tmp_img}"
call_mux "${tmp_img}" -set xmp "${tmp_xmp_file}" "${tmp_img}"
call_mux "${tmp_img}" -set loop 4 "${tmp_img}"
call_mux none -info "${tmp_img}"
grep "Loop Count : 4" "${tmp_log}"
call_mux "${tmp_img}" -set loop 9 "${tmp_img}"
call_mux none -info "${tmp_img}"
grep "Loop Count : 9" "${tmp_log}"
grep "Background color : 0x7F808182" "${tmp_log}"
call_mux "${tmp_img}" -set bgcolor 1,2,3,4 "${tmp_img}"
call_mux none -info "${tmp_img}"
grep "Background color : 0x01020304" "${tmp_log}"

call_mux "${tmp_img}" -duration 44 "${tmp_img}"
call_mux "${tmp_img}" -duration 23,-2,-1 "${tmp_img}"
call_mux "${tmp_img}" -duration 26,5,5 "${tmp_img}"
call_mux "${tmp_img}" -duration 0,3,0 "${tmp_img}"
call_mux "${tmp_img}" -duration 29,3,70 "${tmp_img}"
call_mux "${tmp_img}" -duration 30,-1,2 "${tmp_img}"
call_mux "${tmp_img}" -duration 31,3,2 "${tmp_img}"
call_mux "${tmp_img}" -duration 31,2,2,-1,-1,-1 "${tmp_img}"
call_mux "${tmp_img}" -duration 32,-1 "${tmp_img}"
call_mux "${tmp_img}" -duration 33,8 "${tmp_img}"
call_mux "${tmp_img}" -duration 34,4 "${tmp_img}"
call_mux none -info "${tmp_img}"

# Setting duration on a single-frame WebP should be a no-op.
call_mux "${tmp_frgm}" -duration 25 "${SIMPLE_WEBP}"
diff "${tmp_frgm}" "${SIMPLE_WEBP}" || exit 1

# Test -info and help/version flags.
call_mux none -info "${SIMPLE_WEBP}"
call_mux none -info "${UNKNOWN_WEBP}"
call_mux none -info "${ICC_XMP_WEBP}"
call_mux none -info "${ALPHA_WEBP}"
call_mux none -info "${ANIM_WEBP}"
call_mux none -info "${DIR}/false_positive_vp8x_alpha_flag.webp"
call_mux none -h
call_mux none -help
call_mux none -version

# Test invalid command-line arguments.
set +e

expect_failure call_mux none bad_option
expect_failure call_mux none --

expect_failure call_mux "${tmp_img_err}" -get frame 2 -get frame 1 "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -get frame 2 frame 1 "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -get frame 2 1 "${tmp_img}"

expect_failure call_mux "${tmp_img_err}" -set ICC "${tmp_icc_file}" "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -set icc "${tmp_icc_file}" \
  -set xmp "${tmp_xmp_file}" "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -set icc "${tmp_icc_file}" \
  xmp "${tmp_xmp_file}" "${tmp_img}"

expect_failure call_mux "${tmp_img_err}" -strip icc -strip xmp "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -strip icc xmp "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -strip "${tmp_img}"

expect_failure call_mux none -info "${tmp_img}" -info "${tmp_frgm}"

expect_failure call_mux "${tmp_img_err}" \
  -frame "${SIMPLE_WEBP}" +100+0+0+0 \
  -frame "${SIMPLE_WEBP}" +100+0+0+0 \
  -loop 10 -loop 20

expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0+
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0-
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0+b+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0-b+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0*b+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0+c+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0b+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +
expect_failure call_mux "${tmp_img_err}" -frgm "${SIMPLE_WEBP}" +10

expect_failure call_mux "${tmp_xmp_file}" -get xmp "${tmp_img}" -o "${tmp_img_err}"
expect_failure call_mux "${tmp_img_err}" -loop 10

expect_failure call_mux "${tmp_img_err}" \
  -frame "${SIMPLE_WEBP}" +100+0+0+0 \
  -frgm "${SIMPLE_WEBP}" +100+0+0+0 \
  -loop 10

expect_failure call_mux "${tmp_img_err}" -get xmp -set icc "${tmp_icc_file}" \
  "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" 100+0+0+0 -loop 15 \
  -get icc "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" 100+0+0 -loop 15 \
  icc "${tmp_img}"
expect_failure call_mux "${tmp_img_err}" -set xmp "${tmp_xmp_file}" -loop 20 \
  -frame "${SIMPLE_WEBP}" 100

expect_failure call_mux "${tmp_img_err}" -set icc "${tmp_icc_file}"
expect_failure call_mux none -set icc "${tmp_icc_file}" "${SIMPLE_WEBP}"
expect_failure call_mux "${tmp_img_err}"
expect_failure call_mux "${tmp_img_err}" -set "${SIMPLE_WEBP}"
expect_failure call_mux none -l "${SIMPLE_WEBP}"

expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0 -loop -1
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0 -loop 65536
expect_failure call_mux "${tmp_img_err}" -frame "${SIMPLE_WEBP}" +100+0+0+0 -loop a
expect_failure call_mux "${tmp_frgm}" -get frame a "${ANIM_WEBP}"

expect_failure call_mux "${tmp_frgm}" -set loop -1 "${ANIM_WEBP}"
expect_failure call_mux "${tmp_frgm}" -set loop 65536 "${ANIM_WEBP}"

expect_failure call_mux none -duration
expect_failure call_mux "${tmp_img_err}" -duration -1 "${ANIM_WEBP}"

declare -a invalid_files=(
  "error_vp8_vp8x.webp"
  "invalid_anmf_chunk_size.webp"
  "crbug-310257-x_offset_overflow.webp"
  "invalid_truncated_riff.webp"
)

for invalid_file in "${invalid_files[@]}"; do
  expect_failure call_mux none -info "${DIR}/${invalid_file}"
done

exit 0
