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
# Common helper functions for sh-based tests.

if ! declare -F die > /dev/null 2>&1; then
  die() {
    echo "${*:-ERROR}" >&2
    exit 1
  }
fi

make_abs_path() {
  local -n target_var="$1"
  local -r base_dir="$2"
  if [[ "${target_var}" != /* && "${target_var}" != [A-Za-z]:[\\/]* ]]; then
    target_var="${base_dir}/${target_var}"
  fi
}

if [[ -z "${TEST_TMPDIR:-}" ]]; then
  TEST_TMPDIR="$(mktemp -d)" || die "Failed to create TEST_TMPDIR"
  [[ -n "${TEST_TMPDIR}" && -d "${TEST_TMPDIR}" ]] \
    || die "Invalid TEST_TMPDIR: ${TEST_TMPDIR}"
  make_abs_path TEST_TMPDIR "${PWD}"
  readonly WEBP_OWNED_TMPDIR="${TEST_TMPDIR}"
else
  make_abs_path TEST_TMPDIR "${PWD}"
  readonly WEBP_OWNED_TMPDIR=""
fi

WEBP_BASE_DIR="${TEST_SRCDIR:-${PWD}}"
WEBP_BINDIR="${WEBP_BINDIR:-.}"
make_abs_path WEBP_BINDIR "${WEBP_BASE_DIR}"
TEST_ROOT_DIR="${TEST_ROOT_DIR:-.}"
make_abs_path TEST_ROOT_DIR "${WEBP_BASE_DIR}"
TEST_DATA_DIR="${TEST_DATA_DIR:-.}"
make_abs_path TEST_DATA_DIR "${WEBP_BASE_DIR}"
TEST_DATA_LOSSLESS_DIR="${TEST_DATA_LOSSLESS_DIR:-${TEST_DATA_DIR}}"
make_abs_path TEST_DATA_LOSSLESS_DIR "${WEBP_BASE_DIR}"
unset WEBP_BASE_DIR

export GET_DISTO="${WEBP_BINDIR}/get_disto"
DEC="${WEBP_BINDIR}/dwebp"
ENC="${WEBP_BINDIR}/cwebp"
IMG2WEBP="${WEBP_BINDIR}/img2webp"
MUX="${WEBP_BINDIR}/webpmux"

set -e
trap exit_handler EXIT

# Dumps a backtrace on non-zero exit.
exit_handler() {
  local status=$?
  if [[ -n "${WEBP_OWNED_TMPDIR:-}" ]]; then
    rm -rf -- "${WEBP_OWNED_TMPDIR}"
  fi
  [[ ${status} -eq 0 ]] || die
}

################################################################################
# Function that returns true if the test id passed as parameter should be run
# by this shard. Handles the non-sharded case too, by return true always.
# The two global variables 'libwebp_test_id' and 'libwebp_test_done' are defined
# and initialized to 0 for convenience.
#
# Globals:
#   TEST_SHARD_STATUS_FILE, TEST_TOTAL_SHARDS, TEST_SHARD_INDEX
#     supplied by the testing environment
#   test_id / test_none: defined locally and updated during calls.
# Arguments: none.
# Return:
#  true if the shard is active
#  false if the shard is inactive or invalid

libwebp_test_id=0
libwebp_test_done=0
shard_should_test() {
  : $((libwebp_test_id += 1))
  if [[ -n "${TEST_SHARD_STATUS_FILE:-}" ]]; then
    touch "${TEST_SHARD_STATUS_FILE}"
  fi
  if [[ -n "${TEST_TOTAL_SHARDS:-}" && "${TEST_TOTAL_SHARDS}" -gt 1 ]]; then
    local -r total_shards="${TEST_TOTAL_SHARDS}"
    local -r shard_index="${TEST_SHARD_INDEX:-0}"
    if [[ "$((libwebp_test_id % total_shards))" -ne "${shard_index}" ]]; then
      echo "${libwebp_test_id} is not a test for our shard, skipping."
      false
      return
    fi
  fi
  : $((libwebp_test_done += 1))
  true
  return
}

# Companion function to shard_should_test(). Should be called at the very
# end of the test, to print stats.
shard_finish_test() {
  echo "Shard ID: ${TEST_SHARD_INDEX:-0}"
  echo "Tests done: ${libwebp_test_done}"
  echo "Test id: ${libwebp_test_id}"
  true
}

# Exits 0 (touching TEST_SHARD_STATUS_FILE when sharded) if the named feature
# environment variable (e.g. WEBP_HAVE_PNG) is not set to "1".
skip_if_disabled() {
  local -r var_name="$1"
  [[ "${var_name}" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] \
    || die "Invalid feature variable name: ${var_name}"
  if [[ "${!var_name:-1}" != "1" ]]; then
    # shellcheck disable=SC2310
    shard_should_test || true
    echo "${var_name} disabled, skipping $(basename "$0")."
    exit 0
  fi
}

################################################################################
# Function to check a decoded output against a reference file.
#  Globals:
#   DEC: path to dwebp wrapper
# Arguments:
#   $1: webp input file
#   $2: reference file to compare to
#   $3: extra flags to pass to dwebp (optional)
# Returns:
#   None

check_against_reference() {
  local -a extra_flags=()
  if [[ -n "${3:-}" ]]; then
    read -r -a extra_flags <<< "$3"
  fi
  "${DEC}" -o "${TEST_TMPDIR}/tmp_file" "${extra_flags[@]}" -- "$1"
  diff -- "${TEST_TMPDIR}/tmp_file" "$2" || exit 1
}

################################################################################
# Function to check a decoded output against a PAM reference.
#  Globals:
#   DEC: path to dwebp wrapper
# Arguments:
#   $1: list of .webp input files.
#       reference file is named xxx.pam if input is xxx.webp.
# Returns:
#   None

check_against_pam_reference() {
  for webp_file in "$@"; do
    local base_name="${webp_file%.webp}"
    "${DEC}" -o "${TEST_TMPDIR}/tmp.pam" -pam -- "${webp_file}"
    diff -- "${TEST_TMPDIR}/tmp.pam" "${base_name}.pam" || exit 1
  done
}

################################################################################
# Function to check a decoded output against a PNG reference.
#
# similar to check_against_pam_reference(), but with PNG reference instead.
#
check_against_png_reference() {
  for webp_file in "$@"; do
    local base_name="${webp_file%.webp}"
    "${DEC}" -o "${TEST_TMPDIR}/tmp.png" -- "${webp_file}"
    "${GET_DISTO}" "${TEST_TMPDIR}/tmp.png" "${base_name}.png" -exact
  done
}

# Verifies that scaled decoding with and without assembly produces bit-exact PAM
# output.
# Arguments:
#   $1: input WebP file path
#   $2: target width
#   $3: target height
check_scaling_decode() {
  local -r file="$1"
  local -r scale_w="$2"
  local -r scale_h="$3"
  "${DEC}" -scale "${scale_w}" "${scale_h}" -pam \
    -o "${TEST_TMPDIR}/tmp0.pam" -noasm -- "${file}"
  "${DEC}" -scale "${scale_w}" "${scale_h}" -pam \
    -o "${TEST_TMPDIR}/tmp1.pam" -- "${file}"
  cmp -b -- "${TEST_TMPDIR}/tmp0.pam" "${TEST_TMPDIR}/tmp1.pam"
}

# Verifies that the distortion (PSNR) between $1 and $2 is at least $3.
check_min_psnr() {
  [[ -x "${GET_DISTO}" ]] || die "GET_DISTO not executable: ${GET_DISTO}"
  local out
  out=$("${GET_DISTO}" -alpha "$1" "$2") \
    || die "get_disto failed for $1 vs $2"
  awk -v min="$3" '{print} NR > 0 && $2 >= min {ok = 1} END {exit !ok}' \
    <<< "${out}" || die "PSNR below $3 for $1 vs $2"
}

# Removes '$1' bytes from the beginning of '$2'.
# '$3' if present is the reference output.
headerless_decode() {
  local -r src="$2"
  local -r headerless_src="${TEST_TMPDIR}/headerless.webp"

  dd if="${src}" ibs="$1" skip=1 of="${headerless_src}" 2> /dev/null
  if [[ $# -gt 2 && ("$3" != *.png || "${WEBP_HAVE_PNG:-1}" == "1") ]]; then
    local -r headerless_dst="${TEST_TMPDIR}/headerless.png"
    "${DEC}" "${headerless_src}" -o "${headerless_dst}"
    local retval=$?
    if [[ ${retval} -eq 0 ]]; then
      "${GET_DISTO}" "${headerless_dst}" "$3" -exact
      retval=$?
    fi
    return "${retval}"
  fi
  local -r headerless_dst="${TEST_TMPDIR}/headerless.pam"
  "${DEC}" "${headerless_src}" -pam -o "${headerless_dst}"
}

# Remove file header and attempt a decode.
headerless_decode_simple() {
  headerless_decode 12 "$@"
}

# Remove file header + VP8X chunk and attempt a decode.
headerless_decode_ext() {
  headerless_decode 30 "$@"
}

# Runs a tool directly and via a randomized argument file, verifying both
# invocations produce identical output and exit status.
# arg 1: binary path
# arg 2: log file path
# arg 3: output file path (or 'none' for no '-o' flag)
# arg 4+: arguments to pass to the binary
call_with_arg_file() {
  local -r bin="$1"
  local -r log_file="$2"
  local -r outfile="$3"
  shift 3
  local -r tmp_out_file1="${TEST_TMPDIR}/tmp_arg1.webp"
  local -r tmp_out_file2="${TEST_TMPDIR}/tmp_arg2.webp"
  local -r tmp_arg_file="${TEST_TMPDIR}/cmd_args.txt"

  local args1=("$@")
  local args2=("$@")
  if [[ "x${outfile}" != "xnone" ]]; then
    args1=("-o" "${tmp_out_file1}" "${args1[@]}")
    args2=("-o" "${tmp_out_file2}" "${args2[@]}")
  fi

  "${bin}" "${args1[@]}" > "${log_file}"
  local ret1=$?

  rm -f -- "${tmp_arg_file}"
  local acc=""
  local count
  : $((count = (RANDOM % 4) + 1))
  for var in "${args2[@]}"; do
    acc="${acc} ${var}"
    : $((count -= 1))
    if [[ ${count} == 0 ]]; then
      echo "${acc}" >> "${tmp_arg_file}"
      acc=""
      : $((count = (RANDOM % 4) + 1))
    fi
  done
  echo "${acc}" >> "${tmp_arg_file}"

  "${bin}" "${tmp_arg_file}" > "${log_file}_2"
  local ret2=$?

  diff -- "${log_file}" "${log_file}_2" || die "Log outputs differ"

  if [[ "x${outfile}" != "xnone" && ${ret1} -eq 0 && ${ret2} -eq 0 ]]; then
    diff -- "${tmp_out_file1}" "${tmp_out_file2}" || die "Output files differ"
    mv -f -- "${tmp_out_file1}" "${outfile}" || die "Failed to move output"
  fi
  if [[ ${ret1} -eq ${ret2} ]]; then
    return "${ret1}"
  fi
  echo "ERROR! Return values differ."
  exit 1
}

# Runs webpmux directly and via a randomized argument file.
call_mux() {
  call_with_arg_file "${MUX}" "${tmp_log:-${TEST_TMPDIR}/tmp_mux_log.txt}" "$@"
}

# Runs img2webp directly and via a randomized argument file.
call_img2webp() {
  call_with_arg_file "${IMG2WEBP}" "${TEST_TMPDIR}/tmp_img2webp_log.txt" "$@"
}

################################################################################
# Function to test encoding/decoding match.
#  Globals:
#   DEC: path to dwebp wrapper
#   ENC: path to cwebp wrapper
# Arguments:
#   $1: cwebp options
#   $2: file to test
# Returns:
#   None

# We test the output-to-stdout and -v option while at it.
check_enc_dec_match() {
  [[ $# -ge 2 ]] || die
  local -a opt_args=()
  if [[ -n "$1" ]]; then
    read -r -a opt_args <<< "$1"
  fi
  shift
  local tmp_file="${TEST_TMPDIR}/test_enc_dec_tmp.webp"
  local tmp_file_mt="${TEST_TMPDIR}/test_enc_dec_tmp_mt.webp"
  local tmp1="${TEST_TMPDIR}/test1.pgm"
  local tmp2="${TEST_TMPDIR}/test2.pgm"
  "${ENC}" "${opt_args[@]}" "$@" -o - -v -d "${tmp1}" > "${tmp_file}"
  "${DEC}" "${tmp_file}" -pgm -o "${tmp2}" -quiet
  diff "${tmp1}" "${tmp2}"
  # test multi-threaded and plain-C encoding/decoding too
  "${ENC}" "${opt_args[@]}" "$@" -o "${tmp_file_mt}" -mt -noasm
  "${DEC}" "${tmp_file_mt}" -pgm -o "${tmp2}" -mt -noasm -quiet
  diff "${tmp_file}" "${tmp_file_mt}"
  diff "${tmp1}" "${tmp2}"
}

################################################################################
# Functions common to input filetype (PNG/JPEG/TIFF) tests.
################################################################################

# Verifies input filetype support.
# Globals:
#   DEC: path to dwebp wrapper
#   ENC: path to cwebp wrapper
# Arguments:
#   $1: cwebp options
#   $2-$#: list of files to test (may be a glob)
# Returns:
#   None
verify_file_support() {
  [[ $# -ge 2 ]] || die
  local -a opt_args=()
  if [[ -n "$1" ]]; then
    read -r -a opt_args <<< "$1"
  fi
  shift

  local PGM1=${TEST_TMPDIR}/test1.pgm
  local PGM2=${TEST_TMPDIR}/test2.pgm
  local TMP_FILE="${TEST_TMPDIR}/test.webp"
  for f in "$@"; do
    for q in $(seq 0 50 100); do
      "${ENC}" "${opt_args[@]}" -o "${TMP_FILE}" -q "${q}" -d "${PGM1}" -- - \
        < "${f}"
      "${DEC}" -pgm -o - -- - < "${TMP_FILE}" > "${PGM2}"
      diff "${PGM1}" "${PGM2}"
      # check with incremental decoding too
      "${DEC}" "${TMP_FILE}" -pgm -incremental -o "${PGM2}"
      diff "${PGM1}" "${PGM2}"
    done
  done
}

# Encodes a file to webp with metadata, then extracts and compares it to the
# source(s).
#
# check_metadata "icc,xmp" "" src.jpg src.icc src.xmp
#
# Globals:
#   DEC: path to dwebp wrapper
#   ENC: path to cwebp wrapper
#   MUX: path to webpmux wrapper
# Arguments:
#   $1: cwebp options
#   $2: comma separated list of metadata to copy: exif, icc, xmp
#   $3: input file
#   $4-$#: metadata extracted from source. these files should be in the same
#          order as $1.
check_metadata() {
  [[ $# -ge 4 ]] || die
  local TMP_FILE="${TEST_TMPDIR}/test.webp"
  local metadata="$2"
  local -a opt_args=("-metadata" "${metadata}")
  if [[ -n "$1" ]]; then
    local -a extra_opts=()
    read -r -a extra_opts <<< "$1"
    opt_args+=("${extra_opts[@]}")
  fi
  local file="$3"
  shift 3

  "${ENC}" "${opt_args[@]}" -o "${TMP_FILE}" -- "${file}"
  "${MUX}" -info "${TMP_FILE}"
  local -a meta_list=()
  IFS=", " read -r -a meta_list <<< "${metadata}"
  for m in "${meta_list[@]}"; do
    TMP_METADATA="${TEST_TMPDIR}/webpmux.${m}"
    "${MUX}" -get "${m}" "${TMP_FILE}" -o "${TMP_METADATA}"
    diff "${TMP_METADATA}" "$1"
    shift
  done
}

# Calls check_metadata() using default encoder parameters.
# Globals:
#   See check_metadata()
# Arguments:
#   See check_metadata() $2-$#
check_metadata_lossy() {
  check_metadata "" "$@"
}

# Calls check_metadata() using simple lossless encoder parameters.
# Globals:
#   See check_metadata()
# Arguments:
#   See check_metadata() $2-$#
check_metadata_lossless() {
  check_metadata "-lossless -q 0" "$@"
}

# Encodes an image with metadata, extracts it, then compares it to a reference.
# Globals:
#   See check_metadata()
# Arguments:
#   $1: source image file
#   $2: metadata basename (minus extension); the reference file is expected to
#       be $2.$3, $2.$4, ...
#   $3-$#: metadata types: exif, icc, xmp
test_metadata_extraction() {
  [[ $# -ge 3 ]] || die
  local src="$1"
  local src_metadata_base="$2"
  shift 2

  local all_metadata=""
  local -a all_metadata_files=()
  # Copy each metadata type individually.
  for metadata in "$@"; do
    local metadata_file="${src_metadata_base}.${metadata}"
    check_metadata_lossy "${metadata}" "${src}" "${metadata_file}"
    check_metadata_lossless "${metadata}" "${src}" "${metadata_file}"
    all_metadata+="${metadata},"
    all_metadata_files+=("${metadata_file}")
  done

  if [[ $# -gt 1 ]]; then  # Make another pass extracting them all at once.
    check_metadata_lossy "${all_metadata}" "${src}" "${all_metadata_files[@]}"
    check_metadata_lossless "${all_metadata}" "${src}" \
      "${all_metadata_files[@]}"
  fi
}

# die()s if exit status indicates success or exceptional failure (sanitizer,
# file not found, signal or other shell reserved return).
expect_normal_failure() {
  local err=$?
  readonly err
  if [[ ${err} -eq 0 ]]; then
    die "unexpected success"
  elif [[ ${err} -eq 111 ]]; then
    die "sanitizer failure"
  elif [[ ${err} -eq 127 ]]; then
    die "unexpected 'not found' exit status"
  elif [[ ${err} -ge 128 ]]; then
    die "unexpected exit status: ${err} possible signal code: $((err - 128)))"
  fi
}

# Runs "$@" expecting a normal (non-crash, non-sanitizer) non-zero exit status,
# preserving the caller's errexit (-e) state.
expect_failure() {
  local restore_errexit=0
  if [[ $- == *e* ]]; then
    restore_errexit=1
    set +e
  fi
  "$@"
  expect_normal_failure
  if [[ ${restore_errexit} -eq 1 ]]; then
    set -e
  fi
}

# Writes a valid 16x16 baseline RGB JPEG image to $1.
write_synthetic_jpeg() {
  printf '%b' \
    '\xff\xd8\xff\xe0\x00\x10\x4a\x46\x49\x46\x00\x01\x01\x00\x00\x01' \
    '\x00\x01\x00\x00\xff\xdb\x00\x43\x00\x08\x06\x06\x07\x06\x05\x08' \
    '\x07\x07\x07\x09\x09\x08\x0a\x0c\x14\x0d\x0c\x0b\x0b\x0c\x19\x12' \
    '\x13\x0f\x14\x1d\x1a\x1f\x1e\x1d\x1a\x1c\x1c\x20\x24\x2e\x27\x20' \
    '\x22\x2c\x23\x1c\x1c\x28\x37\x29\x2c\x30\x31\x34\x34\x34\x1f\x27' \
    '\x39\x3d\x38\x32\x3c\x2e\x33\x34\x32\xff\xdb\x00\x43\x01\x09\x09' \
    '\x09\x0c\x0b\x0c\x18\x0d\x0d\x18\x32\x21\x1c\x21\x32\x32\x32\x32' \
    '\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32' \
    '\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32' \
    '\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\x32\xff\xc0' \
    '\x00\x11\x08\x00\x10\x00\x10\x03\x01\x22\x00\x02\x11\x01\x03\x11' \
    '\x01\xff\xc4\x00\x15\x00\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00' \
    '\x00\x00\x00\x00\x00\x00\x06\x07\xff\xc4\x00\x18\x10\x01\x00\x03' \
    '\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x05\x00\x22' \
    '\x31\xa1\xff\xc4\x00\x14\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00' \
    '\x00\x00\x00\x00\x00\x00\x00\x00\xff\xc4\x00\x18\x11\x00\x03\x01' \
    '\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x03\x05' \
    '\x21\x31\xff\xda\x00\x0c\x03\x01\x00\x02\x11\x03\x11\x00\x3f\x00' \
    '\x9b\x9c\x06\x52\x2e\x38\x0c\xa7\x22\x43\x80\xca\x72\x2e\x38\x0c' \
    '\xa4\x29\xa2\x0d\xee\x69\xff\xd9' > "$1"
}

# Make sanitizer failures identifiable.
export ASAN_OPTIONS+=":exitcode=111"
export HWASAN_OPTIONS+=":exitcode=111"
export MSAN_OPTIONS+=":exitcode=111"
export UBSAN_OPTIONS+=":exitcode=111:halt_on_error=1"
export TSAN_OPTIONS+=":exitcode=111"
export LSAN_OPTIONS+=":exitcode=111"
