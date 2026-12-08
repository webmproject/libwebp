#!/bin/bash
# Copyright 2017 Google Inc.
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
# Tests for PNM decoding in imageio

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1
set -e

tmp_file=${TEST_TMPDIR}/tmp.pnm

# test some broken files
echo "TEST BROKEN INPUT FILES"
set +e

test_bad_pnm() {
  echo "  ====  TEST ${1} ==== "
  echo -n -e "${2}" > ${tmp_file}
  expect_failure "${ENC}" ${tmp_file} -quiet
  echo "OK"
}

test_missing_tags_pnm() {
  echo "  ====  TEST ${1} ==== "
  echo -n -e "${2}" > ${tmp_file}
  local msg="${3}"
  local restore_errexit=0
  if [[ $- == *e* ]]; then
    restore_errexit=1
    set +e
  fi
  "${ENC}" "${tmp_file}" -quiet 2> "${tmp_file}.err"
  expect_normal_failure
  if [[ ${restore_errexit} -eq 1 ]]; then
    set -e
  fi
  grep -q "${msg}" ${tmp_file}.err || {
    echo "Missing error message '${msg}' for ${1}. Got:"
    cat ${tmp_file}.err
    die "PNM reading failed"
  }
  echo "OK"
}

if shard_should_test; then
  echo "TEST SIGNATURE"
  test_bad_pnm " 1-0" ""
  test_bad_pnm " 1-1" "P"
  test_bad_pnm " 1-2" "P8"
  test_bad_pnm " 1-3" "#"
  test_bad_pnm " 1-4" " "
  test_bad_pnm " 1-5" "\\n"
  test_bad_pnm " 1-6" ""
fi

if shard_should_test; then
  echo "TEST COMMENTS"
  test_bad_pnm " 2-1" "P5\\n#comment\\n#another"
  test_bad_pnm " 2-1" "P5\\n#comment\\n\\n#another"
  test_bad_pnm " 2-2" "P5#wrong comment"
  test_bad_pnm " 2-3" "\\nP5"
  test_bad_pnm " 2-4" "\\nP9#comment"
  test_bad_pnm " 2-5" "\\nP9\\n#comment"
  test_bad_pnm " 2-6" "#comment\\n#another comment\\n"
fi

if shard_should_test; then
  echo "TEST P6 HEADER"
  test_bad_pnm " 3-1" "P6\\n1\\n"
  test_bad_pnm " 3-2" "P6\\n1#\\n"
  test_bad_pnm " 3-3" "P6\\n#\\n1"
  test_bad_pnm " 3-4" "P6\\n#\\n1 1"
  test_bad_pnm " 3-5" "P6\\n#\\n1 1\\n#"
  test_bad_pnm " 3-6" "P6\\n#\\n1 1\\n255\\n"
fi

if shard_should_test; then
  echo "TEST P7 HEADER"
  # we try different ordering on complete header, with invalid values
  test_bad_pnm " 7-1" \
    "P7\\n#comment\\nWIDTH -1\\nHEIGHT 1\\nDEPTH 3\\nMAXVAL 217\\nENDHDR\\n"
  test_bad_pnm " 7-2" \
    "P7\\nWIDTH 1\\n#comment\\n\\nHEIGHT -1\\nDEPTH 3\\nMAXVAL 200\\nENDHDR\\n"
  test_bad_pnm " 7-3" \
    "P7\\nHEIGHT 1\\nWIDTH 4294967295\\nMAXVAL 177\\n#comment\\nDEPTH 3\\n\
ENDHDR"
  test_bad_pnm " 7-4" \
    "P7\\nWIDTH 1\\n#comment\\nMAXVAL 1\\nDEPTH 3\\nHEIGHT 4294967295\\n\
ENDHDR\\n"
  test_bad_pnm " 7-5" \
    "P7\\nWIDTH 1\\n#comment\\nMAXVAL -1\\nDEPTH 3\\nHEIGHT 1\\nENDHDR\\n"
  test_bad_pnm " 7-6" \
    "P7\\nWIDTH 1\\n#comment\\nMAXVAL 4294967295\\nDEPTH 3\\nHEIGHT 1\\n\
ENDHDR\\n"
  test_bad_pnm " 7-7" \
    "P7\\nWIDTH 1\\n#comment\\nMAXVAL 65536\\nDEPTH 3\\nHEIGHT 1\\n\
ENDHDR\\n"
  # try valid values, but incomplete header
  test_bad_pnm " 7-8" \
    "P7\\nWIDTH 1#comment\\n\\nHEIGHT 1\\nDEPTH 1\\nENDHDR\\n@"
  test_bad_pnm " 7-9" \
    "P7\\nWIDTH 1#comment\\n\\nHEIGHT 1\\nMAXVAL 3\\nENDHDR\\n@"
  test_bad_pnm " 7-a" \
    "P7\\nWIDTH 1\\n\\nDEPTH 1\\nMAXVAL 3\\nENDHDR\\n@"
  test_bad_pnm " 7-b" \
    "P7\\nHEIGHT 1\\nDEPTH 1\\nMAXVAL 3\\nENDHDR\\n@"
  # try unhandled TUPLTYPE values
  test_bad_pnm " 7-c" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 1\\nMAXVAL 3\\nTUPLTYPE\\n@"
  test_bad_pnm " 7-d" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 1\\nMAXVAL 3\\nTUPLTYPE BGR\\n@"
  test_bad_pnm " 7-e" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 1\\nMAXVAL 3\\nTUPLTYPE RGBA\\n@"
  # try valid but inconsistent TUPLTYPE/DEPTH values
  test_bad_pnm " 7-f" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 3\\nMAXVAL 1\\nTUPLTYPE RGB_ALPHA\\n\
ENDHDR\\n@@@@"
  test_bad_pnm " 7-10" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 4\\nMAXVAL 1\\nTUPLTYPE RGB\\nENDHDR\\n\
@@@"
  test_bad_pnm " 7-11" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 4\\nMAXVAL 1\\nTUPLTYPE GRAYSCALE\\n\
ENDHDR\\n@"
  # try invalid or unhandled DEPTH values
  test_bad_pnm " 7-12" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 0\\nMAXVAL 1\\nENDHDR\\n@"
  # (wrong DEPTH/TUPLTYPE combination)
  test_bad_pnm " 7-13" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 2\\nMAXVAL 1\\nTUPLTYPE RGB\\nENDHDR\\n@@"
  test_bad_pnm " 7-14" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 5\\nMAXVAL 1\\nENDHDR\\n@@@@@"
  test_bad_pnm " 7-15" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 2147483647\\nMAXVAL 1\\nENDHDR\\n@@@@@"
  test_bad_pnm " 7-16" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 2147483648\\nMAXVAL 1\\nENDHDR\\n@@@@@"
  test_bad_pnm " 7-17" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH -2147483648\\nMAXVAL 1\\nENDHDR\\n@@@@@"

  echo "TEST MISSING TAGS"
  test_missing_tags_pnm " 9-1" \
    "P7\\nHEIGHT 1\\nDEPTH 3\\nMAXVAL 217\\nENDHDR\\n" \
    "PAM header error: missing tags WIDTH"
  test_missing_tags_pnm " 9-2" \
    "P7\\nWIDTH 1\\nDEPTH 3\\nMAXVAL 217\\nENDHDR\\n" \
    "PAM header error: missing tags HEIGHT"
  test_missing_tags_pnm " 9-3" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nMAXVAL 217\\nENDHDR\\n" \
    "PAM header error: missing tags DEPTH"
  test_missing_tags_pnm " 9-4" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 3\\nENDHDR\\n" \
    "PAM header error: missing tags MAXVAL"
fi

if shard_should_test; then
  echo "TEST TRUNCATE FILES"
  test_bad_pnm " 4-1" "P6\\n1 1\\n255\\n@@"
  test_bad_pnm " 4-2" "P6\\n1 1\\n#ok\\n\\n\\n\\n255\\n@@"
  test_bad_pnm " 4-3" "P5\\n2 2\\n255\\n@@@"
  test_bad_pnm " 4-4" "P5\\n2 2\\n3\\n@@@"
fi

if shard_should_test; then
  echo "TEST INVALID NUMERICAL VALUES"
  test_bad_pnm " 5-1" "P5\\n-1 1\\n255\\n@"
  test_bad_pnm " 5-2" "P5\\n1 -1\\n255\\n@"
  test_bad_pnm " 5-3" "P5\\n1 1\\n-1\\n@"
  test_bad_pnm " 5-4" "P5\\n1 1\\n65536\\n@"
  test_bad_pnm " 5-5" "P5\\n0 1\\n255\\n@"
  test_bad_pnm " 5-6" "P5\\n1 0\\n255\\n@"
  test_bad_pnm " 5-7" "P5\\n1 1\\n0\\n@"
  test_bad_pnm " 5-8" "P5\\n4294967295 1\\n255\\n@"
  test_bad_pnm " 5-9" "P5\\n1 4294967295\\n255\\n@"
  test_bad_pnm " 5-a" "P5\\n4294967296 1\\n255\\n@"
  test_bad_pnm " 5-b" "P5\\n1 4294967296\\n255\\n@"
fi

set -e
test_good_pnm() {
  echo "  ====  TEST ${1} ==== "
  echo -n -e "${2}" > ${tmp_file}
  "${ENC}" ${tmp_file} -quiet || die
  echo "OK"
}

if shard_should_test; then
  test_good_pnm " 6-1" "P6\\n1 1\\n255\\nxxx"
  test_good_pnm " 6-2" "P6 #\\n1 1\\n#\\n\\n#ok\\n255\\nxxx"
  test_good_pnm " 6-3" "P5\\n1 1\\n255\\nxxxxxxxxxxxxxxxxxxxxxxx"
  test_good_pnm " 6-4" "P5 #\\n1 1\\n#\\n\\n#ok\\n255\\nxxx"
fi

if shard_should_test; then
  test_good_pnm " 8-1" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 4\\nMAXVAL 1\\nTUPLTYPE RGB_ALPHA\\n\
ENDHDR\\n@@@@"
  test_good_pnm " 8-2" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 3\\nMAXVAL 1\\nTUPLTYPE RGB\\nENDHDR\\n\
@@@"
  test_good_pnm " 8-3" \
    "P7\\nWIDTH 1\\nHEIGHT 1\\nDEPTH 1\\nMAXVAL 1\\nTUPLTYPE GRAYSCALE\\n\
ENDHDR\\n@"
fi

shard_finish_test
