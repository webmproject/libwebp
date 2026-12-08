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
# Author: skal@google.com
#
# WebP encoding/decoding test

set -e

source "$(dirname "$0")/test_helpers.sh"

ENC_EXACT=("${ENC}" -exact)

input_ppm="${TEST_DATA_LOSSLESS_DIR}/grid.pam"
resize_input="${TEST_DATA_DIR}/icc_xmp_ex.webp"
tmp_file="${TEST_TMPDIR}/test.webp"
tmp_file2="${TEST_TMPDIR}/test2.webp"
tmp1="${TEST_TMPDIR}/test1.pgm"
tmp2="${TEST_TMPDIR}/test2.pgm"
raw_yuv="${TEST_TMPDIR}/input.yuv"
"${ENC_EXACT[@]}" -quiet "${resize_input}" -resize 320 240 -o "${tmp_file}"
"${DEC}" -quiet "${tmp_file}" -yuv -o "${raw_yuv}"
input_yuv="${raw_yuv} -s 320 240"
yuv_options="-segments 3 -f 0 -sns 0 -crop 11 7 268 211"

check_resize() {
  dim=$("${ENC_EXACT[@]}" "${resize_input}" -resize $1 2>&1 \
    | awk '/Dimension:/ {print $2" "$3" "$4}')
  [[ "${dim}" == "$2" ]] \
    || die "Resize options: $1. Expected dimensions: $2, got: ${dim}"
}

if shard_should_test; then
  # check '-version'
  "${ENC_EXACT[@]}" -version
  "${DEC}" -version

  # check '-help'
  "${ENC_EXACT[@]}" -h
  "${ENC_EXACT[@]}" -help
  "${ENC_EXACT[@]}" -H
  "${ENC_EXACT[@]}" -longhelp

  "${DEC}" -version
  "${DEC}" -h
  "${DEC}" -help

  # check empty input
  expect_failure "${ENC_EXACT[@]}" -q 100
fi

if shard_should_test; then
  # test multi-pass with token buffer
  check_enc_dec_match "-exact -pass 7 -qrange 20 71 -f 0" \
    "${TEST_DATA_LOSSLESS_DIR}/peak.pam"

  "${ENC_EXACT[@]}" -strong "${input_ppm}" -alpha_q 23 -alpha_method 1 -alpha_cleanup \
    -o "${tmp_file}"
  "${DEC}" "${tmp_file}"

  "${ENC_EXACT[@]}" "${input_ppm}" -noalpha -f 0 -q 5 -o "${tmp_file}" -d "${tmp1}"
  "${DEC}" "${tmp_file}" -pgm -o "${tmp2}"
  diff "${tmp1}" "${tmp2}"

  "${ENC_EXACT[@]}" "${input_ppm}" -noalpha -f 0 -print_psnr -short -lossless \
    -o "${tmp_file}"
  "${DEC}" "${tmp_file}" -pgm -o "${tmp2}"

  "${ENC_EXACT[@]}" "${input_ppm}" -blend_alpha 0xca235412 -f 0 -quiet \
    -o "${tmp_file}" -d "${tmp1}"
  "${DEC}" "${tmp_file}" -pgm -o "${tmp2}"
  diff "${tmp1}" "${tmp2}"

  "${ENC_EXACT[@]}" "${input_ppm}" -blend_alpha 0x436513 -short -print_lsim -lossless \
    -psnr 39 -size 5430 -partition_limit 70 -o "${tmp_file}"
  "${DEC}" "${tmp_file}" -pgm -o "${tmp2}"
fi

if shard_should_test; then
  echo "*** TESTING -m 0 & -m 1 BUG ***"
  input_bryce="${TEST_DATA_DIR}/bryce.webp"
  for m in 0 1; do
    "${ENC_EXACT[@]}" -m "${m}" "${input_bryce}" -o "${tmp_file}"
    check_min_psnr "${input_bryce}" "${tmp_file}" 37
  done

  echo "*** TESTING SMART RGB->YUV CONVERSION (-pre 4 / -sharp_yuv) ***"
  "${ENC_EXACT[@]}" "${resize_input}" -o "${tmp_file}"
  check_min_psnr "${resize_input}" "${tmp_file}" 30
  "${ENC_EXACT[@]}" "${resize_input}" -o "${tmp_file}" -sharp_yuv
  check_min_psnr "${resize_input}" "${tmp_file}" 30
  "${ENC_EXACT[@]}" "${resize_input}" -o "${tmp_file}" -pre 4
  check_min_psnr "${resize_input}" "${tmp_file}" 30
fi

if shard_should_test; then
  echo "*** TESTING RESIZE MODES ***"
  resize_input_dim="500 x 260"
  check_resize "200 200" "200 x 200"
  check_resize "200 0" "200 x 104"
  check_resize "0 390" "750 x 390"
  # -resize_mode down_only
  check_resize "100 100 -resize_mode down_only" "100 x 100"
  check_resize "100 0 -resize_mode down_only" "100 x 52"
  check_resize "0 520 -resize_mode down_only" "${resize_input_dim}"
  check_resize "400 200 -resize_mode down_only" "400 x 200"
  check_resize "600 300 -resize_mode down_only" "${resize_input_dim}"
  check_resize "500 300 -resize_mode down_only" "${resize_input_dim}"
  check_resize "600 260 -resize_mode down_only" "${resize_input_dim}"
  # -resize_mode up_only
  check_resize "20 20 -resize_mode up_only" "${resize_input_dim}"
  check_resize "100 0 -resize_mode up_only" "${resize_input_dim}"
  check_resize "0 520 -resize_mode up_only" "1000 x 520"
  check_resize "400 300 -resize_mode up_only" "400 x 300"
  check_resize "600 300 -resize_mode up_only" "600 x 300"
  check_resize "500 300 -resize_mode up_only" "500 x 300"
  check_resize "600 200 -resize_mode up_only" "600 x 200"
  # -resize_mode always
  check_resize "100 100 -resize_mode always" "100 x 100"
  check_resize "600 300 -resize_mode always" "600 x 300"
  check_resize "20 20 -resize_mode always" "20 x 20"

  echo "*** TESTING IMAGE HINT ***"
  "${ENC_EXACT[@]}" "${input_ppm}" -hint photo -lossless -o "${tmp_file}"
  "${DEC}" "${tmp_file}" -pam -o "${tmp1}"

  "${ENC_EXACT[@]}" "${input_ppm}" -hint picture -lossless -o "${tmp_file}"
  "${DEC}" "${tmp_file}" -pam -o "${tmp2}"
  cmp -b "${tmp1}" "${tmp2}"

  "${ENC_EXACT[@]}" "${input_ppm}" -lossless -o "${tmp_file}"
  "${DEC}" "${tmp_file}" -pam -o "${tmp2}"
  cmp -b "${tmp1}" "${tmp2}"
fi

if shard_should_test; then
  echo "*** TEST ALPHA FILTER ***"
  for filter in none fast best; do
    rm -f ${tmp_file}
    "${ENC_EXACT[@]}" ${input_ppm} -alpha_filter ${filter} -o ${tmp_file}
    "${DEC}" ${tmp_file}
  done
  echo "*** TEST PRESET ***"
  for p in photo default picture drawing icon text; do
    rm -f ${tmp_file}
    "${ENC_EXACT[@]}" ${input_ppm} -preset ${p} -o ${tmp_file}
    "${DEC}" ${tmp_file}
  done
fi

# test for lower method/quality settings.
for m in 0 1; do
  if shard_should_test; then
    for q in 0 10 20; do
      "${ENC_EXACT[@]}" ${input_ppm} -lossless -m ${m} -q ${q} -o ${tmp_file}
      "${DEC}" ${tmp_file}
    done
  fi
done

if shard_should_test; then
  # test -z options
  echo "*** TESTING -z OPTION ***"
  "${ENC_EXACT[@]}" ${input_ppm} -lossless -o ${tmp_file}
  "${DEC}" ${tmp_file} -pgm -o ${tmp1}   # reference output
  for z in $(seq 0 9); do
    "${ENC_EXACT[@]}" ${input_ppm} -hint graph -v -z ${z} -o ${tmp_file}
    "${DEC}" ${tmp_file} -pgm -o ${tmp2}
    diff ${tmp1} ${tmp2}
  done
fi

if shard_should_test; then
  # check invalid -z values
  echo "*** TESTING INVALID -z VALUES ***"
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -z -1
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -z 10

  # check that -q and -m invalidates -z setting (-q 75 and -m 4 are defaults)
  "${ENC_EXACT[@]}" ${input_ppm} -q 75 -m 4 -o ${tmp1}
  "${ENC_EXACT[@]}" ${input_ppm} -z 7 -q 75 -o ${tmp2}
  diff ${tmp1} ${tmp2}
  "${ENC_EXACT[@]}" ${input_ppm} -m 4 -z 5 -o ${tmp2}
  diff ${tmp1} ${tmp2}
fi

# Exercise the code for segments=1 bypass feature.
echo "*** TESTING segments=1 BYPASS ***"
for m in 0 1 2 3 4 5 6; do
  if shard_should_test; then
    "${ENC_EXACT[@]}" -segments 1 -sns 23 -m ${m} ${input_ppm} -o ${tmp_file}
    "${DEC}" ${tmp_file}
  fi
done

if shard_should_test; then
  echo "*** TESTING INVALID INPUT NAMES ***"
  # test empty input
  expect_failure "${ENC_EXACT[@]}" --
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -o /tmp

  # check that a file starting with '-' works
  (cd ${TEST_TMPDIR} &&
    ln -sf ${input_ppm} -- -input.ppm &&
    "${ENC_EXACT[@]}" -- -input.ppm && rm -- -input.ppm)
fi

if shard_should_test; then
  echo "*** TESTING INVALID METADATA ***"
  # test invalid -metadata configurations
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata al
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata alll
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata no
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata nonee
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata exi
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata exiff
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata ic
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata iccpp
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata xm
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata xmpp
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata ic,xmp
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -metadata xmp,ic
fi

if shard_should_test; then
  echo "*** TESTING INVALID NUMERICAL VALUES ***"
  # test invalid numerical values
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -q -lossless
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -resize 250 -q
  echo "*** TEST INVALID CROP ***"
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop a 2 3 4
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop 1 a 3 4
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop 1 2 a 4
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop 1 2 3 a
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop -1 2 3 4
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop 1 -2 3 4
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop 1 2 -3 4
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -crop 1 2 3 -4
  echo "*** TEST INVALID RESIZE ***"
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -resize 65536 65536
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -resize 100 100 -resize_mode none
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -resize 100 100 -resize_mode
  echo "*** TEST INVALID OPTIONS ***"
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -hint bad_hint
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -alpha_method
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -alpha_method 2
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -alpha_method -1
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -alpha_filter bad_filter
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -partition_limit -2
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -partition_limit 400
  expect_failure "${ENC_EXACT[@]}" ${tmp_file} -preset bad_preset
  "${ENC_EXACT[@]}" ${input_ppm} -lossless -d ${tmp_file} # <- not fatal
  "${ENC_EXACT[@]}" ${input_ppm} -d /tmp # <- not fatal
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -d
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -pass 6 -q 54 -qrange 30 0
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -pass 6 -q 54 -qrange
  expect_failure "${ENC_EXACT[@]}" ${input_ppm} -pass 6 -q 54 -qrange 0
fi

if shard_should_test; then
  # test -progress with a small output resolution
  "${ENC_EXACT[@]}" ${input_yuv} -crop 0 0 10 10 -progress -o "${tmp_file}"

  # for coverage purpose, test the -yuv option:
  "${DEC}" "${tmp_file}" -yuv -o "${tmp2}"
fi

# For all values of method, iterate on sampled {0, 25, 50, 75, 100} quality
# factor. Test the -jpeg_like and -low_memory flags too.
for m in $(seq 0 6); do
  if shard_should_test; then
    for q in $(seq 0 25 100); do
      opts2="-exact ${yuv_options} -short -q ${q} -m ${m}"
      check_enc_dec_match "${opts2}" ${input_yuv}
      check_enc_dec_match "${opts2} -jpeg_like" ${input_yuv}
      check_enc_dec_match "${opts2} -low_memory" ${input_yuv}
    done
  fi
done

if shard_should_test; then
  echo "*** TESTING EXOTIC OPTIONS ***"
  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -sns 50 -partition_limit 100 \
         -af -nostrong -f 40 -sharpness 2 -map 3 -size 34000 \
         -print_lsim -pass 5 -q 45 -qrange 50 80 -m 6 -o "${tmp_file}" \
         -d "${tmp1}"
  "${DEC}" "${tmp_file}"

  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -sns 50 -partition_limit 50 -af -f 12 \
         -sharpness 6 -map 2 -psnr 42 -pass 3 -qrange 19 19 -q 20 -m 5 \
         -print_psnr -o "${tmp_file}" -d "${tmp1}"
  "${DEC}" "${tmp_file}"

  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -psnr 41 -f 0 -nostrong -pre 1 -short \
         -sns 80 -print_ssim -pass 5 -q 56 -qrange 56 56 -m 4 \
         -o "${tmp_file}" -d "${tmp1}"
  "${DEC}" "${tmp_file}" -pgm -o "${tmp2}"
  diff "${tmp1}" "${tmp2}"
fi

if shard_should_test; then
  echo "*** TESTING -pass 6 ***"
  # verify that not setting the -pass option while using -psnr or -size
  # will default to using 6 passes.
  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -psnr 40 -qrange -2 110 -pass 6 \
         -o "${tmp_file}"
  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -psnr 40 -qrange -2 110 -o "${tmp_file2}"
  diff "${tmp_file}" "${tmp_file2}"

  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -size 150000 -pass 6 -o "${tmp_file}"
  "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -size 150000 -o "${tmp_file2}"
  diff "${tmp_file}" "${tmp_file2}"
fi

echo "*** TESTING MAP PRINTING ***"
for map in $(seq 1 8); do  # <- note that '8' is invalid, but we test it
  if shard_should_test; then
    "${ENC_EXACT[@]}" ${yuv_options} ${input_yuv} -map "${map}" -f 0 -sns 27 \
           -sharpness 6 -pass 2 -q 56 -m 0 -o "${tmp_file}" -d "${tmp1}"
    "${DEC}" "${tmp_file}" -pgm -o "${tmp2}"
    diff "${tmp1}" "${tmp2}"
  fi
done

if shard_should_test; then
  # test dithering (-pre 2). Only kicks in at high quality setting.
  echo "*** TESTING DITHERING ***"
  "${ENC_EXACT[@]}" ${input_yuv} -o "${tmp_file}" -q 99
  "${ENC_EXACT[@]}" ${input_yuv} -o "${tmp_file2}" -q 99 -pre 2
  check_min_psnr "${tmp_file}" "${tmp_file2}" 45

  # test psnr/SSIM/... calculation in both YUVA and ARGB mode
  for mode in print_psnr print_ssim print_lsim; do
    "${ENC_EXACT[@]}" ${input_yuv} -"${mode}" -lossless
    "${ENC_EXACT[@]}" ${input_yuv} -"${mode}"
  done
fi

if shard_should_test; then
  # check invalid -s values
  echo "*** TESTING INVALID -s VALUES ***"
  expect_failure "${ENC_EXACT[@]}" "${raw_yuv}" -s 16384 240
  expect_failure "${ENC_EXACT[@]}" "${raw_yuv}" -s 320 16384
  expect_failure "${ENC_EXACT[@]}" "${raw_yuv}" -s -1 240
  expect_failure "${ENC_EXACT[@]}" "${raw_yuv}" -s 320 -1
  expect_failure "${ENC_EXACT[@]}" "${raw_yuv}" -s 320 241
  expect_failure "${ENC_EXACT[@]}" "${raw_yuv}" -s 320 239
  "${ENC_EXACT[@]}" "${raw_yuv}" -s 320 240 || die
  "${ENC_EXACT[@]}" -s 320 240 -- - < "${raw_yuv}" || die
fi

shard_finish_test
