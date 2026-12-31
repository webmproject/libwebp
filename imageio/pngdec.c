// Copyright 2012 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// PNG decode.

#include "./pngdec.h"

#include <limits.h>

#ifdef HAVE_CONFIG_H
#include "webp/config.h"
#endif

#include <stdio.h>

#ifdef WEBP_HAVE_PNG
#ifndef PNG_USER_MEM_SUPPORTED
#define PNG_USER_MEM_SUPPORTED  // for png_create_read_struct_2
#endif
#include <assert.h>
#include <png.h>
#include <setjmp.h>  // note: this must be included *after* png.h
#include <stdlib.h>
#include <string.h>

#include "./imageio_util.h"
#include "./metadata.h"
#include "webp/encode.h"
#include "webp/types.h"

#define LOCAL_PNG_VERSION ((PNG_LIBPNG_VER_MAJOR << 8) | PNG_LIBPNG_VER_MINOR)
#define LOCAL_PNG_PREREQ(maj, min) (LOCAL_PNG_VERSION >= (((maj) << 8) | (min)))

static void PNGAPI error_function(png_structp png, png_const_charp error) {
  if (error != NULL) fprintf(stderr, "libpng error: %s\n", error);
  longjmp(png_jmpbuf(png), 1);
}

#if LOCAL_PNG_PREREQ(1, 4)
typedef png_alloc_size_t LocalPngAllocSize;
#else
typedef png_size_t LocalPngAllocSize;
#endif

static png_voidp MallocFunc(png_structp png_ptr, LocalPngAllocSize size) {
  (void)png_ptr;
  if (size != (size_t)size) return NULL;
  if (!ImgIoUtilCheckSizeArgumentsOverflow(size, 1)) return NULL;
  return (png_voidp)malloc((size_t)size);
}

static void FreeFunc(png_structp png_ptr, png_voidp ptr) {
  (void)png_ptr;
  free(ptr);
}

static int HexDigitToInt(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Converts the NULL terminated 'hexstring' which contains 2-byte character
// representations of hex values to raw data.
// 'hexstring' may contain values consisting of [A-F][a-f][0-9] in pairs,
// e.g., 7af2..., separated by any number of newlines.
// 'expected_length' is the anticipated processed size.
// On success the raw buffer is returned with its length equivalent to
// 'expected_length'. NULL is returned if the processed length is less than
// 'expected_length' or any character aside from those above is encountered.
// The returned buffer must be freed by the caller.
static uint8_t* HexStringToBytes(const char* hexstring,
                                 size_t expected_length) {
  const char* src = hexstring;
  size_t actual_length = 0;
  uint8_t* raw_data;
  uint8_t* dst;

  if (hexstring == NULL || expected_length == 0 ||
      !ImgIoUtilCheckSizeArgumentsOverflow(expected_length, 1)) {
    return NULL;
  }
  raw_data = (uint8_t*)malloc(expected_length);
  if (raw_data == NULL) return NULL;

  for (dst = raw_data; actual_length < expected_length && *src != '\0'; ++src) {
    int hi, lo;
    if (*src == '\n') continue;
    hi = HexDigitToInt(*src++);
    if (hi < 0 || *src == '\0') break;
    lo = HexDigitToInt(*src);
    if (lo < 0) break;
    *dst++ = (uint8_t)((hi << 4) | lo);
    ++actual_length;
  }

  if (actual_length != expected_length) {
    free(raw_data);
    return NULL;
  }
  return raw_data;
}

static int ProcessRawProfile(const char* profile, size_t profile_len,
                             MetadataPayload* const payload) {
  const char* src = profile;
  const char* end;
  const char* profile_end;
  uint64_t parsed_length = 0;
  int has_digits = 0;
  size_t expected_length;
  size_t name_and_length_size, payload_size;

  if (profile == NULL || profile_len == 0 || payload == NULL) return 0;
  profile_end = profile + profile_len;

  // ImageMagick formats 'raw profiles' as
  // '\n<name>\n<length>(%8lu)\n<hex payload>\n'.
  if (*src != '\n') {
    fprintf(stderr, "Malformed raw profile, expected '\\n' got '\\x%.2X'\n",
            (unsigned char)*src);
    return 0;
  }
  ++src;
  // Skip the profile name, staying strictly within [profile, profile_end).
  while (src < profile_end && *src != '\0' && *src != '\n') {
    ++src;
  }
  if (src >= profile_end || *src != '\n') {
    fprintf(stderr, "Malformed raw profile, missing profile name newline\n");
    return 0;
  }
  ++src;

  // Extract the decimal length without reading past 'profile_end'.
  while (src < profile_end && (*src == ' ' || *src == '\t')) {
    ++src;
  }
  end = src;
  while (end < profile_end && *end >= '0' && *end <= '9') {
    has_digits = 1;
    if (parsed_length <= (uint64_t)INT_MAX) {
      parsed_length = parsed_length * 10 + (uint64_t)(*end - '0');
    }
    ++end;
  }
  if (end >= profile_end || *end != '\n') {
    fprintf(stderr, "Malformed raw profile, expected '\\n' got '\\x%.2X'\n",
            (end < profile_end) ? (unsigned char)*end : 0u);
    return 0;
  }
  ++end;
  if (!has_digits || parsed_length == 0 || parsed_length > (uint64_t)INT_MAX ||
      parsed_length > (uint64_t)(profile_len / 2)) {
    fprintf(stderr, "Malformed raw profile, invalid length\n");
    return 0;
  }
  expected_length = (size_t)parsed_length;

  // 'end' now points to the profile payload.
  name_and_length_size = (size_t)(end - profile);
  if (name_and_length_size > profile_len) {
    return 0;
  }
  payload_size = profile_len - name_and_length_size;
  if (expected_length > payload_size / 2) {
    fprintf(stderr,
            "Truncated raw profile, expected at least %zu hex chars, got %zu\n",
            expected_length * 2, payload_size);
    return 0;
  }
  // Verify 'expected_length' valid hex pairs exist strictly within
  // [end, profile_end) so HexStringToBytes() never reads past profile_end.
  {
    size_t valid_bytes = 0;
    const char* p = end;
    while (valid_bytes < expected_length && p < profile_end) {
      if (*p == '\n') {
        ++p;
        continue;
      }
      if (HexDigitToInt(*p) < 0 || p + 1 >= profile_end ||
          HexDigitToInt(p[1]) < 0) {
        return 0;
      }
      p += 2;
      ++valid_bytes;
    }
    if (valid_bytes < expected_length) {
      fprintf(stderr, "Truncated raw profile, expected %zu bytes, got %zu\n",
              expected_length, valid_bytes);
      return 0;
    }
  }
  payload->bytes = HexStringToBytes(end, expected_length);
  if (payload->bytes == NULL) return 0;
  payload->size = expected_length;
  return 1;
}

static const struct {
  const char* name;
  int (*process)(const char* profile, size_t profile_len,
                 MetadataPayload* const payload);
  size_t storage_offset;
} kPNGMetadataMap[] = {
    // https://exiftool.org/TagNames/PNG.html#TextualData
    // See also: ExifTool on CPAN.
    {"Raw profile type exif", ProcessRawProfile, METADATA_OFFSET(exif)},
    {"Raw profile type xmp", ProcessRawProfile, METADATA_OFFSET(xmp)},
    // Exiftool puts exif data in APP1 chunk, too.
    {"Raw profile type APP1", ProcessRawProfile, METADATA_OFFSET(exif)},
    // ImageMagick uses lowercase app1.
    {"Raw profile type app1", ProcessRawProfile, METADATA_OFFSET(exif)},
    // XMP Specification Part 3, Section 3 #PNG
    {"XML:com.adobe.xmp", MetadataCopy, METADATA_OFFSET(xmp)},
    {NULL, NULL, 0},
};

// Looks for metadata at both the beginning and end of the PNG file, giving
// preference to the head.
// Returns true on success. The caller must use MetadataFree() on 'metadata' in
// all cases.
static int ExtractMetadataFromPNG(png_structp png, png_infop const head_info,
                                  png_infop const end_info,
                                  Metadata* const metadata) {
  int p;

  for (p = 0; p < 2; ++p) {
    png_infop const info = (p == 0) ? head_info : end_info;
    png_textp text = NULL;
    const png_uint_32 num = png_get_text(png, info, &text, NULL);
    png_uint_32 i;

#ifdef PNG_eXIf_SUPPORTED
    // Look for an 'eXIf' tag. Preference is given to this tag as it's newer
    // than the TextualData tags.
    {
      png_bytep exif = NULL;
      png_uint_32 len = 0;

      if (png_get_eXIf_1(png, info, &len, &exif) == PNG_INFO_eXIf) {
        if (metadata->exif.bytes != NULL) {
          fprintf(stderr, "Ignoring additional eXIf\n");
        } else if (!MetadataCopy((const char*)exif, len, &metadata->exif)) {
          return 0;
        }
      }
    }
#endif  // PNG_eXIf_SUPPORTED

    // Look for EXIF / XMP metadata.
    for (i = 0; text != NULL && i < num; ++i, ++text) {
      int j;
      if (text->key == NULL) continue;
      for (j = 0; kPNGMetadataMap[j].name != NULL; ++j) {
        if (!strcmp(text->key, kPNGMetadataMap[j].name)) {
          MetadataPayload* const payload =
              (MetadataPayload*)((uint8_t*)metadata +
                                 kPNGMetadataMap[j].storage_offset);
          png_size_t text_length;
          switch (text->compression) {
#ifdef PNG_iTXt_SUPPORTED
            case PNG_ITXT_COMPRESSION_NONE:
            case PNG_ITXT_COMPRESSION_zTXt:
              text_length = text->itxt_length;
              break;
#endif
            case PNG_TEXT_COMPRESSION_NONE:
            case PNG_TEXT_COMPRESSION_zTXt:
            default:
              text_length = text->text_length;
              break;
          }
          if (payload->bytes != NULL) {
            fprintf(stderr, "Ignoring additional '%s'\n", text->key);
          } else if (!kPNGMetadataMap[j].process(text->text, text_length,
                                                 payload)) {
            fprintf(stderr, "Failed to process: '%s'\n", text->key);
            return 0;
          }
          break;
        }
      }
    }
#ifdef PNG_iCCP_SUPPORTED
    // Look for an ICC profile.
    {
      png_charp name = NULL;
      int comp_type = 0;
#if LOCAL_PNG_PREREQ(1, 5)
      png_bytep profile = NULL;
#else
      png_charp profile = NULL;
#endif
      png_uint_32 len = 0;

      if (png_get_iCCP(png, info, &name, &comp_type, &profile, &len) ==
          PNG_INFO_iCCP) {
        if (metadata->iccp.bytes != NULL) {
          fprintf(stderr, "Ignoring additional iCCP\n");
        } else if (!MetadataCopy((const char*)profile, len, &metadata->iccp)) {
          return 0;
        }
      }
    }
#endif  // PNG_iCCP_SUPPORTED
  }
  return 1;
}

typedef struct {
  const uint8_t* data;
  size_t data_size;
  png_size_t offset;
} PNGReadContext;

static void ReadFunc(png_structp png_ptr, png_bytep data, png_size_t length) {
  PNGReadContext* const ctx = (PNGReadContext*)png_get_io_ptr(png_ptr);
  if (ctx == NULL || ctx->offset > ctx->data_size ||
      ctx->data_size - ctx->offset < length ||
      (length > 0 && (data == NULL || ctx->data == NULL))) {
    png_error(png_ptr, "ReadFunc: invalid read length (overflow)!");
  }
  if (length > 0) {
    memcpy(data, ctx->data + ctx->offset, length);
    ctx->offset += length;
  }
}

static void PNGAPI error_function_silent(png_structp png,
                                         png_const_charp error) {
  (void)error;
  longjmp(png_jmpbuf(png), 1);
}

static void PNGAPI warning_function_silent(png_structp png,
                                           png_const_charp warning) {
  (void)png;
  (void)warning;
}

static int ReadPNGInternal(const uint8_t* const data, size_t data_size,
                           struct WebPPicture* const pic, int keep_alpha,
                           struct Metadata* const metadata,
                           int* const width_out, int* const height_out) {
  volatile png_structp png = NULL;
  volatile png_infop info = NULL;
  volatile png_infop end_info = NULL;
  PNGReadContext context = {NULL, 0, 0};
  int color_type, bit_depth, interlaced;
  int num_channels;
  int num_passes;
  int p;
  volatile int ok = 0;
  png_uint_32 width, height, y;
  int64_t stride;
  uint8_t* volatile rgb = NULL;

  if (data == NULL || data_size < 8 ||
      png_sig_cmp((png_bytep)data, 0, 8) != 0) {
    return 0;
  }
  if (pic == NULL && (width_out == NULL || height_out == NULL)) return 0;

  context.data = data;
  context.data_size = data_size;

  {
    png_error_ptr error_function_to_use, warning_function_to_use;
    if (pic == NULL) {
      error_function_to_use = error_function_silent;
      warning_function_to_use = warning_function_silent;
    } else {
      error_function_to_use = error_function;
      warning_function_to_use = NULL;
    }
    png = png_create_read_struct_2(PNG_LIBPNG_VER_STRING, NULL,
                                   error_function_to_use,
                                   warning_function_to_use, NULL, MallocFunc,
                                   FreeFunc);
  }

  if (png == NULL) goto End;

  if (setjmp(png_jmpbuf(png))) {
  Error:
    MetadataFree(metadata);
    goto End;
  }

#if LOCAL_PNG_PREREQ(1, 5) || \
    (LOCAL_PNG_PREREQ(1, 4) && PNG_LIBPNG_VER_RELEASE >= 1)
  // If it looks like the bitstream is going to need more memory than libpng's
  // internal limit (default: 8M), try to (reasonably) raise it.
  if (pic != NULL && data_size > png_get_chunk_malloc_max(png) &&
      data_size < (1u << 24)) {
    png_set_chunk_malloc_max(png, data_size);
  }
#endif

  info = png_create_info_struct(png);
  if (info == NULL) goto Error;
  if (pic != NULL) {
    end_info = png_create_info_struct(png);
    if (end_info == NULL) goto Error;
  }

  png_set_read_fn(png, &context, ReadFunc);
  png_read_info(png, info);
  if (!png_get_IHDR(png, info, &width, &height, &bit_depth, &color_type,
                    &interlaced, NULL, NULL)) {
    goto Error;
  }
  if (width == 0 || height == 0 || width > (png_uint_32)INT_MAX ||
      height > (png_uint_32)INT_MAX) {
    goto Error;
  }

  if (width_out != NULL) *width_out = (int)width;
  if (height_out != NULL) *height_out = (int)height;
  if (pic == NULL) {
    ok = 1;
    goto End;
  }

  png_set_strip_16(png);
  png_set_packing(png);
  if (color_type == PNG_COLOR_TYPE_PALETTE) {
    png_set_palette_to_rgb(png);
  }
  if (color_type == PNG_COLOR_TYPE_GRAY ||
      color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
    if (bit_depth < 8) {
      png_set_expand_gray_1_2_4_to_8(png);
    }
    png_set_gray_to_rgb(png);
  }
  if (png_get_valid(png, info, PNG_INFO_tRNS)) {
    png_set_tRNS_to_alpha(png);
  }

  // Apply gamma correction if needed.
  {
    double image_gamma = 1 / 2.2, screen_gamma = 2.2;
    int srgb_intent;
    if (png_get_sRGB(png, info, &srgb_intent) ||
        png_get_gAMA(png, info, &image_gamma)) {
      png_set_gamma(png, screen_gamma, image_gamma);
    }
  }

  if (!keep_alpha) {
    png_set_strip_alpha(png);
  }

  num_passes = png_set_interlace_handling(png);
  if (num_passes <= 0) goto Error;
  png_read_update_info(png, info);

  num_channels = png_get_channels(png, info);
  if (num_channels != 3 && num_channels != 4) {
    goto Error;
  }
  stride = (int64_t)num_channels * width * sizeof(*rgb);
  if (stride <= 0 || stride != (int)stride ||
      !ImgIoUtilCheckSizeArgumentsOverflow((uint64_t)stride, height)) {
    goto Error;
  }

  rgb = (uint8_t*)malloc((size_t)stride * height);
  if (rgb == NULL) goto Error;
  for (p = 0; p < num_passes; ++p) {
    for (y = 0; y < height; ++y) {
      png_bytep row = rgb + (size_t)y * (size_t)stride;
      png_read_rows(png, &row, NULL, 1);
    }
  }
  png_read_end(png, end_info);

  if (metadata != NULL &&
      !ExtractMetadataFromPNG(png, info, end_info, metadata)) {
    fprintf(stderr, "Error extracting PNG metadata!\n");
    goto Error;
  }

  pic->width = (int)width;
  pic->height = (int)height;
  ok = (num_channels == 4) ? WebPPictureImportRGBA(pic, rgb, (int)stride)
                           : WebPPictureImportRGB(pic, rgb, (int)stride);

  if (!ok) {
    goto Error;
  }

End:
  if (png != NULL) {
    png_destroy_read_struct((png_structpp)&png, (png_infopp)&info,
                            (png_infopp)&end_info);
  }
  free(rgb);
  return ok;
}

int ReadPNG(const uint8_t* const data, size_t data_size,
            struct WebPPicture* const pic, int keep_alpha,
            struct Metadata* const metadata) {
  if (pic == NULL) return 0;
  return ReadPNGInternal(data, data_size, pic, keep_alpha, metadata, NULL,
                         NULL);
}

int ReadPngDimensions(const uint8_t* const data, size_t data_size,
                      int* const width, int* const height) {
  return ReadPNGInternal(data, data_size, NULL, 0, NULL, width, height);
}
#else   // !WEBP_HAVE_PNG
int ReadPNG(const uint8_t* const data, size_t data_size,
            struct WebPPicture* const pic, int keep_alpha,
            struct Metadata* const metadata) {
  (void)data;
  (void)data_size;
  (void)pic;
  (void)keep_alpha;
  (void)metadata;
  fprintf(stderr,
          "PNG support not compiled. Please install the libpng "
          "development package before building.\n");
  return 0;
}

int ReadPngDimensions(const uint8_t* const data, size_t data_size,
                      int* const width, int* const height) {
  (void)data;
  (void)data_size;
  (void)width;
  (void)height;
  return 0;
}
#endif  // WEBP_HAVE_PNG

// -----------------------------------------------------------------------------
