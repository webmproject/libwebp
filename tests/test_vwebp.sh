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
# Simple build of vwebp and vwebp_sdl
#  We don't attempt to display anything

set -e

source "$(dirname "$0")/test_helpers.sh"

VWEBP="${WEBP_BINDIR}/vwebp"
VWEBP_SDL="${WEBP_BINDIR}/vwebp_sdl"
BAD_FILE="${TEST_TMPDIR}/bad.txt"

# Only x86-64 is built with gl/sdl support. With these disabled there is no
# parameter validation.
if [[ ! "$(file -L "${VWEBP}")" =~ x86-64 ]]; then
  exit 0
fi

# test some valid options
"${VWEBP}" -h

"${VWEBP_SDL}" -h

# test some erroneous calls
set +e
expect_failure "${VWEBP}"
expect_failure "${VWEBP}" /tmp/
expect_failure "${VWEBP_SDL}"
expect_failure "${VWEBP_SDL}" /tmp/

# test a bad file
cat << EOF > ${BAD_FILE}
RIFFbad VP8 file
EOF
expect_failure "${VWEBP}" ${BAD_FILE}
expect_failure "${VWEBP_SDL}" ${BAD_FILE}

exit 0
