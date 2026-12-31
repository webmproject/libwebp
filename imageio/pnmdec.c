// Copyright 2017 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// (limited) PNM decoder

#include "./pnmdec.h"

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "./imageio_util.h"
#include "webp/encode.h"
#include "webp/types.h"

#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif

typedef enum {
  WIDTH_FLAG = 1 << 0,
  HEIGHT_FLAG = 1 << 1,
  DEPTH_FLAG = 1 << 2,
  MAXVAL_FLAG = 1 << 3,
  TUPLE_FLAG = 1 << 4,
  ALL_NEEDED_FLAGS = WIDTH_FLAG | HEIGHT_FLAG | DEPTH_FLAG | MAXVAL_FLAG
} PNMFlags;

typedef struct {
  const uint8_t* data;
  size_t data_size;
  int width, height;
  int bytes_per_px;
  int depth;  // 1 (grayscale), 2 (grayscale + alpha), 3 (rgb), 4 (rgba)
  int max_value;
  int type;  // 5, 6 or 7
  int seen_flags;
} PNMInfo;

// -----------------------------------------------------------------------------
// PNM decoding

#define MAX_LINE_SIZE 1024
static const size_t kMinPNMHeaderSize = 3;

static size_t ReadLine(const uint8_t* const data, size_t off, size_t data_size,
                       char out[MAX_LINE_SIZE + 1], size_t* const out_size) {
  size_t i = 0;
  if (data == NULL || out_size == NULL) return 0;
  *out_size = 0;
redo:
  for (i = 0; i < MAX_LINE_SIZE && off < data_size; ++i) {
    out[i] = (char)data[off++];
    if (out[i] == '\n') break;
  }
  if (i > 0 && out[0] == '#') {
    while (off < data_size && data[off - 1] != '\n') ++off;
    if (off < data_size) goto redo;  // skip comment
    return 0;
  }
  if (i == 0) {
    if (off < data_size) goto redo;  // empty line
    return 0;
  }
  if (i == MAX_LINE_SIZE && data[off - 1] != '\n') {
    return 0;  // overlong non-comment header line
  }
  out[i] = 0;  // safety sentinel
  *out_size = i;
  return off;
}

// Parses a base-10 integer in [1, INT_MAX] without signed-overflow UB.
static int ParsePositiveInt(const char* str, int skip_leading_ws,
                            const char** const end_out, int* const val) {
  const char* p = str;
  char* end = NULL;
  unsigned long v;

  if (p == NULL || val == NULL) return 0;
  if (skip_leading_ws) {
    while (*p == ' ' || *p == '\t') ++p;
  }
  if (!isdigit((unsigned char)*p)) return 0;

  errno = 0;
  v = strtoul(p, &end, 10);
  if (end == p || errno == ERANGE || v == 0 || v > (unsigned long)INT_MAX) {
    return 0;
  }
  if (*end != '\0' && !isspace((unsigned char)*end) && *end != '#') {
    return 0;
  }
  *val = (int)v;
  if (end_out != NULL) *end_out = end;
  return 1;
}

static const char* MatchPAMKeyword(const char* line, const char* keyword) {
  const size_t len = strlen(keyword);
  if (strncmp(line, keyword, len) != 0) return NULL;
  if (!isspace((unsigned char)line[len])) return NULL;
  return line + len + 1;
}

static size_t FlagError(const char flag[]) {
  fprintf(stderr, "PAM header error: flags '%s' already seen.\n", flag);
  return 0;
}

// inspired from http://netpbm.sourceforge.net/doc/pam.html
static size_t ReadPAMFields(PNMInfo* const info, size_t off) {
  char out[MAX_LINE_SIZE + 1];
  size_t out_size;
  int tmp;
  int expected_depth = -1;
  assert(info != NULL);
  while (1) {
    const char* value;
    off = ReadLine(info->data, off, info->data_size, out, &out_size);
    if (off == 0) return 0;
    if ((value = MatchPAMKeyword(out, "WIDTH")) != NULL) {
      if (!ParsePositiveInt(value, 1, NULL, &tmp)) return 0;
      if (info->seen_flags & WIDTH_FLAG) return FlagError("WIDTH");
      info->seen_flags |= WIDTH_FLAG;
      info->width = tmp;
    } else if ((value = MatchPAMKeyword(out, "HEIGHT")) != NULL) {
      if (!ParsePositiveInt(value, 1, NULL, &tmp)) return 0;
      if (info->seen_flags & HEIGHT_FLAG) return FlagError("HEIGHT");
      info->seen_flags |= HEIGHT_FLAG;
      info->height = tmp;
    } else if ((value = MatchPAMKeyword(out, "DEPTH")) != NULL) {
      if (!ParsePositiveInt(value, 1, NULL, &tmp)) return 0;
      if (info->seen_flags & DEPTH_FLAG) return FlagError("DEPTH");
      info->seen_flags |= DEPTH_FLAG;
      info->depth = tmp;
    } else if ((value = MatchPAMKeyword(out, "MAXVAL")) != NULL) {
      if (!ParsePositiveInt(value, 1, NULL, &tmp)) return 0;
      if (info->seen_flags & MAXVAL_FLAG) return FlagError("MAXVAL");
      info->seen_flags |= MAXVAL_FLAG;
      info->max_value = tmp;
    } else if (!strcmp(out, "TUPLTYPE RGB_ALPHA")) {
      expected_depth = 4;
      info->seen_flags |= TUPLE_FLAG;
    } else if (!strcmp(out, "TUPLTYPE RGB")) {
      expected_depth = 3;
      info->seen_flags |= TUPLE_FLAG;
    } else if (!strcmp(out, "TUPLTYPE GRAYSCALE_ALPHA")) {
      expected_depth = 2;
      info->seen_flags |= TUPLE_FLAG;
    } else if (!strcmp(out, "TUPLTYPE GRAYSCALE")) {
      expected_depth = 1;
      info->seen_flags |= TUPLE_FLAG;
    } else if (!strcmp(out, "ENDHDR")) {
      break;
    } else {
      static const char kEllipsis[] = " ...";
      const size_t kLen = sizeof(kEllipsis);  // includes trailing '\0'
      size_t i, len;
      if (out_size > 20) memcpy(out + 20 - kLen, kEllipsis, kLen);
      len = strlen(out);
      for (i = 0; i < len; ++i) {
        // isprint() requires an unsigned char value or EOF.
        if (!isprint((unsigned char)out[i])) out[i] = ' ';
      }
      fprintf(stderr, "PAM header error: unrecognized entry [%s]\n", out);
      return 0;
    }
  }
  if ((info->seen_flags & ALL_NEEDED_FLAGS) != ALL_NEEDED_FLAGS) {
    fprintf(stderr, "PAM header error: missing tags%s%s%s%s\n",
            (info->seen_flags & WIDTH_FLAG) ? "" : " WIDTH",
            (info->seen_flags & HEIGHT_FLAG) ? "" : " HEIGHT",
            (info->seen_flags & DEPTH_FLAG) ? "" : " DEPTH",
            (info->seen_flags & MAXVAL_FLAG) ? "" : " MAXVAL");
    return 0;
  }
  if (expected_depth != -1 && info->depth != expected_depth) {
    fprintf(stderr, "PAM header error: expected DEPTH %d but got DEPTH %d\n",
            expected_depth, info->depth);
    return 0;
  }
  return off;
}

static size_t ReadHeader(PNMInfo* const info) {
  size_t off = 0;
  char out[MAX_LINE_SIZE + 1];
  size_t out_size;
  if (info == NULL) return 0;
  if (info->data == NULL || info->data_size < kMinPNMHeaderSize) return 0;

  info->width = info->height = 0;
  info->type = -1;
  info->seen_flags = 0;
  info->bytes_per_px = 0;
  info->depth = 0;
  info->max_value = 0;

  off = ReadLine(info->data, off, info->data_size, out, &out_size);
  if (off == 0 || out[0] != 'P' ||
      !ParsePositiveInt(out + 1, 0, NULL, &info->type)) {
    return 0;
  }
  if (info->type == 7) {
    off = ReadPAMFields(info, off);
  } else {
    const char* next = NULL;
    off = ReadLine(info->data, off, info->data_size, out, &out_size);
    if (off == 0 || !ParsePositiveInt(out, 1, &next, &info->width) ||
        !isspace((unsigned char)*next) ||
        !ParsePositiveInt(next, 1, NULL, &info->height)) {
      return 0;
    }
    off = ReadLine(info->data, off, info->data_size, out, &out_size);
    if (off == 0 || !ParsePositiveInt(out, 1, NULL, &info->max_value)) {
      return 0;
    }

    // finish initializing missing fields
    info->depth = (info->type == 5) ? 1 : 3;
  }
  // perform some basic numerical validation
  if (info->width <= 0 || info->height <= 0 || info->type <= 0 ||
      info->type >= 9 || info->depth <= 0 || info->depth > 4 ||
      info->max_value <= 0 || info->max_value >= 65536) {
    return 0;
  }
  info->bytes_per_px = info->depth * (info->max_value > 255 ? 2 : 1);
  return off;
}

int ReadPNM(const uint8_t* const data, size_t data_size, WebPPicture* const pic,
            int keep_alpha, struct Metadata* const metadata) {
  int ok = 0;
  int i, j;
  uint64_t stride, pixel_bytes, sample_size, depth;
  uint8_t* rgb = NULL;
  size_t offset, row_bytes;
  PNMInfo info;

  if (data == NULL || pic == NULL) return 0;

  info.data = data;
  info.data_size = data_size;
  offset = ReadHeader(&info);
  if (offset == 0) {
    fprintf(stderr, "Error parsing PNM header.\n");
    goto End;
  }

  if (info.type < 5 || info.type > 7) {
    fprintf(stderr, "Unsupported P%d PNM format.\n", info.type);
    goto End;
  }

  // Some basic validations.
  if (info.width > WEBP_MAX_DIMENSION || info.height > WEBP_MAX_DIMENSION) {
    fprintf(stderr, "Invalid %dx%d dimension for PNM\n", info.width,
            info.height);
    goto End;
  }

  pixel_bytes = (uint64_t)info.width * info.height * info.bytes_per_px;
  if (offset > data_size || (uint64_t)(data_size - offset) < pixel_bytes) {
    fprintf(stderr, "Truncated PNM file (P%d).\n", info.type);
    goto End;
  }
  sample_size = (info.max_value > 255) ? 2 : 1;
  // final depth
  depth = (info.depth == 1 || info.depth == 3 || !keep_alpha) ? 3 : 4;
  stride = depth * (uint64_t)info.width;
  if (stride == 0 || stride > (uint64_t)INT_MAX || stride != (size_t)stride ||
      !ImgIoUtilCheckSizeArgumentsOverflow(stride, info.height)) {
    goto End;
  }

  rgb = (uint8_t*)malloc((size_t)stride * info.height);
  if (rgb == NULL) goto End;

  // Convert input.
  // We only optimize for the sample_size=1, max_value=255, depth=1 case.
  row_bytes = (size_t)info.bytes_per_px * (size_t)info.width;
  for (j = 0; j < info.height; ++j) {
    const uint8_t* const in = data + offset;
    uint8_t* const tmp_rgb = rgb + (size_t)j * (size_t)stride;
    if (row_bytes > data_size - offset) goto End;
    offset += row_bytes;
    if (info.max_value == 255 && info.depth >= 3) {
      // RGB or RGBA
      if (info.depth == 3 || keep_alpha) {
        memcpy(tmp_rgb, in, (size_t)info.depth * (size_t)info.width);
      } else {
        assert(info.depth == 4 && !keep_alpha);
        for (i = 0; i < info.width; ++i) {
          tmp_rgb[3 * (size_t)i + 0] = in[4 * (size_t)i + 0];
          tmp_rgb[3 * (size_t)i + 1] = in[4 * (size_t)i + 1];
          tmp_rgb[3 * (size_t)i + 2] = in[4 * (size_t)i + 2];
        }
      }
    } else {
      // Unoptimized case, we need to handle non-trivial operations:
      //   * convert 16b to 8b (if max_value > 255)
      //   * rescale to [0..255] range (if max_value != 255)
      //   * drop the alpha channel (if keep_alpha is false)
      const uint32_t round = (uint32_t)info.max_value / 2u;
      const size_t num_samples = (size_t)info.width * (size_t)info.depth;
      size_t s;
      size_t k = 0;
      for (s = 0; s < num_samples; ++s) {
        uint32_t v =
            (sample_size == 2) ? 256u * in[2 * s + 0] + in[2 * s + 1] : in[s];
        if (info.max_value != 255) {
          v = (v * 255u + round) / (uint32_t)info.max_value;
        }
        if (v > 255u) v = 255u;
        if (info.depth > 2) {
          if (!keep_alpha && info.depth == 4 && (s % 4) == 3) {
            // skip alpha
          } else {
            tmp_rgb[k] = (uint8_t)v;
            k += 1;
          }
        } else if (info.depth == 1 || (s % 2) == 0) {
          tmp_rgb[k + 0] = tmp_rgb[k + 1] = tmp_rgb[k + 2] = (uint8_t)v;
          k += 3;
        } else if (keep_alpha && info.depth == 2) {
          tmp_rgb[k] = (uint8_t)v;
          k += 1;
        } else {
          // skip alpha
        }
      }
    }
  }

  // WebP conversion.
  pic->width = info.width;
  pic->height = info.height;
  ok = (depth == 4) ? WebPPictureImportRGBA(pic, rgb, (int)stride)
                    : WebPPictureImportRGB(pic, rgb, (int)stride);
  if (!ok) goto End;

  ok = 1;
End:
  free((void*)rgb);

  (void)metadata;
  (void)keep_alpha;
  return ok;
}

int ReadPnmDimensions(const uint8_t* const data, size_t data_size,
                      int* const width, int* const height) {
  PNMInfo info;
  if (data == NULL || data_size == 0 || width == NULL || height == NULL) {
    return 0;
  }
  info.data = data;
  info.data_size = data_size;
  if (ReadHeader(&info) == 0 || info.type < 5 || info.type > 7) {
    return 0;
  }
  *width = info.width;
  *height = info.height;
  return 1;
}

// -----------------------------------------------------------------------------
