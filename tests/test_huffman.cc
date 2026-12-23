// Copyright 2012 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: urvang@google.com (Urvang Joshi)
//
//  Test Huffman utility.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

#include "gtest/gtest.h"
#include "src/dec/vp8li_dec.h"
#include "src/utils/bit_reader_utils.h"
#include "src/utils/huffman_utils.h"
#include "src/webp/decode.h"
#include "src/webp/format_constants.h"

using std::vector;

namespace {
// Some Huffman code lengths and corresponding Huffman codes for testing.
const int code_lengths1[] = {0, 2, 0, 2, 0, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, 0, 0, 0, 0, 1};
const int code_lengths2[] = {0, 0, 3, 4, 3, 3, 0, 2, 3, 0,
                             0, 0, 0, 0, 0, 0, 4, 0, 3};
const int code_lengths_invalid[] = {
    0, 2, 0, 0, 1  // One symbol of code length '1' & one of code length '2'
                   // do not create an optimal Huffman tree.
                   // Encoder should have created a tree where both these code
                   // lengths were '1'.
};
// Code lengths histograms for each alphabet (to test Huffman tables bounds)
const int code_lengths_hist_rba[] = {0, 1, 1,   0, 0, 0, 0, 0,
                                     0, 7, 241, 1, 1, 1, 1, 2};
const int code_lengths_hist_dist[] = {0, 1, 1, 1, 1,  1, 1, 0,
                                      0, 3, 1, 9, 17, 1, 1, 2};

}  //  namespace

namespace {
void DoBuildTableTest(const int* const code_lengths, size_t num_symbols,
                      int expected_result) {
  // VPL8BuildHuffmanTable returns size of built table and 0 in case of error,
  // so we check only whether it succeeded or not.
  HuffmanTables table;
  ASSERT_GT(VP8LHuffmanTablesAllocate(6000, &table), 0);
  const int result = VP8LBuildHuffmanTable(&table, HUFFMAN_TABLE_BITS,
                                           code_lengths, num_symbols);
  EXPECT_EQ(expected_result, result);
  VP8LHuffmanTablesDeallocate(&table);
}

// Helper function to convert code lengths histogram into code lengths for each
// symbol. It assumes that code_lengths array is big enough.
static void CodeLengthsHistToLengths(const int code_lengths_hist[],
                                     int code_lengths[]) {
  int symbol = 0;
  for (int i = 1; i <= MAX_ALLOWED_CODE_LENGTH; ++i) {
    for (int j = 0; j < code_lengths_hist[i]; ++j) {
      code_lengths[symbol] = i;
      ++symbol;
    }
  }
}

void DoTablesBoundsTest(const int green_code_lengths_hist[],
                        int expected_result) {
  vector<int> code_lengths(3000);
  HuffmanTables table;
  ASSERT_GT(VP8LHuffmanTablesAllocate(6000, &table), 0);
  HuffmanCode* p = table.root.start;
  int num_green_symbols = 0;

  // Compute green alphabet size
  for (int i = 0; i <= MAX_ALLOWED_CODE_LENGTH; ++i) {
    num_green_symbols += green_code_lengths_hist[i];
  }

  // Construct RBA code lengths table from histogram
  CodeLengthsHistToLengths(code_lengths_hist_rba, code_lengths.data());
  // Build red, blue and alpha tables
  p += VP8LBuildHuffmanTable(&table, HUFFMAN_TABLE_BITS, code_lengths.data(),
                             NUM_LITERAL_CODES);
  p += VP8LBuildHuffmanTable(&table, HUFFMAN_TABLE_BITS, code_lengths.data(),
                             NUM_LITERAL_CODES);
  p += VP8LBuildHuffmanTable(&table, HUFFMAN_TABLE_BITS, code_lengths.data(),
                             NUM_LITERAL_CODES);

  // Construct distance code lengths table from histogram
  CodeLengthsHistToLengths(code_lengths_hist_dist, code_lengths.data());
  // Distance table
  p += VP8LBuildHuffmanTable(&table, HUFFMAN_TABLE_BITS, code_lengths.data(),
                             NUM_DISTANCE_CODES);
  if (green_code_lengths_hist != NULL) {
    // Construct green code lengths table from histogram
    CodeLengthsHistToLengths(green_code_lengths_hist, code_lengths.data());
    // Green table
    p += VP8LBuildHuffmanTable(&table, HUFFMAN_TABLE_BITS, code_lengths.data(),
                               num_green_symbols);
  }
  EXPECT_EQ(p - table.root.start, expected_result);
  VP8LHuffmanTablesDeallocate(&table);
}

}  //  namespace

TEST(Huffman, BuildTable) {
  // Normal case: test 1.
  DoBuildTableTest(code_lengths1, std::size(code_lengths1), 256);
  // Normal case: test 2.
  DoBuildTableTest(code_lengths2, std::size(code_lengths2), 256);
  // Trivial case (num_symbols == 0). Should be invalid.
  const int code_lengths_zero_symbs[] = {0, 0, 0, 0};
  DoBuildTableTest(code_lengths_zero_symbs, std::size(code_lengths_zero_symbs),
                   0);
  // Trivial case (num_symbols == 1).
  const int code_lengths_one_symb[] = {0, 0, 1, 0};
  DoBuildTableTest(code_lengths_one_symb, std::size(code_lengths_one_symb),
                   256);
  // Failure case: there can't be more than two Huffman codes with
  // code length == 1.
  const int code_lengths3[] = {1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 4};
  DoBuildTableTest(code_lengths3, std::size(code_lengths3), 0);
  // Failure case: one of the code lengths is more than max allowed code length.
  const int code_lengths4[] = {0, 2, 0, 16, 0, 0, 0, 0, 0, 0,
                               0, 0, 0, 0,  0, 0, 0, 0, 1};
  DoBuildTableTest(code_lengths4, std::size(code_lengths4), 0);
  // Failure case: tree is not full after building the tree.
  DoBuildTableTest(code_lengths_invalid, std::size(code_lengths_invalid), 0);
}

TEST(Huffman, TablesBounds) {
  // Huffman tables bounds, the same as in vp8l.c.
  const int table_size[12] = {2954, 2956, 2958, 2962, 2970, 2986,
                              3018, 3082, 3212, 3468, 3980, 5004};
  // Green code lengths histograms for each color cache size to produce
  // lookup arrays of maximum possible size.
  const int green_code_lengths_hist[][16] = {
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 229, 41, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 233, 41, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 225, 49, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 221, 57, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 213, 73, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 197, 105, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 165, 169, 1, 1, 1, 2},
      {0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 101, 297, 1, 1, 1, 2},
      {0, 0, 0, 0, 0, 0, 0, 0, 0, 493, 37, 1, 1, 1, 1, 2},
      {0, 0, 0, 0, 0, 0, 0, 0, 0, 237, 549, 1, 1, 1, 1, 2},
      {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 745, 553, 1, 1, 1, 2},
      {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1761, 561, 1, 1, 2}};
  for (int i = 0; i < 12; ++i) {
    DoTablesBoundsTest(green_code_lengths_hist[i], table_size[i]);
  }
}

namespace {

// Writes values LSB first, as read by VP8LReadBits().
class LosslessBitWriter {
 public:
  void Put(uint32_t value, int num_bits) {
    for (int i = 0; i < num_bits; ++i) {
      if (num_bits_ % 8 == 0) bytes_.push_back(0);
      if ((value >> i) & 1) bytes_.back() |= 1 << (num_bits_ % 8);
      ++num_bits_;
    }
  }
  // Simple code with a single 1-bit symbol (0 or 1), costing 4 bits.
  void PutSimple1BitCode(int symbol) {
    Put(1, 1);       // simple_code
    Put(0, 1);       // num_symbols - 1
    Put(0, 1);       // first_symbol_len_code: 1 bit
    Put(symbol, 1);  // 1-bit symbol
  }
  // Simple code with a single 8-bit symbol.
  void PutSimpleCode(int symbol) {
    Put(1, 1);  // simple_code
    Put(0, 1);  // num_symbols - 1
    Put(1, 1);  // first_symbol_len_code: 8 bits
    Put(symbol, 8);
  }
  // Simple code with two 8-bit symbols.
  void PutSimple2Code(int symbol0, int symbol1) {
    Put(1, 1);  // simple_code
    Put(1, 1);  // num_symbols - 1 = 1 (2 symbols)
    Put(1, 1);  // first_symbol_len_code: 8 bits
    Put(symbol0, 8);
    Put(symbol1, 8);
  }
  // Normal code with 8 symbols of length 3 chosen from [0, 16) via bitmask
  // 'mask' (which must have popcount == 8).
  void Put3BitNormalCode(uint16_t mask) {
    Put(0, 1);   // simple_code = 0
    Put(2, 4);   // num_codes = 6: {17, 18, 0, 1, 2, 3}
    Put(0, 3);   // code 17
    Put(0, 3);   // code 18
    Put(1, 3);   // code 0 -> length 1 (bit 0)
    Put(0, 3);   // code 1
    Put(0, 3);   // code 2
    Put(1, 3);   // code 3 -> length 1 (bit 1)
    Put(1, 1);   // use_length = 1
    Put(1, 3);   // length_nbits = 4
    Put(14, 4);  // max_symbol = 16
    for (int i = 0; i < 16; ++i) {
      Put((mask >> i) & 1, 1);
    }
  }
  // Normal code whose code length code has two 1-bit codes: '0' for the
  // literal length 1 and '1' for code 18 (repeat zero 11 to 138 times). The
  // code lengths are two 1s followed by repeated zeros of the given counts.
  void PutCodeLengthsWithZeroRuns(const vector<int>& zero_runs) {
    Put(0, 1);  // simple_code
    Put(0, 4);  // num_codes - 4: lengths of codes 17, 18, 0 and 1 follow
    Put(0, 3);  // code 17
    Put(1, 3);  // code 18
    Put(0, 3);  // code 0
    Put(1, 3);  // code 1
    Put(0, 1);  // no max_symbol
    Put(0, 1);  // length 1
    Put(0, 1);  // length 1
    for (const int run : zero_runs) {
      Put(1, 1);  // code 18
      Put(run - 11, 7);
    }
  }
  vector<uint8_t> Finish() {
    // Padding so that the bit reader does not reach the end of the stream.
    for (int i = 0; i < 8; ++i) bytes_.push_back(0);
    return bytes_;
  }

 private:
  vector<uint8_t> bytes_;
  int num_bits_ = 0;
};

// Calls ReadHuffmanCodesHelper() on 'data' without a color cache and returns
// its result and status.
int RunReadHuffmanCodesHelper(const vector<uint8_t>& data, int num_htree_groups,
                              int num_htree_groups_max, const int* mapping,
                              VP8StatusCode* const status) {
  VP8LDecoder* const dec = VP8LNew();
  *status = VP8_STATUS_OUT_OF_MEMORY;
  if (dec == nullptr) return -1;
  VP8LInitBitReader(&dec->br, data.data(), data.size());
  HuffmanTables huffman_tables;
  memset(&huffman_tables, 0, sizeof(huffman_tables));
  HTreeGroup* htree_groups = nullptr;
  const int ok = ReadHuffmanCodesHelper(
      /*color_cache_bits=*/0, num_htree_groups, num_htree_groups_max, mapping,
      dec, &huffman_tables, &htree_groups);
  *status = dec->status;
  VP8LHtreeGroupsFree(htree_groups);
  VP8LHuffmanTablesDeallocate(&huffman_tables);
  VP8LDelete(dec);
  return ok;
}

// The five codes of a group are, in order: green, red, blue, alpha, distance.
TEST(Huffman, ReadSimpleCodes) {
  LosslessBitWriter bw;
  for (int i = 0; i < 4; ++i) bw.PutSimpleCode(255);
  bw.PutSimpleCode(NUM_DISTANCE_CODES - 1);
  VP8StatusCode status;
  EXPECT_EQ(RunReadHuffmanCodesHelper(bw.Finish(), 1, 1, nullptr, &status), 1);
  EXPECT_EQ(status, VP8_STATUS_OK);
}

// A simple code can store a symbol up to 255, above the size of the distance
// alphabet. The code lengths buffer is large enough for it, and the code is
// rejected as it has no symbol within the alphabet.
TEST(Huffman, ReadSimpleCodeSymbolAboveAlphabetSize) {
  LosslessBitWriter bw;
  for (int i = 0; i < 4; ++i) bw.PutSimpleCode(0);
  bw.PutSimpleCode(255);
  VP8StatusCode status;
  EXPECT_EQ(RunReadHuffmanCodesHelper(bw.Finish(), 1, 1, nullptr, &status), 0);
  EXPECT_EQ(status, VP8_STATUS_BITSTREAM_ERROR);
}

// The code lengths of the green code (280 symbols without color cache) are
// filled exactly, then by one run past the end of the alphabet.
TEST(Huffman, ReadCodeLengthsRepeatBounds) {
  const int kGreenAlphabetSize = NUM_LITERAL_CODES + NUM_LENGTH_CODES;
  ASSERT_EQ(2 + 138 + 129 + 11, kGreenAlphabetSize);
  {
    LosslessBitWriter bw;
    bw.PutCodeLengthsWithZeroRuns({138, 129, 11});
    for (int i = 0; i < 4; ++i) bw.PutSimpleCode(0);
    VP8StatusCode status;
    EXPECT_EQ(RunReadHuffmanCodesHelper(bw.Finish(), 1, 1, nullptr, &status),
              1);
    EXPECT_EQ(status, VP8_STATUS_OK);
  }
  {
    LosslessBitWriter bw;
    bw.PutCodeLengthsWithZeroRuns({138, 129, 12});
    for (int i = 0; i < 4; ++i) bw.PutSimpleCode(0);
    VP8StatusCode status;
    EXPECT_EQ(RunReadHuffmanCodesHelper(bw.Finish(), 1, 1, nullptr, &status),
              0);
    EXPECT_EQ(status, VP8_STATUS_BITSTREAM_ERROR);
  }
}

// With a mapping, the groups mapped to -1 are read but not stored.
TEST(Huffman, ReadCodesWithMapping) {
  const int mapping[3] = {-1, 0, -1};
  LosslessBitWriter bw;
  for (int i = 0; i < 3 * HUFFMAN_CODES_PER_META_CODE; ++i) {
    bw.PutSimpleCode(i % HUFFMAN_CODES_PER_META_CODE == 4 ? 0 : 255);
  }
  VP8StatusCode status;
  EXPECT_EQ(RunReadHuffmanCodesHelper(bw.Finish(), 1, 3, mapping, &status), 1);
  EXPECT_EQ(status, VP8_STATUS_OK);
}

static_assert(sizeof(HTreeGroup) <= (sizeof(void*) == 8 ? 64 : 36),
              "HTreeGroup should remain within 64 bytes (64-bit) / 36 bytes "
              "(32-bit)");

// In compact mode (>200 groups), shallow trees (1-symbol, 2-symbol, and 3-bit
// normal codes) use compact root tables sized to their max code length rather
// than 256-entry root tables.
TEST(Huffman, ReadManyGroupsCompactRootTables) {
  constexpr int kNumGroups = 512;
  LosslessBitWriter bw;
  for (int g = 0; g < kNumGroups; ++g) {
    // 2-symbol GREEN (root_bits = 1, 2 entries), 3-bit normal RED/BLUE
    // (root_bits = 3, 8 entries each), and 1-symbol ALPHA/DIST (root_bits = 1,
    // 2 entries each). max_bits = 1 + 3 + 3 + 0 = 7 >= HUFFMAN_PACKED_BITS, so
    // packed_table is not built.
    bw.PutSimple2Code(0, 1);
    bw.Put3BitNormalCode(0x00ff);
    bw.Put3BitNormalCode(0x00ff);
    bw.PutSimple1BitCode(g & 1);
    bw.PutSimple1BitCode(0);
  }
  const vector<uint8_t> data = bw.Finish();

  VP8LDecoder* const dec = VP8LNew();
  ASSERT_NE(dec, nullptr);
  VP8LInitBitReader(&dec->br, data.data(), data.size());
  HuffmanTables huffman_tables;
  memset(&huffman_tables, 0, sizeof(huffman_tables));
  HTreeGroup* htree_groups = nullptr;
  EXPECT_EQ(ReadHuffmanCodesHelper(/*color_cache_bits=*/0, kNumGroups,
                                   kNumGroups, /*mapping=*/nullptr, dec,
                                   &huffman_tables, &htree_groups),
            1);
  EXPECT_EQ(dec->status, VP8_STATUS_OK);
  ASSERT_NE(htree_groups, nullptr);
  EXPECT_EQ(htree_groups[0].htree_masks[0], 1);
  EXPECT_EQ(htree_groups[0].htree_masks[1], 7);
  EXPECT_EQ(htree_groups[0].htree_masks[2], 7);
  EXPECT_EQ(htree_groups[0].htree_masks[3], 1);
  EXPECT_EQ(htree_groups[0].htree_masks[4], 1);
  EXPECT_EQ(htree_groups[0].packed_table, nullptr);

  size_t total_hcodes_used = 0;
  for (const HuffmanTablesSegment* seg = &huffman_tables.root; seg != nullptr;
       seg = seg->next) {
    total_hcodes_used += static_cast<size_t>(seg->curr_table - seg->start);
  }
  // Each group uses 2 + 8 + 8 + 2 + 2 = 22 HuffmanCodes (vs 5 * 256 = 1280
  // without compact root tables).
  EXPECT_EQ(total_hcodes_used, static_cast<size_t>(kNumGroups) * 22);

  VP8LHtreeGroupsFree(htree_groups);
  VP8LHuffmanTablesDeallocate(&huffman_tables);
  VP8LDelete(dec);
}

// 65,536 all-used groups of 5 single-symbol trees (20 bits per group) shrink
// from ~336 MB (256 entries per tree) to ~2.6 MB (2 entries per tree).
TEST(Huffman, ReadMaxGroupsCompactSingleSymbol) {
  constexpr int kNumGroups = 65536;
  LosslessBitWriter bw;
  for (int g = 0; g < kNumGroups; ++g) {
    bw.PutSimple1BitCode(g & 1);
    bw.PutSimple1BitCode((g >> 1) & 1);
    bw.PutSimple1BitCode((g >> 2) & 1);
    bw.PutSimple1BitCode((g >> 3) & 1);
    bw.PutSimple1BitCode(0);
  }
  const vector<uint8_t> data = bw.Finish();

  VP8LDecoder* const dec = VP8LNew();
  ASSERT_NE(dec, nullptr);
  VP8LInitBitReader(&dec->br, data.data(), data.size());
  HuffmanTables huffman_tables;
  memset(&huffman_tables, 0, sizeof(huffman_tables));
  HTreeGroup* htree_groups = nullptr;
  EXPECT_EQ(ReadHuffmanCodesHelper(/*color_cache_bits=*/0, kNumGroups,
                                   kNumGroups, /*mapping=*/nullptr, dec,
                                   &huffman_tables, &htree_groups),
            1);
  EXPECT_EQ(dec->status, VP8_STATUS_OK);
  ASSERT_NE(htree_groups, nullptr);
  size_t total_hcodes_used = 0;
  for (const HuffmanTablesSegment* seg = &huffman_tables.root; seg != nullptr;
       seg = seg->next) {
    total_hcodes_used += static_cast<size_t>(seg->curr_table - seg->start);
  }
  EXPECT_EQ(total_hcodes_used, static_cast<size_t>(kNumGroups) * 10);

  VP8LHtreeGroupsFree(htree_groups);
  VP8LHuffmanTablesDeallocate(&huffman_tables);
  VP8LDelete(dec);
}

}  // namespace
