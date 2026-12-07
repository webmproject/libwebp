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
# Test files with Unicode names.

set -e

source "$(dirname "$0")/test_helpers.sh" || exit 1

skip_if_disabled WEBP_HAVE_PNG

set -x

IMAGES="${TEST_DATA_DIR}"

cp "${IMAGES}/circle-trns-before-plte.png" "${TEST_TMPDIR}/colors.png"
cp "${IMAGES}/circle-trns-before-plte.png" "${TEST_TMPDIR}/廻.png"
cp "${IMAGES}/circle-trns-after-plte.png" "${TEST_TMPDIR}/-ᑹ.png"
cp "${IMAGES}/square3loop.GIF" "${TEST_TMPDIR}/interlaced.gif"
cp "${IMAGES}/square3loop.GIF" "${TEST_TMPDIR}/ᩒ.gif"
cp "${IMAGES}/square3loop.GIF" "${TEST_TMPDIR}/-ᨋ.gif"

cd "${TEST_TMPDIR}"

"${ENC}" 廻.png -q 70 -m 4 -lossless -o colors.webp
"${ENC}" colors.png -q 70 -m 4 -lossless -o 廻_to_ଯ.webp
"${ENC}" -o -colors.webp -- -ᑹ.png
"${ENC}" -o -ᑹ_to_ᜰ.webp -- colors.png

"${DEC}" 廻_to_ଯ.webp -o colors_dec.png
"${DEC}" colors.webp -o ଯ_to_Ϡ.png
"${DEC}" -o -colors.png -- -ᑹ_to_ᜰ.webp
"${DEC}" -o -ᜰ_to_ᝤ.png -- -colors.webp

"${WEBP_BINDIR}/webpinfo" -ᑹ_to_ᜰ.webp

"${MUX}" -info 廻_to_ଯ.webp
echo "-info 廻_to_ଯ.webp" > webpmux_arguments_ଯ.txt
"${MUX}" webpmux_arguments_ଯ.txt

"${WEBP_BINDIR}/gif2webp" ᩒ.gif -o interlaced.webp
"${WEBP_BINDIR}/gif2webp" interlaced.gif -o ᩒ.webp
"${WEBP_BINDIR}/gif2webp" -o -ᨋ.webp -- interlaced.gif
"${WEBP_BINDIR}/gif2webp" -o -interlaced.webp -- -ᨋ.gif

"${WEBP_BINDIR}/anim_diff" ᩒ.gif interlaced.webp
"${WEBP_BINDIR}/anim_diff" ᩒ.gif ᩒ.webp
"${WEBP_BINDIR}/anim_diff" -ᨋ.gif -interlaced.webp -dump_frames .
"${WEBP_BINDIR}/anim_dump" -pam -folder . -prefix 廻_ ᩒ.webp

"${WEBP_BINDIR}/img2webp" -loop 2 廻.png ଯ_to_Ϡ.png -d 80 廻.png \
  -o 廻ଯ_to_Ϡ廻.webp
echo "-loop 2 廻.png -lossy ଯ_to_Ϡ.png -d 80 廻.png -o 廻ଯ_to_Ϡ廻.webp" \
  > img2webp_arguments_ଯ.txt
"${WEBP_BINDIR}/img2webp" img2webp_arguments_ଯ.txt

"${GET_DISTO}" 廻.png colors.webp
"${GET_DISTO}" colors.png 廻_to_ଯ.webp

"${WEBP_BINDIR}/webp_quality" -ᑹ_to_ᜰ.webp
