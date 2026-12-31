// Copyright 2012 Google Inc. All Rights Reserved.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// main entry for the decoder
//
// Authors: Vikas Arora (vikaas.arora@gmail.com)
//          Jyrki Alakuijala (jyrki@google.com)

#include <assert.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "src/dec/alphai_dec.h"
#include "src/dec/common_dec.h"
#include "src/dec/vp8_dec.h"
#include "src/dec/vp8li_dec.h"
#include "src/dec/webpi_dec.h"
#include "src/dsp/dsp.h"
#include "src/dsp/lossless.h"
#include "src/dsp/lossless_common.h"
#include "src/dsp/yuv.h"
#include "src/utils/bit_reader_utils.h"
#include "src/utils/color_cache_utils.h"
#include "src/utils/huffman_utils.h"
#include "src/utils/rescaler_utils.h"
#include "src/utils/utils.h"
#include "src/webp/decode.h"
#include "src/webp/format_constants.h"
#include "src/webp/types.h"

WEBP_ASSUME_UNSAFE_INDEXABLE_ABI

static const int kCodeLengthLiterals = 16;
static const int kCodeLengthRepeatCode = 16;
static const uint8_t kCodeLengthExtraBits[3] = {2, 3, 7};
static const uint8_t kCodeLengthRepeatOffsets[3] = {3, 3, 11};

// -----------------------------------------------------------------------------
//  Five Huffman codes are used at each meta code:
//  1. green + length prefix codes + color cache codes,
//  2. alpha,
//  3. red,
//  4. blue, and,
//  5. distance prefix codes.
typedef enum { GREEN = 0, RED = 1, BLUE = 2, ALPHA = 3, DIST = 4 } HuffIndex;

static const uint16_t kAlphabetSize[HUFFMAN_CODES_PER_META_CODE] = {
    NUM_LITERAL_CODES + NUM_LENGTH_CODES, NUM_LITERAL_CODES, NUM_LITERAL_CODES,
    NUM_LITERAL_CODES, NUM_DISTANCE_CODES};

static const uint8_t kLiteralMap[HUFFMAN_CODES_PER_META_CODE] = {0, 1, 1, 1, 0};

#define NUM_CODE_LENGTH_CODES 19
static const uint8_t kCodeLengthCodeOrder[NUM_CODE_LENGTH_CODES] = {
    17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

#define CODE_TO_PLANE_CODES 120
static const uint8_t kCodeToPlane[CODE_TO_PLANE_CODES] = {
    0x18, 0x07, 0x17, 0x19, 0x28, 0x06, 0x27, 0x29, 0x16, 0x1a, 0x26, 0x2a,
    0x38, 0x05, 0x37, 0x39, 0x15, 0x1b, 0x36, 0x3a, 0x25, 0x2b, 0x48, 0x04,
    0x47, 0x49, 0x14, 0x1c, 0x35, 0x3b, 0x46, 0x4a, 0x24, 0x2c, 0x58, 0x45,
    0x4b, 0x34, 0x3c, 0x03, 0x57, 0x59, 0x13, 0x1d, 0x56, 0x5a, 0x23, 0x2d,
    0x44, 0x4c, 0x55, 0x5b, 0x33, 0x3d, 0x68, 0x02, 0x67, 0x69, 0x12, 0x1e,
    0x66, 0x6a, 0x22, 0x2e, 0x54, 0x5c, 0x43, 0x4d, 0x65, 0x6b, 0x32, 0x3e,
    0x78, 0x01, 0x77, 0x79, 0x53, 0x5d, 0x11, 0x1f, 0x64, 0x6c, 0x42, 0x4e,
    0x76, 0x7a, 0x21, 0x2f, 0x75, 0x7b, 0x31, 0x3f, 0x63, 0x6d, 0x52, 0x5e,
    0x00, 0x74, 0x7c, 0x41, 0x4f, 0x10, 0x20, 0x62, 0x6e, 0x30, 0x73, 0x7d,
    0x51, 0x5f, 0x40, 0x72, 0x7e, 0x61, 0x6f, 0x50, 0x71, 0x7f, 0x60, 0x70};

// Memory needed for lookup tables of one Huffman tree group. Red, blue, alpha
// and distance alphabets are constant (256 for red, blue and alpha, 40 for
// distance) and lookup table sizes for them in worst case are 630 and 410
// respectively. Size of green alphabet depends on color cache size and is equal
// to 256 (green component values) + 24 (length prefix values)
// + color_cache_size (between 0 and 2048).
// All values computed for 8-bit first level lookup with Mark Adler's tool:
// https://github.com/madler/zlib/blob/v1.2.5/examples/enough.c
#define FIXED_TABLE_SIZE (630 * 3 + 410)
static const uint16_t kTableSize[12] = {
    FIXED_TABLE_SIZE + 654,  FIXED_TABLE_SIZE + 656,  FIXED_TABLE_SIZE + 658,
    FIXED_TABLE_SIZE + 662,  FIXED_TABLE_SIZE + 670,  FIXED_TABLE_SIZE + 686,
    FIXED_TABLE_SIZE + 718,  FIXED_TABLE_SIZE + 782,  FIXED_TABLE_SIZE + 912,
    FIXED_TABLE_SIZE + 1168, FIXED_TABLE_SIZE + 1680, FIXED_TABLE_SIZE + 2704};

static int VP8LSetError(VP8LDecoder* const dec, VP8StatusCode error) {
  // The oldest error reported takes precedence over the new one.
  if (dec->status == VP8_STATUS_OK || dec->status == VP8_STATUS_SUSPENDED) {
    dec->status = error;
  }
  return 0;
}

WEBP_NODISCARD static int DecodeImageStream(int xsize, int ysize, int is_level0,
                                            VP8LDecoder* const dec,
                                            uint32_t** const decoded_data);

//------------------------------------------------------------------------------

int VP8LCheckSignature(const uint8_t* const WEBP_COUNTED_BY(size) data,
                       size_t size) {
  return (size >= VP8L_FRAME_HEADER_SIZE && data[0] == VP8L_MAGIC_BYTE &&
          (data[4] >> 5) == 0);  // version
}

WEBP_NODISCARD static int ReadImageInfo(VP8LBitReader* const br,
                                        int* const width, int* const height,
                                        int* const has_alpha) {
  if (VP8LReadBits(br, 8) != VP8L_MAGIC_BYTE) return 0;
  *width = VP8LReadBits(br, VP8L_IMAGE_SIZE_BITS) + 1;
  *height = VP8LReadBits(br, VP8L_IMAGE_SIZE_BITS) + 1;
  *has_alpha = VP8LReadBits(br, 1);
  if (VP8LReadBits(br, VP8L_VERSION_BITS) != 0) return 0;
  return !br->eos;
}

int VP8LGetInfo(const uint8_t* WEBP_COUNTED_BY(data_size) data,
                size_t data_size, int* const width, int* const height,
                int* const has_alpha) {
  if (data == NULL || data_size < VP8L_FRAME_HEADER_SIZE) {
    return 0;  // not enough data
  } else if (!VP8LCheckSignature(data, data_size)) {
    return 0;  // bad signature
  } else {
    int w, h, a;
    VP8LBitReader br;
    VP8LInitBitReader(&br, data, data_size);
    if (!ReadImageInfo(&br, &w, &h, &a)) {
      return 0;
    }
    if (width != NULL) *width = w;
    if (height != NULL) *height = h;
    if (has_alpha != NULL) *has_alpha = a;
    return 1;
  }
}

//------------------------------------------------------------------------------

#if defined(__GNUC__) || defined(__clang__)
#define WEBP_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define WEBP_NOINLINE __declspec(noinline)
#else
#define WEBP_NOINLINE
#endif

static WEBP_NOINLINE int GetCopyDistanceExtra(
    int distance_symbol, VP8LBitReader* WEBP_RESTRICT const br) {
  const int extra_bits = (distance_symbol - 2) >> 1;
  int offset, bits;
  if (br->eos || extra_bits > VP8L_MAX_NUM_BIT_READ) {
    br->eos = 1;
    br->bit_pos = 0;
    return 1;
  }
  VP8LFillBitWindow(br);
  offset = (2 + (distance_symbol & 1)) << extra_bits;
  bits = VP8LPrefetchBits(br) & ((1 << extra_bits) - 1);
  VP8LSetBitPos(br, br->bit_pos + extra_bits);
  return offset + bits + 1;
}

#undef WEBP_NOINLINE

static WEBP_ALWAYS_INLINE int GetCopyDistance(
    int distance_symbol, VP8LBitReader* WEBP_RESTRICT const br) {
  if (distance_symbol < 4) {
    return distance_symbol + 1;
  }
  return GetCopyDistanceExtra(distance_symbol, br);
}

static WEBP_ALWAYS_INLINE int GetCopyLength(
    int length_symbol, VP8LBitReader* WEBP_RESTRICT const br) {
  // Length and distance prefixes are encoded the same way.
  return GetCopyDistance(length_symbol, br);
}

static WEBP_INLINE int PlaneCodeToDistance(int xsize, int plane_code) {
  if (plane_code > CODE_TO_PLANE_CODES) {
    return plane_code - CODE_TO_PLANE_CODES;
  } else {
    const int dist_code = kCodeToPlane[plane_code - 1];
    const int yoffset = dist_code >> 4;
    const int xoffset = 8 - (dist_code & 0xf);
    const int dist = yoffset * xsize + xoffset;
    return (dist >= 1) ? dist : 1;  // dist<1 can happen if xsize is very small
  }
}

//------------------------------------------------------------------------------
// Decodes the next Huffman code from bit-stream.
// Decodes the next Huffman code from bit-stream using local scalar 'val' and
// '*bit_pos' so the compiler keeps them in CPU registers across *src++ stores.
static WEBP_ALWAYS_INLINE int ReadSymbolFast(const HuffmanCode* table,
                                             uint32_t mask, vp8l_val_t val,
                                             int* const bit_pos) {
  int nbits;
  int sym;
  const uint32_t prefetched = VP8LPrefetchBitsFast(val, *bit_pos);
  table += prefetched & mask;
  nbits = table->bits;
  sym = table->value;
  if (nbits > HUFFMAN_TABLE_BITS) {
    assert(mask == HUFFMAN_TABLE_MASK);
    *bit_pos += HUFFMAN_TABLE_BITS;
    table += sym + ((prefetched >> HUFFMAN_TABLE_BITS) &
                    ((1 << (nbits - HUFFMAN_TABLE_BITS)) - 1));
    nbits = table->bits;
    sym = table->value;
  }
  *bit_pos += nbits;
  return sym;
}

// VP8LFillBitWindow(br) needs to be called at minimum every second call
// to ReadSymbol, in order to pre-fetch enough bits.
static WEBP_ALWAYS_INLINE int ReadSymbol(
    const HuffmanCode* table, uint32_t mask,
    VP8LBitReader* WEBP_RESTRICT const br) {
  return ReadSymbolFast(table, mask, br->val, &br->bit_pos);
}

// Reads packed symbols depending on GREEN channel for as long as literals are
// encountered in the current block, advancing *src_ptr past all decoded
// literals. Returns the next non-literal symbol (>= NUM_LITERAL_CODES) if one
// was read before reaching block_end, or 0 if block_end or end-of-stream was
// reached.
#define BITS_SPECIAL_MARKER 0x100  // something large enough (and a bit-mask)
static WEBP_ALWAYS_INLINE int ReadPackedSymbols(
    const HTreeGroup* WEBP_RESTRICT const group,
    const uint32_t* const block_end, VP8LBitReader* WEBP_RESTRICT const br,
    uint32_t** const src_ptr) {
  uint32_t* WEBP_RESTRICT src = *src_ptr;
  const HuffmanCode32* WEBP_RESTRICT const packed_table = group->packed_table;
  vp8l_val_t val = br->val;
  int bit_pos = br->bit_pos;
  int next_code = 0;
  assert(packed_table != NULL);
  for (;;) {
    const uint32_t index =
        VP8LPrefetchBitsFast(val, bit_pos) & (HUFFMAN_PACKED_TABLE_SIZE - 1);
    const HuffmanCode32 code = packed_table[index];
    if (code.bits >= BITS_SPECIAL_MARKER) {
      bit_pos += code.bits - BITS_SPECIAL_MARKER;
      assert(code.value >= NUM_LITERAL_CODES);
      next_code = code.value;
      break;
    }
    bit_pos += code.bits;
    if (VP8LIsEndOfStreamFast(br, bit_pos)) break;
    *src++ = code.value;
    if (src >= block_end) break;
    VP8LFillBitWindowFast(br, &val, &bit_pos);
  }
  br->val = val;
  br->bit_pos = bit_pos;
  *src_ptr = src;
  return next_code;
}

static int AccumulateHCode(HuffmanCode hcode, int shift,
                           HuffmanCode32* const huff) {
  huff->bits += hcode.bits;
  huff->value |= (uint32_t)hcode.value << shift;
  assert(huff->bits <= HUFFMAN_TABLE_BITS);
  return hcode.bits;
}

static int BuildPackedTable(HTreeGroup* const htree_group,
                            HuffmanTables* const huffman_tables) {
  uint32_t code;
  HuffmanTablesSegment* segment;
  HuffmanCode32* WEBP_BIDI_INDEXABLE packed_table;
  const int total_size = HUFFMAN_PACKED_TABLE_SIZE *
                         sizeof(*htree_group->packed_table) /
                         sizeof(*huffman_tables->curr_segment->curr_table);
  if (!VP8LHuffmanTablesEnsureCapacity(total_size, huffman_tables)) {
    return 0;
  }
  // This is 'curr_table', derived from 'start' to get the bounds of the
  // segment.
  segment = huffman_tables->curr_segment;
  packed_table =
      (HuffmanCode32*)(segment->start + (segment->curr_table - segment->start));
  htree_group->packed_table = packed_table;
  segment->curr_table += total_size;
  for (code = 0; code < HUFFMAN_PACKED_TABLE_SIZE; ++code) {
    uint32_t bits = code;
    HuffmanCode32* WEBP_BIDI_INDEXABLE const huff = &packed_table[bits];
    HuffmanCode hcode =
        htree_group->htrees[GREEN][bits & htree_group->htree_masks[GREEN]];
    if (hcode.value >= NUM_LITERAL_CODES) {
      huff->bits = hcode.bits + BITS_SPECIAL_MARKER;
      huff->value = hcode.value;
    } else {
      huff->bits = 0;
      huff->value = 0;
      bits >>= AccumulateHCode(hcode, 8, huff);
      bits >>= AccumulateHCode(
          htree_group->htrees[RED][bits & htree_group->htree_masks[RED]], 16,
          huff);
      bits >>= AccumulateHCode(
          htree_group->htrees[BLUE][bits & htree_group->htree_masks[BLUE]], 0,
          huff);
      bits >>= AccumulateHCode(
          htree_group->htrees[ALPHA][bits & htree_group->htree_masks[ALPHA]],
          24, huff);
      (void)bits;
    }
  }
  return 1;
}

WEBP_NODISCARD static int ReadHuffmanCodeLengths(
    VP8LDecoder* const dec,
    const int* const WEBP_COUNTED_BY(NUM_CODE_LENGTH_CODES)
        code_length_code_lengths,
    int num_symbols, int* const WEBP_COUNTED_BY(num_symbols) code_lengths) {
  int ok = 0;
  VP8StatusCode status = VP8_STATUS_BITSTREAM_ERROR;
  VP8LBitReader* const br = &dec->br;
  int size;
  int symbol;
  int max_symbol;
  int prev_code_len = DEFAULT_CODE_LENGTH;
  HuffmanTables tables;

  if (!VP8LHuffmanTablesAllocate(1 << LENGTHS_TABLE_BITS, &tables)) {
    status = VP8_STATUS_OUT_OF_MEMORY;
    goto End;
  }
  size = VP8LBuildHuffmanTable(&tables, LENGTHS_TABLE_BITS,
                               code_length_code_lengths, NUM_CODE_LENGTH_CODES);
  if (size < 0) status = VP8_STATUS_OUT_OF_MEMORY;
  if (size <= 0) goto End;

  if (VP8LReadBits(br, 1)) {  // use length
    const int length_nbits = 2 + 2 * VP8LReadBits(br, 3);
    max_symbol = 2 + VP8LReadBits(br, length_nbits);
    if (max_symbol > num_symbols) {
      goto End;
    }
  } else {
    max_symbol = num_symbols;
  }

  symbol = 0;
  while (!br->eos && symbol < num_symbols) {
    const HuffmanCode* p;
    int code_len;
    if (max_symbol-- == 0) break;
    VP8LFillBitWindow(br);
    p = &tables.curr_segment->start[VP8LPrefetchBits(br) & LENGTHS_TABLE_MASK];
    VP8LSetBitPos(br, br->bit_pos + p->bits);
    if (VP8LIsEndOfStream(br)) break;
    code_len = p->value;
    if (code_len < kCodeLengthLiterals) {
      code_lengths[symbol++] = code_len;
      if (code_len != 0) prev_code_len = code_len;
    } else {
      const int use_prev = (code_len == kCodeLengthRepeatCode);
      const int slot = code_len - kCodeLengthLiterals;
      const int extra_bits = kCodeLengthExtraBits[slot];
      const int repeat_offset = kCodeLengthRepeatOffsets[slot];
      int repeat = VP8LReadBits(br, extra_bits) + repeat_offset;
      if (symbol + repeat > num_symbols) {
        goto End;
      } else {
        const int length = use_prev ? prev_code_len : 0;
        while (repeat-- > 0) code_lengths[symbol++] = length;
      }
    }
  }
  br->eos = VP8LIsEndOfStream(br);
  ok = !br->eos;

End:
  VP8LHuffmanTablesDeallocate(&tables);
  if (!ok) return VP8LSetError(dec, status);
  return ok;
}

// 'code_lengths' is pre-allocated temporary buffer, used for creating Huffman
// tree. It holds 'code_lengths_size' elements, which must be at least
// 'alphabet_size' and at least NUM_LITERAL_CODES (simple codes can store a
// symbol up to 255 even for a smaller alphabet).
// When 'compact' is non-zero, shallow trees use a smaller root table of
// '1 << root_bits' entries instead of '1 << HUFFMAN_TABLE_BITS'.
WEBP_NODISCARD static int ReadHuffmanCode(
    int alphabet_size, VP8LDecoder* const dec,
    int* const WEBP_COUNTED_BY(code_lengths_size) code_lengths,
    int code_lengths_size, int compact, HuffmanTables* const table,
    int* const local_max_bits_out, uint8_t* const mask_out) {
  int ok = 0;
  int size = 0;
  VP8LBitReader* const br = &dec->br;
  const int simple_code = VP8LReadBits(br, 1);

  assert(alphabet_size <= code_lengths_size);
  assert(code_lengths_size >= NUM_LITERAL_CODES);
  (void)code_lengths_size;  // Only used by asserts and -fbounds-safety.
  memset(code_lengths, 0, alphabet_size * sizeof(*code_lengths));

  if (simple_code) {  // Read symbols, codes & code lengths directly.
    const int num_symbols = VP8LReadBits(br, 1) + 1;
    const int first_symbol_len_code = VP8LReadBits(br, 1);
    // The first code is either 1 bit or 8 bit code.
    int symbol = VP8LReadBits(br, (first_symbol_len_code == 0) ? 1 : 8);
    // 'symbol' can exceed 'alphabet_size', but not code_lengths[]'s size.
    code_lengths[symbol] = 1;
    // The second code (if present), is always 8 bits long.
    if (num_symbols == 2) {
      symbol = VP8LReadBits(br, 8);
      code_lengths[symbol] = 1;
    }
    ok = 1;
  } else {  // Decode Huffman-coded code lengths.
    int i;
    int code_length_code_lengths[NUM_CODE_LENGTH_CODES] = {0};
    const int num_codes = VP8LReadBits(br, 4) + 4;
    assert(num_codes <= NUM_CODE_LENGTH_CODES);

    for (i = 0; i < num_codes; ++i) {
      code_length_code_lengths[kCodeLengthCodeOrder[i]] = VP8LReadBits(br, 3);
    }
    ok = ReadHuffmanCodeLengths(dec, code_length_code_lengths, alphabet_size,
                                code_lengths);
  }

  ok = ok && !br->eos;
  if (ok) {
    int local_max_bits = 0;
    int num_nonzero = 0;
    int root_bits = HUFFMAN_TABLE_BITS;
    int k;
    for (k = 0; k < alphabet_size; ++k) {
      if (code_lengths[k] > 0) {
        ++num_nonzero;
        if (code_lengths[k] > local_max_bits) {
          local_max_bits = code_lengths[k];
        }
      }
    }
    if (local_max_bits_out != NULL) *local_max_bits_out = local_max_bits;
    if (compact) {
      if (num_nonzero <= 1) {
        root_bits = 1;
      } else if (local_max_bits < HUFFMAN_TABLE_BITS) {
        root_bits = local_max_bits;
      }
    }
    if (mask_out != NULL) *mask_out = (uint8_t)((1 << root_bits) - 1);
    size = VP8LBuildHuffmanTable(table, root_bits, code_lengths, alphabet_size);
  }
  if (!ok || size <= 0) {
    return VP8LSetError(dec, (size < 0) ? VP8_STATUS_OUT_OF_MEMORY
                                        : VP8_STATUS_BITSTREAM_ERROR);
  }
  return size;
}

WEBP_NODISCARD static int ReadHuffmanCodes(VP8LDecoder* const dec, int xsize,
                                           int ysize, int color_cache_bits,
                                           int allow_recursion) {
  int i;
  VP8LBitReader* const br = &dec->br;
  VP8LMetadata* const hdr = &dec->hdr;
  uint32_t* huffman_image = NULL;
  HTreeGroup* htree_groups = NULL;
  HuffmanTables* huffman_tables = &hdr->huffman_tables;
  int num_htree_groups = 1;
  int num_htree_groups_max = 1;
  int* WEBP_BIDI_INDEXABLE mapping = NULL;
  int ok = 0;

  // Check the table has been 0 initialized (through InitMetadata).
  assert(huffman_tables->root.start == NULL);
  assert(huffman_tables->curr_segment == NULL);

  if (allow_recursion && VP8LReadBits(br, 1)) {
    // use meta Huffman codes.
    const int huffman_precision =
        MIN_HUFFMAN_BITS + VP8LReadBits(br, NUM_HUFFMAN_BITS);
    const int huffman_xsize = VP8LSubSampleSize(xsize, huffman_precision);
    const int huffman_ysize = VP8LSubSampleSize(ysize, huffman_precision);
    const int huffman_pixs = huffman_xsize * huffman_ysize;
    if (!DecodeImageStream(huffman_xsize, huffman_ysize, /*is_level0=*/0, dec,
                           &huffman_image)) {
      goto Error;
    }
    hdr->huffman_subsample_bits = huffman_precision;
    for (i = 0; i < huffman_pixs; ++i) {
      // The huffman data is stored in red and green bytes.
      const int group = (huffman_image[i] >> 8) & 0xffff;
      huffman_image[i] = group;
      if (group >= num_htree_groups_max) {
        num_htree_groups_max = group + 1;
      }
    }
    // Check the validity of num_htree_groups_max. If it seems too big, use a
    // smaller value for later. This will prevent big memory allocations to end
    // up with a bad bitstream anyway.
    // The value of 200 is arbitrary but the encoder of the current code usually
    // does not go above that value. We also know that num_htree_groups_max is
    // smaller than (1 << 16) and should be smaller than the number of pixels in
    // the Huffman image (though the format allows it to be bigger).
    if (num_htree_groups_max > 200 || num_htree_groups_max > huffman_pixs) {
      // Create a mapping from the used indices to the minimal set of used
      // values [0, num_htree_groups)
      mapping = (int*)WebPSafeMalloc(num_htree_groups_max, sizeof(*mapping));
      if (mapping == NULL) {
        VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
        goto Error;
      }
      // -1 means a value is unmapped, and therefore unused in the Huffman
      // image.
      memset(mapping, 0xff, num_htree_groups_max * sizeof(*mapping));
      for (num_htree_groups = 0, i = 0; i < huffman_pixs; ++i) {
        // Get the current mapping for the group and remap the Huffman image.
        int* const mapped_group = &mapping[huffman_image[i]];
        if (*mapped_group == -1) *mapped_group = num_htree_groups++;
        huffman_image[i] = *mapped_group;
      }
    } else {
      num_htree_groups = num_htree_groups_max;
    }
    if (num_htree_groups == 1) {
      WebPSafeFree(huffman_image);
      huffman_image = NULL;
      hdr->huffman_subsample_bits = 0;
    }
  }

  if (br->eos) goto Error;

  if (!ReadHuffmanCodesHelper(color_cache_bits, num_htree_groups,
                              num_htree_groups_max, mapping, dec,
                              huffman_tables, &htree_groups)) {
    goto Error;
  }
  ok = 1;

  // All OK. Finalize pointers.
  hdr->huffman_image = huffman_image;
  hdr->num_htree_groups = num_htree_groups;
  hdr->htree_groups = htree_groups;

Error:
  WebPSafeFree(mapping);
  if (!ok) {
    WebPSafeFree(huffman_image);
    VP8LHuffmanTablesDeallocate(huffman_tables);
    VP8LHtreeGroupsFree(htree_groups);
  }
  return ok;
}

// Records a sound lower bound on the VP8L chunk size needed to finish reading
// 'remaining_groups' Huffman groups (at least 20 bits per group).
static void UpdateMinHeaderSize(VP8LDecoder* const dec, int remaining_groups) {
  if (remaining_groups > 0) {
    const uint64_t consumed_bytes =
        (dec->br.pos > sizeof(dec->br.val))
            ? (uint64_t)(dec->br.pos - sizeof(dec->br.val))
            : 0;
    const uint64_t needed =
        consumed_bytes + ((uint64_t)remaining_groups * 20 + 7) / 8;
    if (CheckSizeOverflow(needed) && (size_t)needed > dec->min_header_size) {
      dec->min_header_size = (size_t)needed;
    }
  }
}

// Number of used Huffman groups above which shallow trees use compact root
// tables sized to their max code length instead of 256 entries. The encoder
// normally stays well below this.
#define COMPACT_HTREE_GROUPS_THRESHOLD 200

int ReadHuffmanCodesHelper(
    int color_cache_bits, int num_htree_groups, int num_htree_groups_max,
    const int* const WEBP_COUNTED_BY_OR_NULL(num_htree_groups_max) mapping,
    VP8LDecoder* const dec, HuffmanTables* const huffman_tables,
    HTreeGroup** const htree_groups) {
  int i, j, ok = 0;
  const int max_alphabet_size =
      kAlphabetSize[0] + ((color_cache_bits > 0) ? 1 << color_cache_bits : 0);
  const int table_size = kTableSize[color_cache_bits];
  const int use_compact = (num_htree_groups > COMPACT_HTREE_GROUPS_THRESHOLD);
  int* WEBP_BIDI_INDEXABLE code_lengths = NULL;
  int total_huffman_table_size;

  *htree_groups = NULL;
  if ((mapping == NULL && num_htree_groups != num_htree_groups_max) ||
      num_htree_groups > num_htree_groups_max) {
    VP8LSetError(dec, VP8_STATUS_BITSTREAM_ERROR);
    goto Error;
  }
  // Each Huffman group has 5 trees, each requiring at least 4 bits in the
  // bitstream (20 bits per group).
  if ((uint64_t)(dec->br.len - dec->br.pos) * 8 + VP8L_LBITS <
      (uint64_t)num_htree_groups_max * 20) {
    UpdateMinHeaderSize(dec, num_htree_groups_max);
    VP8LSetError(dec, VP8_STATUS_BITSTREAM_ERROR);
    goto Error;
  }

  code_lengths =
      (int*)WebPSafeCalloc((uint64_t)max_alphabet_size, sizeof(*code_lengths));
  *htree_groups = VP8LHtreeGroupsNew(num_htree_groups);

  // Cap the segment chunk size to ~320 KB (16 * table_size) for a small number
  // of groups, or ~1 MB (52 * table_size) when there are many groups.
  {
    const int max_groups_per_chunk = (num_htree_groups > 256) ? 52 : 16;
    total_huffman_table_size =
        (num_htree_groups > max_groups_per_chunk ? max_groups_per_chunk
                                                 : num_htree_groups) *
        table_size;
  }
  if (*htree_groups == NULL || code_lengths == NULL ||
      !VP8LHuffmanTablesAllocate(total_huffman_table_size, huffman_tables)) {
    VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
    goto Error;
  }

  for (i = 0; i < num_htree_groups_max; ++i) {
    // If the index "i" is unused in the Huffman image, just make sure the
    // coefficients are valid but do not store them.
    if (mapping != NULL && mapping[i] == -1) {
      for (j = 0; j < HUFFMAN_CODES_PER_META_CODE; ++j) {
        int alphabet_size = kAlphabetSize[j];
        if (j == 0 && color_cache_bits > 0) {
          alphabet_size += (1 << color_cache_bits);
        }
        // Passing in NULL so that nothing gets filled.
        if (!ReadHuffmanCode(alphabet_size, dec, code_lengths,
                             max_alphabet_size, /*compact=*/0, /*table=*/NULL,
                             /*local_max_bits_out=*/NULL, /*mask_out=*/NULL)) {
          if (dec->br.eos) {
            UpdateMinHeaderSize(dec, num_htree_groups_max - i - 1);
          }
          goto Error;
        }
      }
    } else {
      HTreeGroup* const htree_group =
          &(*htree_groups)[(mapping == NULL) ? i : mapping[i]];
      HuffmanCode** const htrees = htree_group->htrees;
      int size;
      int total_size = 0;
      int is_trivial_literal = 1;
      int max_bits = 0;
      for (j = 0; j < HUFFMAN_CODES_PER_META_CODE; ++j) {
        int alphabet_size = kAlphabetSize[j];
        int local_max_bits = 0;
        if (j == 0 && color_cache_bits > 0) {
          alphabet_size += (1 << color_cache_bits);
        }
        size = ReadHuffmanCode(alphabet_size, dec, code_lengths,
                               max_alphabet_size, use_compact, huffman_tables,
                               &local_max_bits, &htree_group->htree_masks[j]);
        htrees[j] = huffman_tables->curr_segment->curr_table;
        if (size == 0) {
          if (dec->br.eos) {
            UpdateMinHeaderSize(dec, num_htree_groups_max - i - 1);
          }
          goto Error;
        }
        if (is_trivial_literal && kLiteralMap[j] == 1) {
          is_trivial_literal = (htrees[j]->bits == 0);
        }
        total_size += htrees[j]->bits;
        huffman_tables->curr_segment->curr_table += size;
        if (j <= ALPHA) {
          max_bits += local_max_bits;
        }
      }
      htree_group->is_trivial_literal = (uint8_t)is_trivial_literal;
      htree_group->is_trivial_code = 0;
      htree_group->is_trivial_alpha = (uint8_t)(htrees[ALPHA][0].bits == 0);
      htree_group->literal_arb = 0;
      if (is_trivial_literal) {
        const int red = htrees[RED][0].value;
        const int blue = htrees[BLUE][0].value;
        const int alpha = htrees[ALPHA][0].value;
        htree_group->literal_arb = ((uint32_t)alpha << 24) | (red << 16) | blue;
        if (total_size == 0 && htrees[GREEN][0].value < NUM_LITERAL_CODES) {
          htree_group->is_trivial_code = 1;
          htree_group->literal_arb |= htrees[GREEN][0].value << 8;
        }
      } else if (htree_group->is_trivial_alpha) {
        htree_group->literal_arb = (uint32_t)htrees[ALPHA][0].value << 24;
      }
      htree_group->packed_table = NULL;
      if (!htree_group->is_trivial_code && (max_bits < HUFFMAN_PACKED_BITS) &&
          !BuildPackedTable(htree_group, huffman_tables)) {
        VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
        goto Error;
      }
    }
  }
  ok = 1;

Error:
  WebPSafeFree(code_lengths);
  if (!ok) {
    VP8LHuffmanTablesDeallocate(huffman_tables);
    VP8LHtreeGroupsFree(*htree_groups);
    *htree_groups = NULL;
  }
  return ok;
}

//------------------------------------------------------------------------------
// Scaling.

#if !defined(WEBP_REDUCE_SIZE)
WEBP_NODISCARD static int AllocateAndInitRescaler(VP8LDecoder* const dec,
                                                  VP8Io* const io) {
  const int num_channels = 4;
  const int in_width = io->mb_w;
  const int out_width = io->scaled_width;
  const int in_height = io->mb_h;
  const int out_height = io->scaled_height;
  const uint64_t work_size_bytes = WebPRescalerWorkSize(
      in_width, in_height, out_width, out_height, num_channels);
  rescaler_t* WEBP_BIDI_INDEXABLE work;  // Rescaler work area.
  const uint64_t scaled_data_size = (uint64_t)out_width;
  // Temporary storage for scaled BGRA data.
  uint32_t* WEBP_BIDI_INDEXABLE scaled_data =
      (uint32_t*)WebPSafeMalloc(scaled_data_size, sizeof(*scaled_data));
  uint8_t* WEBP_BIDI_INDEXABLE memory = (uint8_t*)WebPSafeMalloc(
      work_size_bytes + WEBP_ALIGN_CST, sizeof(*memory));
  WebPRescaler* rescaler =
      (WebPRescaler*)WebPSafeMalloc(1ULL, sizeof(*rescaler));
  if (rescaler == NULL || memory == NULL || scaled_data == NULL) {
    WebPSafeFree(rescaler);
    WebPSafeFree(memory);
    WebPSafeFree(scaled_data);
    return VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
  }
  assert(dec->rescaler == NULL);
  assert(dec->rescaler_memory == NULL);

  work = WEBP_UNSAFE_FORGE_BIDI_INDEXABLE(rescaler_t*, WEBP_ALIGN(memory),
                                          work_size_bytes);
  if (!WebPRescalerInit(rescaler, in_width, in_height, (uint8_t*)scaled_data,
                        out_width, out_height, 0, num_channels, work)) {
    WebPSafeFree(rescaler);
    WebPSafeFree(memory);
    WebPSafeFree(scaled_data);
    return VP8LSetError(dec, VP8_STATUS_INVALID_PARAM);
  }
  dec->rescaler = rescaler;
  dec->rescaler_memory = memory;
  return 1;
}
#endif  // WEBP_REDUCE_SIZE

//------------------------------------------------------------------------------
// Export to ARGB

#if !defined(WEBP_REDUCE_SIZE)

// We have special "export" function since we need to convert from BGRA
static int Export(WebPRescaler* const rescaler, WEBP_CSP_MODE colorspace,
                  int rgba_stride, uint8_t* const rgba) {
  uint32_t* const src = (uint32_t*)rescaler->dst;
  uint8_t* dst = rgba;
  const int dst_width = rescaler->dst_width;
  int num_lines_out = 0;
  assert(WEBP_IS_ALIGNED(src, uint32_t));
  while (WebPRescalerHasPendingOutput(rescaler)) {
    WebPRescalerExportRow(rescaler);
    WebPMultARGBRow(src, dst_width, 1);
    VP8LConvertFromBGRA(src, dst_width, colorspace, dst);
    dst += rgba_stride;
    ++num_lines_out;
  }
  return num_lines_out;
}

// Emit scaled rows.
static int EmitRescaledRowsRGBA(const VP8LDecoder* const dec, uint8_t* in,
                                int in_stride, int mb_h, uint8_t* const out,
                                int out_stride) {
  const WEBP_CSP_MODE colorspace = dec->output->colorspace;
  int num_lines_in = 0;
  int num_lines_out = 0;
  while (num_lines_in < mb_h) {
    uint8_t* const row_in = in + (ptrdiff_t)num_lines_in * in_stride;
    uint8_t* const row_out = out + (ptrdiff_t)num_lines_out * out_stride;
    const int lines_left = mb_h - num_lines_in;
    const int needed_lines = WebPRescaleNeededLines(dec->rescaler, lines_left);
    int lines_imported;
    assert(needed_lines > 0 && needed_lines <= lines_left);
    WebPMultARGBRows(row_in, in_stride, dec->rescaler->src_width, needed_lines,
                     0);
    lines_imported =
        WebPRescalerImport(dec->rescaler, lines_left, row_in, in_stride);
    assert(lines_imported == needed_lines);
    num_lines_in += lines_imported;
    num_lines_out += Export(dec->rescaler, colorspace, out_stride, row_out);
  }
  return num_lines_out;
}

#endif  // WEBP_REDUCE_SIZE

// Emit rows without any scaling.
static int EmitRows(WEBP_CSP_MODE colorspace, const uint8_t* row_in,
                    int in_stride, int mb_w, int mb_h, uint8_t* const out,
                    int out_stride) {
  int lines = mb_h;
  uint8_t* row_out = out;
  while (lines-- > 0) {
    assert(WEBP_IS_ALIGNED(row_in, uint32_t));
    VP8LConvertFromBGRA((const uint32_t*)row_in, mb_w, colorspace, row_out);
    row_in += in_stride;
    row_out += out_stride;
  }
  return mb_h;  // Num rows out == num rows in.
}

//------------------------------------------------------------------------------
// Export to YUVA

static void ConvertToYUVA(const uint32_t* const src, int width, int y_pos,
                          const WebPDecBuffer* const output) {
  const WebPYUVABuffer* const buf = &output->u.YUVA;

  // first, the luma plane
  WebPConvertARGBToY(src, buf->y + (ptrdiff_t)y_pos * buf->y_stride, width);

  // then U/V planes
  {
    uint8_t* const u = buf->u + (ptrdiff_t)(y_pos >> 1) * buf->u_stride;
    uint8_t* const v = buf->v + (ptrdiff_t)(y_pos >> 1) * buf->v_stride;
    // even lines: store values
    // odd lines: average with previous values
    WebPConvertARGBToUV(src, u, v, width, !(y_pos & 1));
  }
  // Lastly, store alpha if needed.
  if (WebPIsAlphaMode(output->colorspace) && buf->a != NULL) {
    uint8_t* const a = buf->a + (ptrdiff_t)y_pos * buf->a_stride;
#if defined(WORDS_BIGENDIAN)
    WebPExtractAlpha((uint8_t*)src + 0, 0, width, 1, a, 0);
#else
    WebPExtractAlpha((uint8_t*)src + 3, 0, width, 1, a, 0);
#endif
  }
}

static int ExportYUVA(const VP8LDecoder* const dec, int y_pos) {
  WebPRescaler* const rescaler = dec->rescaler;
  uint32_t* const src = (uint32_t*)rescaler->dst;
  const int dst_width = rescaler->dst_width;
  int num_lines_out = 0;
  assert(WEBP_IS_ALIGNED(src, uint32_t));
  while (WebPRescalerHasPendingOutput(rescaler)) {
    WebPRescalerExportRow(rescaler);
    WebPMultARGBRow(src, dst_width, 1);
    ConvertToYUVA(src, dst_width, y_pos, dec->output);
    ++y_pos;
    ++num_lines_out;
  }
  return num_lines_out;
}

static int EmitRescaledRowsYUVA(const VP8LDecoder* const dec, uint8_t* in,
                                int in_stride, int mb_h) {
  int num_lines_in = 0;
  int y_pos = dec->last_out_row;
  while (num_lines_in < mb_h) {
    const int lines_left = mb_h - num_lines_in;
    const int needed_lines = WebPRescaleNeededLines(dec->rescaler, lines_left);
    int lines_imported;
    WebPMultARGBRows(in, in_stride, dec->rescaler->src_width, needed_lines, 0);
    lines_imported =
        WebPRescalerImport(dec->rescaler, lines_left, in, in_stride);
    assert(lines_imported == needed_lines);
    num_lines_in += lines_imported;
    in += (ptrdiff_t)needed_lines * in_stride;
    y_pos += ExportYUVA(dec, y_pos);
  }
  return y_pos;
}

// Returns true if alpha[] has non-0xff values.
// alpha is assumed to be stored as 32-bit RGBA.
static int CheckNonOpaque(const uint8_t* alpha, int width, int height,
                          int y_step) {
  WebPInitAlphaProcessing();
  for (; height-- > 0; alpha += y_step) {
    if (WebPHasAlpha32b(alpha, width)) return 1;
  }
  return 0;
}

static int EmitRowsYUVA(const uint8_t* const in, const VP8Io* const io,
                        int in_stride, uint16_t* tmp_rgb,
                        VP8LDecoder* const dec) {
  int y_pos = dec->last_out_row;
  const int width = io->mb_w;
  int num_rows = io->mb_h;
  const int y_pos_final = y_pos + num_rows;
  const int y_stride = dec->output->u.YUVA.y_stride;
  const int u_stride = dec->output->u.YUVA.u_stride;
  const int v_stride = dec->output->u.YUVA.v_stride;
  const int a_stride = dec->output->u.YUVA.a_stride;
  uint8_t* dst_a =
      WebPIsAlphaMode(dec->output->colorspace) ? dec->output->u.YUVA.a : NULL;
  uint8_t* dst_y = dec->output->u.YUVA.y + (ptrdiff_t)y_pos * y_stride;
  uint8_t* dst_u = dec->output->u.YUVA.u + (ptrdiff_t)(y_pos >> 1) * u_stride;
  uint8_t* dst_v = dec->output->u.YUVA.v + (ptrdiff_t)(y_pos >> 1) * v_stride;
  const uint8_t* r_ptr = in + CHANNEL_OFFSET(1);
  const uint8_t* g_ptr = in + CHANNEL_OFFSET(2);
  const uint8_t* b_ptr = in + CHANNEL_OFFSET(3);
  const uint8_t* a_ptr = NULL;
  int has_alpha = 0;

  // Make sure the lines are processed two by two from the start.
  assert(y_pos % 2 == 0);

  // Make sure num_rows is even. y_pos_final will check if it not.
  num_rows &= ~1;

  if (dst_a) {
    dst_a += (ptrdiff_t)y_pos * a_stride;
    a_ptr = in + CHANNEL_OFFSET(0);
    has_alpha = CheckNonOpaque(a_ptr, width, num_rows, in_stride);
  }
  // Process pairs of lines.
  WebPImportYUVAFromRGBA(r_ptr, g_ptr, b_ptr, a_ptr, /*step=*/4, in_stride,
                         has_alpha, width, num_rows, tmp_rgb, y_stride,
                         u_stride, v_stride, a_stride, dst_y, dst_u, dst_v,
                         dst_a);

  y_pos += num_rows;
  if (y_pos_final == io->crop_bottom - io->crop_top && y_pos < y_pos_final) {
    assert(y_pos + 1 == y_pos_final);
    // If we output the last line of an image with odd height.
    dst_y += (ptrdiff_t)num_rows * y_stride;
    dst_u += (ptrdiff_t)(num_rows >> 1) * u_stride;
    dst_v += (ptrdiff_t)(num_rows >> 1) * v_stride;
    r_ptr += (ptrdiff_t)num_rows * in_stride;
    g_ptr += (ptrdiff_t)num_rows * in_stride;
    b_ptr += (ptrdiff_t)num_rows * in_stride;
    if (dst_a) {
      dst_a += (ptrdiff_t)num_rows * a_stride;
      a_ptr += (ptrdiff_t)num_rows * in_stride;
      has_alpha = CheckNonOpaque(a_ptr, width, /*height=*/1, in_stride);
    }
    WebPImportYUVAFromRGBALastLine(r_ptr, g_ptr, b_ptr, a_ptr, /*step=*/4,
                                   has_alpha, width, tmp_rgb, dst_y, dst_u,
                                   dst_v, dst_a);
    y_pos = y_pos_final;
  }
  return y_pos;
}

//------------------------------------------------------------------------------
// Cropping.

// Sets io->mb_y, io->mb_h & io->mb_w according to start row, end row and
// crop options. Also updates the input data pointer, so that it points to the
// start of the cropped window. Note that pixels are in ARGB format even if
// 'in_data' is uint8_t*.
// Returns true if the crop window is not empty.
WEBP_NODISCARD static int SetCropWindow(VP8Io* const io, int y_start, int y_end,
                                        uint8_t** const in_data,
                                        int pixel_stride) {
  assert(y_start < y_end);
  assert(io->crop_left < io->crop_right);
  if (y_end > io->crop_bottom) {
    y_end = io->crop_bottom;  // make sure we don't overflow on last row.
  }
  if (y_start < io->crop_top) {
    const int delta = io->crop_top - y_start;
    y_start = io->crop_top;
    *in_data += (ptrdiff_t)delta * pixel_stride;
  }
  if (y_start >= y_end) return 0;  // Crop window is empty.

  *in_data += (ptrdiff_t)io->crop_left * sizeof(uint32_t);

  io->mb_y = y_start - io->crop_top;
  io->mb_w = io->crop_right - io->crop_left;
  io->mb_h = y_end - y_start;
  return 1;  // Non-empty crop window.
}

//------------------------------------------------------------------------------

// Returns the HTreeGroup for (x, y) and sets *block_size to the number of
// remaining pixels in the current row that share this HTreeGroup.
static WEBP_INLINE HTreeGroup* GetHtreeGroupForPos(VP8LMetadata* const hdr,
                                                   int x, int y, int width,
                                                   uint32_t* const block_size) {
  const int bits = hdr->huffman_subsample_bits;
  if (bits == 0) {
    *block_size = width - x;
    return hdr->htree_groups;
  } else {
    const int xsize = hdr->huffman_xsize;
    const uint32_t* const huffman_row =
        hdr->huffman_image + xsize * (y >> bits);
    int tile_x = x >> bits;
    const uint32_t meta_index = huffman_row[tile_x];
    uint32_t block_col_end;
    assert(meta_index < (uint32_t)hdr->num_htree_groups);
    do {
      ++tile_x;
    } while (tile_x < xsize && huffman_row[tile_x] == meta_index);
    block_col_end = (uint32_t)tile_x << bits;
    *block_size =
        (block_col_end < (uint32_t)width ? block_col_end : (uint32_t)width) - x;
    return hdr->htree_groups + meta_index;
  }
}

//------------------------------------------------------------------------------
// Main loop, with custom row-processing function

// If 'wait_for_biggest_batch' is true, wait for enough data to fill the
// argb_cache as much as possible (usually NUM_ARGB_CACHE_ROWS).
typedef void (*ProcessRowsFunc)(VP8LDecoder* const dec, int row,
                                int wait_for_biggest_batch);

static void ApplyInverseTransforms(VP8LDecoder* const dec, int start_row,
                                   int num_rows, const uint32_t* const rows) {
  int n = dec->next_transform;
  const int cache_pixs = dec->width * num_rows;
  const int end_row = start_row + num_rows;
  const uint32_t* rows_in = rows;
  uint32_t* WEBP_BIDI_INDEXABLE const rows_out = dec->argb_cache;

  // Inverse transforms.
  while (n-- > 0) {
    VP8LTransform* const transform = &dec->transforms[n];
    VP8LInverseTransform(transform, start_row, end_row, rows_in, rows_out);
    rows_in = rows_out;
  }
  if (rows_in != rows_out) {
    const size_t copy_bytes = (size_t)cache_pixs * sizeof(*rows_out);
    const uint32_t* WEBP_BIDI_INDEXABLE const bounded_in =
        WEBP_UNSAFE_FORGE_BIDI_INDEXABLE(const uint32_t*, rows_in, copy_bytes);
    // No transform called, hence just copy.
    memcpy(rows_out, bounded_in, copy_bytes);
  }
}

// Returns the full-image pixel offset corresponding to the start of the
// current sliding window buffer ('dec->window_start_row').
static WEBP_INLINE ptrdiff_t GetWindowOffset(const VP8LDecoder* const dec) {
  return (ptrdiff_t)dec->window_start_row * dec->width;
}

// Converts a pixel offset within the sliding window buffer back to a full-image
// pixel offset.
static WEBP_INLINE int GetAbsoluteOffset(const VP8LDecoder* const dec,
                                         ptrdiff_t window_offset) {
  return (int)(window_offset + GetWindowOffset(dec));
}

// Returns the pixel offset of image row 'row' relative to the start of the
// sliding window buffer.
static WEBP_INLINE ptrdiff_t GetWindowRowOffset(const VP8LDecoder* const dec,
                                                int row) {
  return (ptrdiff_t)(row - dec->window_start_row) * dec->width;
}

// Processes (transforms, scales & color-converts) the rows decoded after the
// last call.
static void ProcessRows(VP8LDecoder* const dec, int row,
                        int wait_for_biggest_batch) {
  const uint32_t* const rows =
      dec->pixels + GetWindowRowOffset(dec, dec->last_row);
  int num_rows;

  // In case of YUV conversion and if we do not need to get to the last row.
  if (wait_for_biggest_batch) {
    // In case of YUV conversion, and if we do not use the whole cropping
    // region.
    if (!WebPIsRGBMode(dec->output->colorspace) && row >= dec->io->crop_top &&
        row < dec->io->crop_bottom) {
      // Make sure the number of rows to process is even.
      if ((row - dec->io->crop_top) % 2 != 0) return;
      // Make sure the cache is as full as possible.
      if (row % NUM_ARGB_CACHE_ROWS != 0 &&
          (row + 1) % NUM_ARGB_CACHE_ROWS != 0) {
        return;
      }
    } else {
      if (row % NUM_ARGB_CACHE_ROWS != 0) return;
    }
  }
  num_rows = row - dec->last_row;
  assert(row <= dec->io->crop_bottom);
  // We can't process more than NUM_ARGB_CACHE_ROWS at a time (that's the size
  // of argb_cache), but we currently don't need more than that.
  assert(num_rows <= NUM_ARGB_CACHE_ROWS);
  if (num_rows > 0) {  // Emit output.
    VP8Io* const io = dec->io;
    uint8_t* rows_data = (uint8_t*)dec->argb_cache;
    const int in_stride = io->width * sizeof(uint32_t);  // in unit of RGBA
    ApplyInverseTransforms(dec, dec->last_row, num_rows, rows);
    if (!SetCropWindow(io, dec->last_row, row, &rows_data, in_stride)) {
      // Nothing to output (this time).
    } else {
      const WebPDecBuffer* const output = dec->output;
      if (WebPIsRGBMode(output->colorspace)) {  // convert to RGBA
        const WebPRGBABuffer* const buf = &output->u.RGBA;
        uint8_t* const rgba =
            buf->rgba + (ptrdiff_t)dec->last_out_row * buf->stride;
        const int num_rows_out =
#if !defined(WEBP_REDUCE_SIZE)
            io->use_scaling ? EmitRescaledRowsRGBA(dec, rows_data, in_stride,
                                                   io->mb_h, rgba, buf->stride)
                            :
#endif  // WEBP_REDUCE_SIZE
                            EmitRows(output->colorspace, rows_data, in_stride,
                                     io->mb_w, io->mb_h, rgba, buf->stride);
        // Update 'last_out_row'.
        dec->last_out_row += num_rows_out;
      } else {  // convert to YUVA
        dec->last_out_row =
            io->use_scaling
                ? EmitRescaledRowsYUVA(dec, rows_data, in_stride, io->mb_h)
                : EmitRowsYUVA(rows_data, io, in_stride,
                               dec->accumulated_rgb_pixels, dec);
      }
      assert(dec->last_out_row <= output->height);
    }
  }

  // Update 'last_row'.
  dec->last_row = row;
  assert(dec->last_row <= dec->height);
}

// Row-processing for the special case when alpha data contains only one
// transform (color indexing), and trivial non-green literals.
static int Is8bOptimizable(const VP8LMetadata* const hdr) {
  int i;
  if (hdr->color_cache_size > 0) return 0;
  // When the Huffman tree contains only one symbol, we can skip the
  // call to ReadSymbol() for red/blue/alpha channels.
  for (i = 0; i < hdr->num_htree_groups; ++i) {
    HuffmanCode** const htrees = hdr->htree_groups[i].htrees;
    if (htrees[RED][0].bits > 0) return 0;
    if (htrees[BLUE][0].bits > 0) return 0;
    if (htrees[ALPHA][0].bits > 0) return 0;
  }
  return 1;
}

static void AlphaApplyFilter(ALPHDecoder* const alph_dec, int first_row,
                             int last_row, uint8_t* WEBP_BIDI_INDEXABLE out,
                             int stride) {
  if (alph_dec->filter != WEBP_FILTER_NONE) {
    int y;
    const uint8_t* WEBP_BIDI_INDEXABLE prev_line = alph_dec->prev_line;
    assert(WebPUnfilters[alph_dec->filter] != NULL);
    // 'out' was checked by the caller before the rows were written.
    if (prev_line != NULL) ALPHCheckBufferBounds(prev_line, stride);
    for (y = first_row; y < last_row; ++y) {
      WebPUnfilters[alph_dec->filter](prev_line, out, out, stride);
      prev_line = out;
      out += stride;
    }
    alph_dec->prev_line = prev_line;
  }
}

static void ExtractPalettedAlphaRows(VP8LDecoder* const dec, int last_row) {
  // For horizontal, vertical and gradient filtering, we need to decode the part
  // above the crop_top row, in order to have the correct spatial predictors.
  ALPHDecoder* const alph_dec = (ALPHDecoder*)dec->io->opaque;
  const int top_row = (alph_dec->filter == WEBP_FILTER_NONE) ? dec->io->crop_top
                                                             : dec->last_row;
  const int first_row = (dec->last_row < top_row) ? top_row : dec->last_row;
  assert(last_row <= dec->io->crop_bottom);
  WebPShiftAlphaWindow(alph_dec, dec->last_out_row, last_row);
  if (last_row > first_row) {
    // Special method for paletted alpha data. We only process the cropped area.
    const int width = dec->io->width;
    uint8_t* WEBP_BIDI_INDEXABLE const out =
        alph_dec->output + GetAlphaWindowRowOffset(alph_dec, first_row);
    const uint8_t* const in =
        (uint8_t*)dec->pixels + GetWindowRowOffset(dec, first_row);
    VP8LTransform* const transform = &dec->transforms[0];
    assert(dec->next_transform == 1);
    assert(transform->type == COLOR_INDEXING_TRANSFORM);
    ALPHCheckBufferBounds(out, (size_t)(last_row - first_row) * width);
    VP8LColorIndexInverseTransformAlpha(transform, first_row, last_row, in,
                                        out);
    AlphaApplyFilter(alph_dec, first_row, last_row, out, width);
    dec->last_out_row = last_row;
  }
  dec->last_row = last_row;
}

//------------------------------------------------------------------------------
// Helper functions for fast pattern copy (8b and 32b)

// cyclic rotation of pattern word
static WEBP_INLINE uint32_t Rotate8b(uint32_t V) {
#if defined(WORDS_BIGENDIAN)
  return ((V & 0xff000000u) >> 24) | (V << 8);
#else
  return ((V & 0xffu) << 24) | (V >> 8);
#endif
}

// copy 1, 2 or 4-bytes pattern
static WEBP_INLINE void CopySmallPattern8b(const uint8_t* src, uint8_t* dst,
                                           int length, uint32_t pattern) {
  int i;
  // align 'dst' to 4-bytes boundary. Adjust the pattern along the way.
  while (!WEBP_IS_ALIGNED(dst, uint32_t)) {
    *dst++ = *src++;
    pattern = Rotate8b(pattern);
    --length;
  }
  // Copy the pattern 4 bytes at a time.
  for (i = 0; i < (length >> 2); ++i) {
    ((uint32_t*)dst)[i] = pattern;
  }
  // Finish with left-overs. 'pattern' is still correctly positioned,
  // so no Rotate8b() call is needed.
  for (i <<= 2; i < length; ++i) {
    dst[i] = src[i];
  }
}

static WEBP_INLINE void CopyBlock8b(uint8_t* const dst, int dist, int length) {
  const uint8_t* src = dst - dist;
  if (length >= 8) {
    uint32_t pattern = 0;
    switch (dist) {
      case 1:
        pattern = src[0];
#if defined(__arm__) || defined(_M_ARM)  // arm doesn't like multiply that much
        pattern |= pattern << 8;
        pattern |= pattern << 16;
#elif defined(WEBP_USE_MIPS_DSP_R2)
        __asm__ volatile("replv.qb %0, %0" : "+r"(pattern));
#else
        pattern = 0x01010101u * pattern;
#endif
        break;
      case 2:
#if !defined(WORDS_BIGENDIAN)
        WEBP_UNSAFE_MEMCPY(&pattern, src, sizeof(uint16_t));
#else
        pattern = ((uint32_t)src[0] << 8) | src[1];
#endif
#if defined(__arm__) || defined(_M_ARM)
        pattern |= pattern << 16;
#elif defined(WEBP_USE_MIPS_DSP_R2)
        __asm__ volatile("replv.ph %0, %0" : "+r"(pattern));
#else
        pattern = 0x00010001u * pattern;
#endif
        break;
      case 4:
        WEBP_UNSAFE_MEMCPY(&pattern, src, sizeof(uint32_t));
        break;
      default:
        goto Copy;
    }
    CopySmallPattern8b(src, dst, length, pattern);
    return;
  }
Copy:
  if (dist >= length) {  // no overlap -> use WEBP_UNSAFE_MEMCPY()
    WEBP_UNSAFE_MEMCPY(dst, src, length * sizeof(*dst));
  } else {
    int i;
    for (i = 0; i < length; ++i) dst[i] = src[i];
  }
}

// copy pattern of 1 or 2 uint32_t's
static WEBP_INLINE void CopySmallPattern32b(const uint32_t* src, uint32_t* dst,
                                            int length, uint64_t pattern) {
  int i;
  if (!WEBP_IS_ALIGNED(dst, uint64_t)) {  // Align 'dst' to 8-bytes boundary.
    *dst++ = *src++;
    pattern = (pattern >> 32) | (pattern << 32);
    --length;
  }
  assert(WEBP_IS_ALIGNED(dst, uint64_t));
  for (i = 0; i < (length >> 1); ++i) {
    ((uint64_t*)dst)[i] = pattern;  // Copy the pattern 8 bytes at a time.
  }
  if (length & 1) {  // Finish with left-over.
    dst[i << 1] = src[i << 1];
  }
}

static WEBP_INLINE void CopyBlock32b(uint32_t* const dst, int dist,
                                     int length) {
  const uint32_t* const src = dst - dist;
  if (dist <= 2 && length >= 4 && WEBP_IS_ALIGNED(dst, uint32_t)) {
    uint64_t pattern;
    if (dist == 1) {
      pattern = (uint64_t)src[0];
      pattern |= pattern << 32;
    } else {
      WEBP_UNSAFE_MEMCPY(&pattern, src, sizeof(pattern));
    }
    CopySmallPattern32b(src, dst, length, pattern);
  } else if (dist >= length) {  // no overlap
    WEBP_UNSAFE_MEMCPY(dst, src, length * sizeof(*dst));
  } else {
    int i;
    for (i = 0; i < length; ++i) dst[i] = src[i];
  }
}

//------------------------------------------------------------------------------

// Returns the maximum number of previous rows that a backward reference can
// reach. Linear distance codes span up to LZ77_WINDOW_SIZE pixels, while the 2D
// neighborhood distance codes in kCodeToPlane (see PlaneCodeToDistance) have
// yoffset <= 7 and xoffset <= 8, reaching up to 7 * width + 8 pixels.
static int GetMaxDistanceRows(int width) {
  const int max_plane_dist = 7 * width + 8;
  const int max_dist =
      (LZ77_WINDOW_SIZE > max_plane_dist) ? LZ77_WINDOW_SIZE : max_plane_dist;
  return (max_dist + width - 1) / width;
}

int VP8LGetWindowRows(int width, int height, int max_history_rows) {
  // A backward reference of MAX_LENGTH pixels starting mid-row can span 1 extra
  // row beyond ceil(MAX_LENGTH / width).
  const int max_length_rows = (MAX_LENGTH + width - 1) / width + 1;
  // Minimum rows required in the window at any shift point:
  // - max_history_rows: backward-reference history prior to last_row/saved_row.
  // - NUM_ARGB_CACHE_ROWS: decoded rows queued before ProcessRows/SaveState.
  // - max_length_rows: headroom for a MAX_LENGTH copy before the next shift.
  // - 2: 1 for the current partially-decoded row + 1 for the (num_window_rows -
  //   1) margin in GetWindowLimit().
  const int min_rows =
      max_history_rows + NUM_ARGB_CACHE_ROWS + max_length_rows + 2;
  // Allocate 2x min_rows so that ShiftWindow() shifts ~min_rows at a time
  // rather than on every batch, amortizing the memmove() cost.
  const int num_window_rows = 2 * min_rows;
  return (num_window_rows < height) ? num_window_rows : height;
}

// Returns the number of rows to allocate in the internal sliding window buffer
// (capped to 'height' if the entire image fits within the window).
static int GetWindowRows(int width, int height) {
  return VP8LGetWindowRows(width, height, GetMaxDistanceRows(width));
}

// Returns the pixel offset threshold within the window buffer at which the
// window must be shifted forward to make room for further decoding, or 0 if
// sliding window mode is disabled (e.g., when the full image fits in memory or
// no row processing callback is active).
static ptrdiff_t GetWindowLimit(const VP8LDecoder* const dec, int height,
                                int has_process_func) {
  if (!has_process_func || dec->num_window_rows >= height) return 0;
  return (ptrdiff_t)(dec->num_window_rows - 1) * dec->width - MAX_LENGTH;
}

ptrdiff_t VP8LShiftWindowBuffer(void* const data, int width, size_t elem_size,
                                int min_keep_row, ptrdiff_t src_offset,
                                int* const window_start_row) {
  const int shift_rows = min_keep_row - *window_start_row;
  ptrdiff_t shift_pixels, copy_pixels;
  if (shift_rows <= 0) return 0;
  shift_pixels = (ptrdiff_t)shift_rows * width;
  copy_pixels = src_offset - shift_pixels;
  if (copy_pixels > 0) {
    WEBP_UNSAFE_MEMMOVE(data, (uint8_t*)data + shift_pixels * elem_size,
                        (size_t)copy_pixels * elem_size);
  }
  *window_start_row += shift_rows;
  return shift_pixels;
}

// Shifts already-processed rows out of the sliding window buffer if
// 'src_offset' has reached 'window_limit', retaining enough history rows for
// maximum backward-reference distance and incremental checkpoints.
// Returns the number of pixels shifted, or 0 if no shift occurred.
static ptrdiff_t ShiftWindow(VP8LDecoder* const dec, void* const data,
                             ptrdiff_t src_offset, ptrdiff_t window_limit,
                             size_t elem_size) {
  int min_row, min_window_start_row;
  if (window_limit == 0 || src_offset < window_limit) return 0;
  min_row = dec->last_row;
  if (dec->incremental) {
    const int saved_row = dec->saved_last_pixel / dec->width;
    if (saved_row < min_row) min_row = saved_row;
  }
  min_window_start_row = min_row - GetMaxDistanceRows(dec->width);
  return VP8LShiftWindowBuffer(data, dec->width, elem_size,
                               min_window_start_row, src_offset,
                               &dec->window_start_row);
}

// Shifts the 8-bit paletted alpha sliding window buffer and updates active
// decode pointers if 'src' has reached 'window_limit'.
static void ShiftWindow8b(VP8LDecoder* const dec, uint8_t* const data,
                          ptrdiff_t window_limit, uint8_t** const src,
                          ptrdiff_t* const src_end_offset,
                          ptrdiff_t* const src_last_offset) {
  const ptrdiff_t shift_pixels =
      ShiftWindow(dec, data, *src - data, window_limit, sizeof(*data));
  if (shift_pixels > 0) {
    *src -= shift_pixels;
    *src_end_offset -= shift_pixels;
    *src_last_offset -= shift_pixels;
  }
}

// Shifts the 32-bit ARGB sliding window buffer and updates active decode
// pointers if 'src' has reached 'window_limit'.
static void ShiftWindow32b(VP8LDecoder* const dec, uint32_t* const data,
                           ptrdiff_t window_limit, uint32_t** const src,
                           uint32_t** const last_cached,
                           ptrdiff_t* const src_end_offset,
                           ptrdiff_t* const src_last_offset) {
  ptrdiff_t shift_pixels;
  if (window_limit <= 0 || *src - data < window_limit) return;
  if (dec->hdr.color_cache_size > 0) {
    VP8LColorCacheInsert(&dec->hdr.color_cache, *last_cached, *src);
    *last_cached = *src;
  }
  shift_pixels =
      ShiftWindow(dec, data, *src - data, window_limit, sizeof(*data));
  if (shift_pixels > 0) {
    *src -= shift_pixels;
    if (dec->hdr.color_cache_size > 0) *last_cached -= shift_pixels;
    *src_end_offset -= shift_pixels;
    *src_last_offset -= shift_pixels;
  }
}

WEBP_NODISCARD static int DecodeAlphaData(VP8LDecoder* const dec,
                                          uint8_t* const data, int width,
                                          int height, int last_row) {
  int ok = 1;
  int row = dec->last_pixel / width;
  int col = dec->last_pixel % width;
  VP8LBitReader* const br = &dec->br;
  VP8LMetadata* const hdr = &dec->hdr;
  const ptrdiff_t window_limit =
      GetWindowLimit(dec, height, /*has_process_func=*/1);
  uint8_t* src = data + (dec->last_pixel - GetWindowOffset(dec));
  // Offsets relative to 'data' (kept as offsets so sliding-window decoding
  // never forms out-of-bounds pointers past 'data').
  ptrdiff_t src_end_offset = GetWindowRowOffset(dec, height);
  ptrdiff_t src_last_offset = GetWindowRowOffset(dec, last_row);
  const int len_code_limit = NUM_LITERAL_CODES + NUM_LENGTH_CODES;
  const int mask = hdr->huffman_mask;
  assert(src - data <= src_end_offset);
  assert(last_row <= height);
  assert(Is8bOptimizable(hdr));

  while (!br->eos && src - data < src_last_offset) {
    uint32_t block_size;
    const HTreeGroup* const htree_group =
        GetHtreeGroupForPos(hdr, col, row, width, &block_size);
    // Beginning of a block or inside a block if we reached it through a
    // backward reference.
    const uint8_t* const block_start = src;
    const uint8_t* const block_end = (mask == ~0 && window_limit == 0)
                                         ? data + src_last_offset
                                         : src + block_size;
    const uint32_t green_mask = htree_group->htree_masks[GREEN];
    const uint32_t dist_mask = htree_group->htree_masks[DIST];
    for (; !br->eos && src < block_end;) {
      int code;
      VP8LFillBitWindow(br);
      code = ReadSymbol(htree_group->htrees[GREEN], green_mask, br);
      if (code < NUM_LITERAL_CODES) {  // Literal
        *src = code;
        ++src;
      } else if (code < len_code_limit) {  // Backward reference
        int dist_code, dist;
        const int length_sym = code - NUM_LITERAL_CODES;
        const int length = GetCopyLength(length_sym, br);
        const int dist_symbol =
            ReadSymbol(htree_group->htrees[DIST], dist_mask, br);
        const ptrdiff_t pos = src - data;
        dist_code = GetCopyDistance(dist_symbol, br);
        dist = PlaneCodeToDistance(width, dist_code);
        if (pos >= (ptrdiff_t)dist &&
            src_end_offset - pos >= (ptrdiff_t)length) {
          CopyBlock8b(src, dist, length);
        } else {
          ok = 0;
          goto End;
        }
        src += length;
      } else {  // Not reached
        ok = 0;
        goto End;
      }
      br->eos = VP8LIsEndOfStream(br);
    }
    col += (int)(src - block_start);
    while (col >= width) {
      col -= width;
      ++row;
      if (row <= last_row &&
          (row % NUM_ARGB_CACHE_ROWS == 0 ||
           (window_limit > 0 && src - data >= window_limit))) {
        ExtractPalettedAlphaRows(dec, row);
        ShiftWindow8b(dec, data, window_limit, &src, &src_end_offset,
                      &src_last_offset);
      }
    }
  }
  // Process the remaining rows corresponding to last row-block.
  ExtractPalettedAlphaRows(dec, row > last_row ? last_row : row);

End:
  br->eos = VP8LIsEndOfStream(br);
  if (!ok || br->eos) {
    return VP8LSetError(
        dec, br->eos ? VP8_STATUS_SUSPENDED : VP8_STATUS_BITSTREAM_ERROR);
  }
  dec->last_pixel = GetAbsoluteOffset(dec, src - data);
  return ok;
}

static void SaveState(VP8LDecoder* const dec, int last_pixel,
                      uint32_t** last_cached, uint32_t* const src) {
  assert(dec->incremental);
  dec->saved_br = dec->br;
  dec->saved_last_pixel = last_pixel;
  if (dec->hdr.color_cache_size > 0) {
    VP8LColorCacheInsert(&dec->hdr.color_cache, *last_cached, src);
    *last_cached = src;
    VP8LColorCacheCopy(&dec->hdr.color_cache, &dec->hdr.saved_color_cache);
  }
}

static void RestoreState(VP8LDecoder* const dec) {
  assert(dec->br.eos);
  assert(dec->saved_last_pixel >= dec->last_row * dec->width);
  dec->status = VP8_STATUS_SUSPENDED;
  dec->br = dec->saved_br;
  dec->last_pixel = dec->saved_last_pixel;
  if (dec->hdr.color_cache_size > 0) {
    VP8LColorCacheCopy(&dec->hdr.saved_color_cache, &dec->hdr.color_cache);
  }
}

#define SYNC_EVERY_N_ROWS 8  // minimum number of rows between check-points

// Decodes the current literal pixel (whose GREEN symbol 'code' <
// NUM_LITERAL_CODES has already been read) and any subsequent literal pixels in
// the current block, advancing *src_ptr past all decoded literal pixels.
// Returns the next non-literal symbol (>= NUM_LITERAL_CODES) if one was read
// before reaching block_end, or 0 if block_end or end-of-stream was reached.
// Uses a local VP8LBitReader copy so the compiler knows *src++ stores cannot
// alias the bit-reader state.
static WEBP_ALWAYS_INLINE int DecodeLiterals(
    const HTreeGroup* WEBP_RESTRICT const htree_group, int code,
    const uint32_t* const block_end, int is_trivial_alpha,
    int use_compact_htrees, VP8LBitReader* WEBP_RESTRICT const br,
    uint32_t** const src_ptr) {
  uint32_t* WEBP_RESTRICT src = *src_ptr;
  vp8l_val_t val = br->val;
  int bit_pos = br->bit_pos;
  int next_code = 0;
  const uint32_t red_mask =
      use_compact_htrees ? htree_group->htree_masks[RED] : HUFFMAN_TABLE_MASK;
  const uint32_t blue_mask =
      use_compact_htrees ? htree_group->htree_masks[BLUE] : HUFFMAN_TABLE_MASK;
  const uint32_t alpha_mask =
      use_compact_htrees ? htree_group->htree_masks[ALPHA] : HUFFMAN_TABLE_MASK;
  const uint32_t green_mask =
      use_compact_htrees ? htree_group->htree_masks[GREEN] : HUFFMAN_TABLE_MASK;
  for (;;) {
    const int red =
        ReadSymbolFast(htree_group->htrees[RED], red_mask, val, &bit_pos);
    int blue;
    uint32_t alpha;
    VP8LFillBitWindowFast(br, &val, &bit_pos);
    blue = ReadSymbolFast(htree_group->htrees[BLUE], blue_mask, val, &bit_pos);
    alpha = is_trivial_alpha
                ? htree_group->literal_arb
                : (uint32_t)ReadSymbolFast(htree_group->htrees[ALPHA],
                                           alpha_mask, val, &bit_pos)
                      << 24;
    if (VP8LIsEndOfStreamFast(br, bit_pos)) break;
    *src++ = alpha | (red << 16) | (code << 8) | blue;
    if (src >= block_end) break;
    // Read the next symbol: if it's another literal (code < 256), stay in
    // this tight loop; otherwise return it so the outer loop handles it.
    VP8LFillBitWindowFast(br, &val, &bit_pos);
    code =
        ReadSymbolFast(htree_group->htrees[GREEN], green_mask, val, &bit_pos);
    if (code >= NUM_LITERAL_CODES) {
      next_code = code;
      break;
    }
  }
  br->val = val;
  br->bit_pos = bit_pos;
  *src_ptr = src;
  return next_code;
}

WEBP_NODISCARD static int DecodeImageData(VP8LDecoder* WEBP_RESTRICT const dec,
                                          uint32_t* WEBP_RESTRICT const data,
                                          int width, int height, int last_row,
                                          ProcessRowsFunc process_func) {
  int row = dec->last_pixel / width;
  VP8LBitReader* WEBP_RESTRICT const br = &dec->br;
  VP8LMetadata* const hdr = &dec->hdr;
  const ptrdiff_t window_limit =
      GetWindowLimit(dec, height, process_func != NULL);
  uint32_t* src = data + (dec->last_pixel - GetWindowOffset(dec));
  uint32_t* last_cached = src;
  const uint32_t* row_start = data + GetWindowRowOffset(dec, row);
  // Offsets relative to 'data' (kept as offsets so sliding-window decoding
  // never forms out-of-bounds pointers past 'data').
  ptrdiff_t src_end_offset = GetWindowRowOffset(dec, height);
  ptrdiff_t src_last_offset = GetWindowRowOffset(dec, last_row);
  ptrdiff_t final_offset;
  const int len_code_limit = NUM_LITERAL_CODES + NUM_LENGTH_CODES;
  const int color_cache_limit = len_code_limit + hdr->color_cache_size;
  int next_sync_row = dec->incremental ? row : 1 << 24;
  VP8LColorCache* const color_cache =
      (hdr->color_cache_size > 0) ? &hdr->color_cache : NULL;
  const int mask = hdr->huffman_mask;
  const int use_compact_htrees =
      (hdr->num_htree_groups > COMPACT_HTREE_GROUPS_THRESHOLD);
  assert(dec->last_row < last_row);
  assert(src_last_offset <= src_end_offset);

  if (src - data < src_last_offset && dec->incremental) {
    SaveState(dec, GetAbsoluteOffset(dec, src - data), &last_cached, src);
    next_sync_row = row + SYNC_EVERY_N_ROWS;
  }

  while (!br->eos && src - data < src_last_offset) {
    const int col = (int)(src - row_start);
    uint32_t block_size;
    const HTreeGroup* const htree_group =
        GetHtreeGroupForPos(hdr, col, row, width, &block_size);
    const uint32_t* const block_end =
        (mask == ~0 && window_limit == 0 && !dec->incremental)
            ? data + src_last_offset
            : src + block_size;
    if (htree_group->is_trivial_code) {
      const uint32_t literal_arb = htree_group->literal_arb;
      // Set the end of the block to literal_arb.
      for (; src < block_end; ++src) {
        *src = literal_arb;
      }
    } else {
      for (; src < block_end;) {
        int code;
        VP8LFillBitWindow(br);
        if (htree_group->packed_table != NULL) {
          code = ReadPackedSymbols(htree_group, block_end, br, &src);
          if (code == 0) {
            if (VP8LIsEndOfStream(br)) goto EndOfLoop;
            break;
          }
        } else {
          const uint32_t green_mask = use_compact_htrees
                                          ? htree_group->htree_masks[GREEN]
                                          : HUFFMAN_TABLE_MASK;
          code = ReadSymbol(htree_group->htrees[GREEN], green_mask, br);
          if (code < NUM_LITERAL_CODES) {  // Literal
            if (htree_group->is_trivial_literal) {
              const uint32_t literal_arb = htree_group->literal_arb;
              const HuffmanCode* const green_htree = htree_group->htrees[GREEN];
              vp8l_val_t val = br->val;
              int bit_pos = br->bit_pos;
              for (;;) {
                if (VP8LIsEndOfStreamFast(br, bit_pos)) {
                  br->val = val;
                  br->bit_pos = bit_pos;
                  goto EndOfLoop;
                }
                *src++ = literal_arb | (code << 8);
                if (src >= block_end) {
                  code = 0;
                  break;
                }
                VP8LFillBitWindowFast(br, &val, &bit_pos);
                code = ReadSymbolFast(green_htree, green_mask, val, &bit_pos);
                if (code >= NUM_LITERAL_CODES) break;
              }
              br->val = val;
              br->bit_pos = bit_pos;
            } else if (!use_compact_htrees) {
              if (htree_group->is_trivial_alpha) {
                code = DecodeLiterals(htree_group, code, block_end,
                                      /*is_trivial_alpha=*/1,
                                      /*use_compact_htrees=*/0, br, &src);
              } else {
                code = DecodeLiterals(htree_group, code, block_end,
                                      /*is_trivial_alpha=*/0,
                                      /*use_compact_htrees=*/0, br, &src);
              }
            } else if (htree_group->is_trivial_alpha) {
              code = DecodeLiterals(htree_group, code, block_end,
                                    /*is_trivial_alpha=*/1,
                                    /*use_compact_htrees=*/1, br, &src);
            } else {
              code = DecodeLiterals(htree_group, code, block_end,
                                    /*is_trivial_alpha=*/0,
                                    /*use_compact_htrees=*/1, br, &src);
            }
            if (code == 0) {
              if (VP8LIsEndOfStream(br)) goto EndOfLoop;
              break;
            }
          }
        }
        if (code < len_code_limit) {  // Backward reference
          int dist_code, dist;
          const int length_sym = code - NUM_LITERAL_CODES;
          const int length = GetCopyLength(length_sym, br);
          const uint32_t dist_mask = use_compact_htrees
                                         ? htree_group->htree_masks[DIST]
                                         : HUFFMAN_TABLE_MASK;
          const int dist_symbol =
              ReadSymbol(htree_group->htrees[DIST], dist_mask, br);
          const ptrdiff_t pos = src - data;
          dist_code = GetCopyDistance(dist_symbol, br);
          dist = PlaneCodeToDistance(width, dist_code);

          if (VP8LIsEndOfStream(br)) goto EndOfLoop;
          if (pos < (ptrdiff_t)dist ||
              src_end_offset - pos < (ptrdiff_t)length) {
            goto Error;
          } else {
            CopyBlock32b(src, dist, length);
          }
          src += length;
        } else if (code < color_cache_limit) {  // Color cache
          const int key = code - len_code_limit;
          assert(color_cache != NULL);
          if (VP8LIsEndOfStream(br)) goto EndOfLoop;
          VP8LColorCacheInsert(color_cache, last_cached, src);
          last_cached = src;
          *src++ = VP8LColorCacheLookup(color_cache, key);
        } else {  // Not reached
          goto Error;
        }
      }
    }
    if (src - row_start >= width) {
      do {
        row_start += width;
        ++row;
        if (process_func != NULL && row <= last_row) {
          process_func(dec, row, /*wait_for_biggest_batch=*/1);
        }
      } while (src - row_start >= width);
      // Because of the check done above (before 'src' was incremented by
      // 'length'), the following holds true.
      assert(src - data <= src_end_offset);
      if (row >= next_sync_row ||
          (dec->incremental && dec->saved_last_pixel < dec->last_row * width)) {
        SaveState(dec, GetAbsoluteOffset(dec, src - data), &last_cached, src);
        next_sync_row = row + SYNC_EVERY_N_ROWS;
      }
      if (window_limit > 0) {
        ShiftWindow32b(dec, data, window_limit, &src, &last_cached,
                       &src_end_offset, &src_last_offset);
        row_start = data + GetWindowRowOffset(dec, row);
      }
    }
  }
EndOfLoop:

  br->eos = VP8LIsEndOfStream(br);
  final_offset = src - data;
  // In incremental decoding:
  // br->eos && final_offset < src_last_offset: if 'br' reached the end of the
  // buffer and 'src_last_offset' has not been reached yet, there is not enough
  // data. 'dec' has to be reset until there is more data.
  // !br->eos && final_offset < src_last_offset: this cannot happen as either
  // the buffer is fully read, or enough has been read to reach
  // 'src_last_offset'.
  // final_offset >= src_last_offset: 'src_last_offset' is reached, all is fine.
  // 'src' can actually go beyond 'src_last_offset' in case the image is cropped
  // and an LZ77 goes further. The buffer might have been enough or there is
  // some left. 'br->eos' does not matter.
  assert(!dec->incremental || (br->eos && final_offset < src_last_offset) ||
         final_offset >= src_last_offset);
  if (dec->incremental && br->eos && final_offset < src_last_offset) {
    RestoreState(dec);
  } else if ((dec->incremental && final_offset >= src_last_offset) ||
             !br->eos) {
    // Process the remaining rows corresponding to last row-block.
    if (process_func != NULL) {
      process_func(dec, row > last_row ? last_row : row,
                   /*wait_for_biggest_batch=*/0);
    }
    dec->status = VP8_STATUS_OK;
    dec->last_pixel = GetAbsoluteOffset(dec, final_offset);
    // If src_end_offset was not reached, the function might be called again
    // (e.g. for incremental or alpha decoding).
    if (final_offset < src_end_offset && color_cache != NULL) {
      VP8LColorCacheInsert(color_cache, last_cached, src);
    }
  } else {
    // if not incremental, and we are past the end of buffer (eos=1), then this
    // is a real bitstream error.
    goto Error;
  }
  return 1;

Error:
  return VP8LSetError(dec, VP8_STATUS_BITSTREAM_ERROR);
}

// -----------------------------------------------------------------------------
// VP8LTransform

static void ClearTransform(VP8LTransform* const transform) {
  WebPSafeFree(transform->data);
  transform->data = NULL;
}

// For security reason, we need to remap the color map to span
// the total possible bundled values, and not just the num_colors.
WEBP_NODISCARD static int ExpandColorMap(int num_colors,
                                         VP8LTransform* const transform) {
  int i;
  const int final_num_colors = 1 << (8 >> transform->bits);
  uint32_t* const new_color_map = (uint32_t*)WebPSafeMalloc(
      (uint64_t)final_num_colors, sizeof(*new_color_map));
  if (new_color_map == NULL) {
    return 0;
  } else {
    uint8_t* const data = (uint8_t*)transform->data;
    uint8_t* const new_data = (uint8_t*)new_color_map;
    new_color_map[0] = transform->data[0];
    for (i = 4; i < 4 * num_colors; ++i) {
      // Equivalent to VP8LAddPixels(), on a byte-basis.
      new_data[i] = (data[i] + new_data[i - 4]) & 0xff;
    }
    for (; i < 4 * final_num_colors; ++i) {
      new_data[i] = 0;  // black tail.
    }
    WebPSafeFree(transform->data);
    transform->data = new_color_map;
  }
  return 1;
}

// Only 'xsize' can be modified (by COLOR_INDEXING_TRANSFORM).
WEBP_NODISCARD static int ReadTransform(int* const xsize, int ysize,
                                        VP8LDecoder* const dec) {
  int ok = 1;
  VP8LBitReader* const br = &dec->br;
  VP8LTransform* transform = &dec->transforms[dec->next_transform];
  const VP8LImageTransformType type =
      (VP8LImageTransformType)VP8LReadBits(br, 2);

  // Each transform type can only be present once in the stream.
  if (dec->transforms_seen & (1U << type)) {
    return 0;  // Already there, let's not accept the second same transform.
  }
  dec->transforms_seen |= (1U << type);

  transform->type = type;
  transform->xsize = *xsize;
  transform->ysize = ysize;
  transform->data = NULL;
  ++dec->next_transform;
  assert(dec->next_transform <= NUM_TRANSFORMS);

  switch (type) {
    case PREDICTOR_TRANSFORM:
    case CROSS_COLOR_TRANSFORM:
      transform->bits =
          MIN_TRANSFORM_BITS + VP8LReadBits(br, NUM_TRANSFORM_BITS);
      ok = DecodeImageStream(
          VP8LSubSampleSize(transform->xsize, transform->bits),
          VP8LSubSampleSize(transform->ysize, transform->bits),
          /*is_level0=*/0, dec, &transform->data);
      break;
    case COLOR_INDEXING_TRANSFORM: {
      const int num_colors = VP8LReadBits(br, 8) + 1;
      const int bits = (num_colors > 16)  ? 0
                       : (num_colors > 4) ? 1
                       : (num_colors > 2) ? 2
                                          : 3;
      *xsize = VP8LSubSampleSize(transform->xsize, bits);
      transform->bits = bits;
      ok = DecodeImageStream(num_colors, /*ysize=*/1, /*is_level0=*/0, dec,
                             &transform->data);
      if (ok && !ExpandColorMap(num_colors, transform)) {
        return VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
      }
      break;
    }
    case SUBTRACT_GREEN_TRANSFORM:
      break;
    default:
      assert(0);  // can't happen
      break;
  }

  return ok;
}

// -----------------------------------------------------------------------------
// VP8LMetadata

static void InitMetadata(VP8LMetadata* const hdr) {
  assert(hdr != NULL);
  WEBP_UNSAFE_MEMSET(hdr, 0, sizeof(*hdr));
}

static void ClearMetadata(VP8LMetadata* const hdr) {
  assert(hdr != NULL);

  WebPSafeFree(hdr->huffman_image);
  VP8LHuffmanTablesDeallocate(&hdr->huffman_tables);
  VP8LHtreeGroupsFree(hdr->htree_groups);
  VP8LColorCacheClear(&hdr->color_cache);
  VP8LColorCacheClear(&hdr->saved_color_cache);
  InitMetadata(hdr);
}

// -----------------------------------------------------------------------------
// VP8LDecoder

VP8LDecoder* VP8LNew(void) {
  VP8LDecoder* const dec = (VP8LDecoder*)WebPSafeCalloc(1ULL, sizeof(*dec));
  if (dec == NULL) return NULL;
  dec->status = VP8_STATUS_OK;
  dec->state = READ_DIM;

  VP8LDspInit();  // Init critical function pointers.

  return dec;
}

// Frees dec->pixels along with the sub-slice pointers derived from it, to
// prevent dangling references.
static void ClearInternalBuffers(VP8LDecoder* const dec) {
  WebPSafeFree(dec->pixels);
  dec->pixels = NULL;
  dec->argb_cache = NULL;
  dec->argb_cache_size = 0;
  dec->accumulated_rgb_pixels = NULL;
  dec->accumulated_rgb_pixels_size = 0;
  dec->num_window_rows = 0;
  dec->window_start_row = 0;
}

// Resets the decoder in its initial state, reclaiming memory.
// Preserves the dec->status value.
static void VP8LClear(VP8LDecoder* const dec) {
  int i;
  if (dec == NULL) return;
  ClearMetadata(&dec->hdr);

  ClearInternalBuffers(dec);
  for (i = 0; i < dec->next_transform; ++i) {
    ClearTransform(&dec->transforms[i]);
  }
  dec->next_transform = 0;
  dec->transforms_seen = 0;

  if (dec->rescaler != NULL) {
    WebPSafeFree(dec->rescaler->dst);
    WebPSafeFree(dec->rescaler);
    dec->rescaler = NULL;
  }
  WebPSafeFree(dec->rescaler_memory);
  dec->rescaler_memory = NULL;

  dec->output = NULL;  // leave no trace behind
}

void VP8LDelete(VP8LDecoder* const dec) {
  if (dec != NULL) {
    VP8LClear(dec);
    WebPSafeFree(dec);
  }
}

static void UpdateDecoder(VP8LDecoder* const dec, int width, int height) {
  VP8LMetadata* const hdr = &dec->hdr;
  const int num_bits = hdr->huffman_subsample_bits;
  dec->width = width;
  dec->height = height;

  hdr->huffman_xsize = VP8LSubSampleSize(width, num_bits);
  hdr->huffman_mask = (num_bits == 0) ? ~0 : (1 << num_bits) - 1;
}

WEBP_NODISCARD static int DecodeImageStream(int xsize, int ysize, int is_level0,
                                            VP8LDecoder* const dec,
                                            uint32_t** const decoded_data) {
  int ok = 1;
  int transform_xsize = xsize;
  int transform_ysize = ysize;
  VP8LBitReader* const br = &dec->br;
  VP8LMetadata* const hdr = &dec->hdr;
  uint32_t* data = NULL;
  int color_cache_bits = 0;

  // Read the transforms (may recurse).
  if (is_level0) {
    while (ok && VP8LReadBits(br, 1)) {
      ok = ReadTransform(&transform_xsize, transform_ysize, dec);
    }
  }

  // Color cache
  if (ok && VP8LReadBits(br, 1)) {
    color_cache_bits = VP8LReadBits(br, 4);
    ok = (color_cache_bits >= 1 && color_cache_bits <= MAX_CACHE_BITS);
    if (!ok) {
      VP8LSetError(dec, VP8_STATUS_BITSTREAM_ERROR);
      goto End;
    }
  }

  // Read the Huffman codes (may recurse).
  ok = ok && ReadHuffmanCodes(dec, transform_xsize, transform_ysize,
                              color_cache_bits, is_level0);
  if (!ok) {
    VP8LSetError(dec, VP8_STATUS_BITSTREAM_ERROR);
    goto End;
  }

  // Finish setting up the color-cache
  if (color_cache_bits > 0) {
    hdr->color_cache_size = 1 << color_cache_bits;
    if (!VP8LColorCacheInit(&hdr->color_cache, color_cache_bits)) {
      ok = VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
      goto End;
    }
  } else {
    hdr->color_cache_size = 0;
  }
  UpdateDecoder(dec, transform_xsize, transform_ysize);

  if (is_level0) {  // level 0 complete
    dec->state = READ_HDR;
    goto End;
  }

  {
    const uint64_t total_size = (uint64_t)transform_xsize * transform_ysize;
    data = (uint32_t*)WebPSafeMalloc(total_size, sizeof(*data));
    if (data == NULL) {
      ok = VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
      goto End;
    }
  }

  // Use the Huffman trees to decode the LZ77 encoded data.
  ok = DecodeImageData(dec, data, transform_xsize, transform_ysize,
                       transform_ysize, NULL);
  ok = ok && !br->eos;

End:
  if (!ok) {
    WebPSafeFree(data);
    ClearMetadata(hdr);
  } else {
    if (decoded_data != NULL) {
      *decoded_data = data;
    } else {
      // We allocate image data in this function only for transforms. At level 0
      // (that is: not the transforms), we shouldn't have allocated anything.
      assert(data == NULL);
      assert(is_level0);
    }
    dec->last_pixel = 0;  // Reset for future DECODE_DATA_FUNC() calls.
    if (!is_level0) ClearMetadata(hdr);  // Clean up temporary data behind.
  }
  return ok;
}

//------------------------------------------------------------------------------
// Allocate internal buffers dec->pixels and dec->argb_cache.
WEBP_NODISCARD static int AllocateInternalBuffers32b(VP8LDecoder* const dec,
                                                     int final_width) {
  const int num_window_rows = GetWindowRows(dec->width, dec->height);
  const uint64_t num_pixels = (uint64_t)dec->width * num_window_rows;
  // Scratch buffer corresponding to top-prediction row for transforming the
  // first row in the row-blocks. Not needed for paletted alpha.
  const uint64_t cache_top_pixels = final_width;
  // Scratch buffer for temporary BGRA storage. Not needed for paletted alpha.
  const uint64_t cache_pixels = (uint64_t)final_width * NUM_ARGB_CACHE_ROWS;
  // Scratch buffer to accumulate RGBA values (hence 4*) for YUV conversion.
  uint64_t accumulated_rgb_pixels = 0;
  size_t accumulated_rgb_count = 0;
  uint64_t total_num_pixels;
  if (dec->output != NULL && !WebPIsRGBMode(dec->output->colorspace)) {
    const int uv_width = (dec->io->crop_right - dec->io->crop_left + 1) >> 1;
    accumulated_rgb_count = (size_t)4 * (size_t)uv_width;
    accumulated_rgb_pixels = accumulated_rgb_count *
                             sizeof(*dec->accumulated_rgb_pixels) /
                             sizeof(uint32_t);
  }
  total_num_pixels =
      num_pixels + cache_top_pixels + cache_pixels + accumulated_rgb_pixels;
  assert(dec->width <= final_width);
  dec->pixels = (uint32_t*)WebPSafeMalloc(total_num_pixels, sizeof(uint32_t));
  if (dec->pixels == NULL) {
    ClearInternalBuffers(dec);
    return VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
  }
  dec->num_window_rows = num_window_rows;
  dec->window_start_row = 0;
  dec->argb_cache = WEBP_UNSAFE_FORGE_BIDI_INDEXABLE(
      uint32_t*, dec->pixels + num_pixels + cache_top_pixels,
      (size_t)cache_pixels * sizeof(*dec->argb_cache));
  dec->argb_cache_size = (size_t)cache_pixels;
  dec->accumulated_rgb_pixels =
      accumulated_rgb_count == 0
          ? NULL
          : WEBP_UNSAFE_FORGE_BIDI_INDEXABLE(
                uint16_t*,
                (uint16_t*)(dec->pixels + num_pixels + cache_top_pixels +
                            cache_pixels),
                accumulated_rgb_count * sizeof(*dec->accumulated_rgb_pixels));
  dec->accumulated_rgb_pixels_size = accumulated_rgb_count;

  return 1;
}

WEBP_NODISCARD static int AllocateInternalBuffers8b(VP8LDecoder* const dec) {
  const int num_window_rows = GetWindowRows(dec->width, dec->height);
  const uint64_t total_num_pixels = (uint64_t)dec->width * num_window_rows;
  ClearInternalBuffers(dec);
  dec->pixels = (uint32_t*)WebPSafeMalloc(total_num_pixels, sizeof(uint8_t));
  if (dec->pixels == NULL) {
    return VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
  }
  dec->num_window_rows = num_window_rows;
  dec->window_start_row = 0;
  return 1;
}

//------------------------------------------------------------------------------

// Special row-processing that only stores the alpha data.
static void ExtractAlphaRows(VP8LDecoder* const dec, int last_row,
                             int wait_for_biggest_batch) {
  int cur_row = dec->last_row;
  int num_rows = last_row - cur_row;
  const uint32_t* in = dec->pixels + GetWindowRowOffset(dec, cur_row);

  if (wait_for_biggest_batch && last_row % NUM_ARGB_CACHE_ROWS != 0) {
    return;
  }
  assert(last_row <= dec->io->crop_bottom);
  while (num_rows > 0) {
    const int num_rows_to_process =
        (num_rows > NUM_ARGB_CACHE_ROWS) ? NUM_ARGB_CACHE_ROWS : num_rows;
    // Extract alpha (which is stored in the green plane).
    ALPHDecoder* const alph_dec = (ALPHDecoder*)dec->io->opaque;
    uint8_t* WEBP_BIDI_INDEXABLE const output = alph_dec->output;
    const int width = dec->io->width;  // the final width (!= dec->width)
    const int cache_pixs = width * num_rows_to_process;
    uint8_t* WEBP_BIDI_INDEXABLE dst;
    const uint32_t* const src = dec->argb_cache;
    WebPShiftAlphaWindow(alph_dec, cur_row, cur_row + num_rows_to_process);
    dst = output + GetAlphaWindowRowOffset(alph_dec, cur_row);
    ApplyInverseTransforms(dec, cur_row, num_rows_to_process, in);
    ALPHCheckBufferBounds(dst, (size_t)cache_pixs);
    WebPExtractGreen(src, dst, cache_pixs);
    AlphaApplyFilter(alph_dec, cur_row, cur_row + num_rows_to_process, dst,
                     width);
    num_rows -= num_rows_to_process;
    in += num_rows_to_process * dec->width;
    cur_row += num_rows_to_process;
  }
  assert(cur_row == last_row);
  dec->last_row = dec->last_out_row = last_row;
}

VP8StatusCode VP8LDecodeAlphaHeader(
    ALPHDecoder* const alph_dec,
    const uint8_t* const WEBP_COUNTED_BY(data_size) data, size_t data_size) {
  VP8StatusCode status;
  int ok = 0;
  VP8LDecoder* dec = VP8LNew();

  if (dec == NULL) return VP8_STATUS_OUT_OF_MEMORY;

  assert(alph_dec != NULL);

  dec->width = alph_dec->width;
  dec->height = alph_dec->height;
  dec->io = &alph_dec->io;
  dec->io->opaque = alph_dec;
  dec->io->width = alph_dec->width;
  dec->io->height = alph_dec->height;

  dec->status = VP8_STATUS_OK;
  VP8LInitBitReader(&dec->br, data, data_size);

  if (!DecodeImageStream(alph_dec->width, alph_dec->height, /*is_level0=*/1,
                         dec, /*decoded_data=*/NULL)) {
    goto Err;
  }

  // Special case: if alpha data uses only the color indexing transform and
  // doesn't use color cache (a frequent case), we will use DecodeAlphaData()
  // method that only needs allocation of 1 byte per pixel (alpha channel).
  if (dec->next_transform == 1 &&
      dec->transforms[0].type == COLOR_INDEXING_TRANSFORM &&
      Is8bOptimizable(&dec->hdr)) {
    alph_dec->use_8b_decode = 1;
    ok = AllocateInternalBuffers8b(dec);
  } else {
    // Allocate internal buffers (note that dec->width may have changed here).
    alph_dec->use_8b_decode = 0;
    ok = AllocateInternalBuffers32b(dec, alph_dec->width);
  }

  if (!ok) goto Err;

  // Only set here, once we are sure it is valid (to avoid thread races).
  alph_dec->vp8l_dec = dec;
  return VP8_STATUS_OK;

Err:
  // The whole ALPH chunk is available, so SUSPENDED means a truncated stream.
  status = (dec->status == VP8_STATUS_SUSPENDED) ? VP8_STATUS_BITSTREAM_ERROR
                                                 : dec->status;
  VP8LDelete(dec);
  return status;
}

int VP8LDecodeAlphaImageStream(ALPHDecoder* const alph_dec, int last_row) {
  VP8LDecoder* const dec = alph_dec->vp8l_dec;
  assert(dec != NULL);
  assert(last_row <= dec->height);

  if (dec->last_row >= last_row) {
    return 1;  // done
  }

  if (!alph_dec->use_8b_decode) WebPInitAlphaProcessing();

  // Decode (with special row processing).
  return alph_dec->use_8b_decode
             ? DecodeAlphaData(dec, (uint8_t*)dec->pixels, dec->width,
                               dec->height, last_row)
             : DecodeImageData(dec, dec->pixels, dec->width, dec->height,
                               last_row, ExtractAlphaRows);
}

//------------------------------------------------------------------------------

int VP8LDecodeHeader(VP8LDecoder* const dec, VP8Io* const io) {
  int width, height, has_alpha;

  if (dec == NULL) return 0;
  if (io == NULL) {
    return VP8LSetError(dec, VP8_STATUS_INVALID_PARAM);
  }

  dec->io = io;
  dec->status = VP8_STATUS_OK;
  dec->min_header_size = 0;
  {
    const uint8_t* WEBP_BIDI_INDEXABLE const bounded_data =
        WEBP_UNSAFE_FORGE_BIDI_INDEXABLE(const uint8_t*, io->data,
                                         io->data_size);
    VP8LInitBitReader(&dec->br, bounded_data, io->data_size);
  }
  if (!ReadImageInfo(&dec->br, &width, &height, &has_alpha)) {
    VP8LSetError(dec, VP8_STATUS_BITSTREAM_ERROR);
    goto Error;
  }
  dec->state = READ_DIM;
  io->width = width;
  io->height = height;

  if (!DecodeImageStream(width, height, /*is_level0=*/1, dec,
                         /*decoded_data=*/NULL)) {
    goto Error;
  }
  return 1;

Error:
  VP8LClear(dec);
  assert(dec->status != VP8_STATUS_OK);
  return 0;
}

int VP8LDecodeImage(VP8LDecoder* const dec) {
  VP8Io* io = NULL;
  WebPDecParams* params = NULL;

  if (dec == NULL) return 0;

  assert(dec->hdr.huffman_tables.root.start != NULL);
  assert(dec->hdr.htree_groups != NULL);
  assert(dec->hdr.num_htree_groups > 0);

  io = dec->io;
  assert(io != NULL);
  params = (WebPDecParams*)io->opaque;
  assert(params != NULL);

  // Initialization.
  if (dec->state != READ_DATA) {
    dec->output = params->output;
    assert(dec->output != NULL);

    if (!WebPIoInitFromOptions(params->options, io, MODE_BGRA)) {
      VP8LSetError(dec, VP8_STATUS_INVALID_PARAM);
      goto Err;
    }

    if (!AllocateInternalBuffers32b(dec, io->width)) goto Err;

#if !defined(WEBP_REDUCE_SIZE)
    if (io->use_scaling && !AllocateAndInitRescaler(dec, io)) goto Err;
#else
    if (io->use_scaling) {
      VP8LSetError(dec, VP8_STATUS_INVALID_PARAM);
      goto Err;
    }
#endif
    if (io->use_scaling || WebPIsPremultipliedMode(dec->output->colorspace)) {
      // need the alpha-multiply functions for premultiplied output or rescaling
      WebPInitAlphaProcessing();
    }

    if (!WebPIsRGBMode(dec->output->colorspace)) {
      WebPInitConvertARGBToYUV();
      if (WebPIsAlphaMode(dec->output->colorspace) &&
          dec->output->u.YUVA.a != NULL) {
        WebPInitAlphaProcessing();
      }
    }
    if (dec->incremental) {
      if (dec->hdr.color_cache_size > 0 &&
          dec->hdr.saved_color_cache.colors == NULL) {
        if (!VP8LColorCacheInit(&dec->hdr.saved_color_cache,
                                dec->hdr.color_cache.hash_bits)) {
          VP8LSetError(dec, VP8_STATUS_OUT_OF_MEMORY);
          goto Err;
        }
      }
    }
    dec->state = READ_DATA;
  }

  // Decode.
  if (!DecodeImageData(dec, dec->pixels, dec->width, dec->height,
                       io->crop_bottom, ProcessRows)) {
    goto Err;
  }

  params->last_y = dec->last_out_row;
  return 1;

Err:
  VP8LClear(dec);
  assert(dec->status != VP8_STATUS_OK);
  return 0;
}

//------------------------------------------------------------------------------
