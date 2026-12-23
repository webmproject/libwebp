// Copyright 2018 Google Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
////////////////////////////////////////////////////////////////////////////////

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "./fuzz_utils.h"
#include "src/dec/webpi_dec.h"
#include "src/dsp/cpu.h"
#include "src/utils/rescaler_utils.h"
#include "webp/decode.h"
#include "webp/format_constants.h"
#include "webp/types.h"

namespace {

#if !defined(WEBP_REDUCE_SIZE)
const VP8CPUInfo default_VP8GetCPUInfo = fuzz_utils::VP8GetCPUInfo;
#endif

void AdvancedApiTest(std::string_view blob, uint8_t factor_u8, int colorspace,
                     bool incremental,
                     const fuzz_utils::WebPDecoderOptionsCpp& decoder_options) {
  WebPDecoderConfig config;
  if (!WebPInitDecoderConfig(&config)) return;
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(blob.data());
  const size_t size = blob.size();
  if (WebPGetFeatures(data, size, &config.input) != VP8_STATUS_OK) return;
  if ((size_t)config.input.width * config.input.height >
      fuzz_utils::kFuzzPxLimit) {
    return;
  }

  // Using two independent criteria ensures that all combinations of options
  // can reach each path at the decoding stage, with meaningful differences.

  const uint8_t value = fuzz_utils::FuzzHash(data, size);
  const float factor = factor_u8 / 255.f;  // 0-1

  std::memcpy(&config.options, &decoder_options, sizeof(decoder_options));
  if (config.options.use_cropping) {
    config.options.crop_width =
        std::max(1, (int)(config.input.width * (1 - factor)));
    config.options.crop_height =
        std::max(1, (int)(config.input.height * (1 - factor)));
    config.options.crop_left =
        decoder_options.crop_left %
        (config.input.width - config.options.crop_width + 1);
    config.options.crop_top =
        decoder_options.crop_top %
        (config.input.height - config.options.crop_height + 1);
  }
  if (config.options.use_scaling) {
    config.options.scaled_width = (int)(config.input.width * factor * 2);
    config.options.scaled_height = (int)(config.input.height * factor * 2);
  }
  config.output.colorspace = static_cast<WEBP_CSP_MODE>(colorspace);

  for (int i = 0; i < 2; ++i) {
    if (i == 1) {
      // Use the bitstream data to generate extreme ranges for the options. An
      // alternative approach would be to use a custom corpus containing webp
      // files prepended with sizeof(config.options) zeroes to allow the fuzzer
      // to modify these independently.
      const int data_offset = 50;
      if (data_offset + sizeof(config.options) >= size) break;
      memcpy(&config.options, data + data_offset, sizeof(config.options));

      // Skip easily avoidable out-of-memory fuzzing errors.
      if (config.options.use_scaling) {
        int input_width = config.input.width;
        int input_height = config.input.height;
        if (config.options.use_cropping) {
          const int cw = config.options.crop_width;
          const int ch = config.options.crop_height;
          const int x = config.options.crop_left & ~1;
          const int y = config.options.crop_top & ~1;
          if (WebPCheckCropDimensions(input_width, input_height, x, y, cw,
                                      ch)) {
            input_width = cw;
            input_height = ch;
          }
        }

        int scaled_width = config.options.scaled_width;
        int scaled_height = config.options.scaled_height;
        if (WebPRescalerGetScaledDimensions(input_width, input_height,
                                            &scaled_width, &scaled_height)) {
          size_t fuzz_px_limit = fuzz_utils::kFuzzPxLimit;
          if (scaled_width != config.input.width ||
              scaled_height != config.input.height) {
            // Using the WebPRescalerImport internally can significantly slow
            // down the execution. Avoid timeouts due to that.
            fuzz_px_limit /= 2;
          }
          // A big output canvas can lead to out-of-memory and timeout issues,
          // but a big internal working buffer can too. Also, rescaling from a
          // very wide input image to a very tall canvas can be as slow as
          // decoding a huge number of pixels. Avoid timeouts due to these.
          const uint64_t max_num_operations =
              (uint64_t)std::max(scaled_width, config.input.width) *
              std::max(scaled_height, config.input.height);
          if (max_num_operations > fuzz_px_limit) {
            break;
          }
        }
      }
    }
    if (incremental) {
      // Decodes incrementally in chunks of increasing size.
      WebPIDecoder* idec = WebPIDecode(NULL, 0, &config);
      if (!idec) return;
      VP8StatusCode status;
      if (size & 8) {
        size_t available_size = value + 1;
        std::unique_ptr<uint8_t[]> prev_buf;
        while (true) {
          if (available_size > size) available_size = size;
          // Allocate while prev_buf is live so WebPIUpdate() sees a distinct
          // address, and free prev_buf before the call to mirror realloc().
          auto next_buf = std::make_unique<uint8_t[]>(available_size);
          std::memcpy(next_buf.get(), data, available_size);
          prev_buf.reset();
          status = WebPIUpdate(idec, next_buf.get(), available_size);
          prev_buf = std::move(next_buf);
          if (status != VP8_STATUS_SUSPENDED || available_size == size) break;
          available_size *= 2;
        }
      } else {
        // WebPIAppend expects new data and its size with each call.
        // Implemented here by simply advancing the pointer into data.
        const uint8_t* new_data = data;
        size_t new_size = value + 1;
        while (true) {
          if (new_data + new_size > data + size) {
            new_size = data + size - new_data;
          }
          status = WebPIAppend(idec, new_data, new_size);
          if (status != VP8_STATUS_SUSPENDED || new_size == 0) break;
          new_data += new_size;
          new_size *= 2;
        }
      }
      int left, top, width, height, last_y, stride, uv_stride, a_stride;
      uint8_t *u, *v, *a;
      (void)WebPIDecodedArea(idec, &left, &top, &width, &height);
      (void)WebPIDecGetRGB(idec, &last_y, &width, &height, &stride);
      (void)WebPIDecGetYUVA(idec, &last_y, &u, &v, &a, &width, &height, &stride,
                            &uv_stride, &a_stride);
      WebPIDelete(idec);
      EXPECT_NE(status, VP8_STATUS_NOT_ENOUGH_DATA);
      EXPECT_NE(status, VP8_STATUS_USER_ABORT);
      // Verify that incremental decoding agrees with one-shot WebPDecode().
      WebPDecoderConfig ref_config;
      if (WebPInitDecoderConfig(&ref_config)) {
        ref_config.options = config.options;
        ref_config.output.colorspace = config.output.colorspace;
        const VP8StatusCode ref_status = WebPDecode(data, size, &ref_config);
        if (status != VP8_STATUS_OUT_OF_MEMORY &&
            ref_status != VP8_STATUS_OUT_OF_MEMORY) {
          if (ref_status == VP8_STATUS_OK) {
            EXPECT_EQ(status, VP8_STATUS_OK);
            if (status == VP8_STATUS_OK) {
              EXPECT_TRUE(fuzz_utils::CompareDecBuffers(config.output,
                                                        ref_config.output));
            }
          } else if (status == VP8_STATUS_OK) {
            // Incremental decoding may finish before the end of a truncated
            // RIFF container (e.g. when cropping stops early or trailing chunks
            // are missing), which one-shot WebPDecode() reports as
            // VP8_STATUS_NOT_ENOUGH_DATA.
            EXPECT_EQ(ref_status, VP8_STATUS_NOT_ENOUGH_DATA);
          }
        }
        WebPFreeDecBuffer(&ref_config.output);
      }
    } else {
      const VP8StatusCode status = WebPDecode(data, size, &config);
      if (status == VP8_STATUS_OK && !config.options.use_cropping &&
          WebPIsAlphaMode(config.output.colorspace)) {
        // Cross-check lossless ALPH decoding (which may take the 8-bit paletted
        // DecodeAlphaData() fast path) against standalone 32-bit VP8L decoding
        // (DecodeImageData()).
        WebPHeaderStructure headers;
        std::memset(&headers, 0, sizeof(headers));
        headers.data = data;
        headers.data_size = size;
        headers.have_all_data = 1;
        if (WebPParseHeaders(&headers) == VP8_STATUS_OK &&
            !headers.is_lossless && headers.alpha_data != nullptr &&
            headers.alpha_data_size > ALPHA_HEADER_LEN &&
            ((headers.alpha_data[0] & 0x03) == ALPHA_LOSSLESS_COMPRESSION)) {
          const uint32_t w = config.input.width - 1;
          const uint32_t h = config.input.height - 1;
          const uint32_t bits = w | (h << 14);
          std::vector<uint8_t> vp8l(VP8L_FRAME_HEADER_SIZE +
                                    headers.alpha_data_size - ALPHA_HEADER_LEN);
          vp8l[0] = VP8L_MAGIC_BYTE;
          vp8l[1] = static_cast<uint8_t>(bits & 0xff);
          vp8l[2] = static_cast<uint8_t>((bits >> 8) & 0xff);
          vp8l[3] = static_cast<uint8_t>((bits >> 16) & 0xff);
          vp8l[4] = static_cast<uint8_t>((bits >> 24) & 0xff);
          std::memcpy(vp8l.data() + VP8L_FRAME_HEADER_SIZE,
                      headers.alpha_data + ALPHA_HEADER_LEN,
                      headers.alpha_data_size - ALPHA_HEADER_LEN);
          WebPDecoderConfig alph_config;
          if (WebPInitDecoderConfig(&alph_config)) {
            const VP8StatusCode alph_status =
                WebPDecode(vp8l.data(), vp8l.size(), &alph_config);
            if (alph_status != VP8_STATUS_OUT_OF_MEMORY) {
              EXPECT_EQ(alph_status, VP8_STATUS_OK);
            }
            WebPFreeDecBuffer(&alph_config.output);
          }
        }
      }
    }

    WebPFreeDecBuffer(&config.output);
  }
}

}  // namespace

FUZZ_TEST(AdvancedApi, AdvancedApiTest)
    .WithDomains(fuzz_utils::ArbitraryImageWithSeeds(
                     fuzz_utils::FuzzSeedFormat::kWebPOnly),
                 /*factor_u8=*/fuzztest::Arbitrary<uint8_t>(),
#if defined(WEBP_REDUCE_CSP)
                 fuzztest::ElementOf<int>({static_cast<int>(MODE_RGBA),
                                           static_cast<int>(MODE_BGRA),
                                           static_cast<int>(MODE_rgbA),
                                           static_cast<int>(MODE_bgrA)}),
#else
                 fuzztest::InRange<int>(0, static_cast<int>(MODE_LAST) - 1),
#endif
                 /*incremental=*/fuzztest::Arbitrary<bool>(),
                 fuzz_utils::ArbitraryValidWebPDecoderOptions());

namespace {

// Runs one incremental decode pass up to 'feed_limit' bytes via WebPIUpdate()
// or WebPIAppend(), optionally replacing the external output buffer mid-stream
// while suspended, exercises the output query getters, and verifies that the
// active external output buffer descriptor stays intact on completion, error,
// or cancel.
VP8StatusCode RunIncrementalWithExternalBuffer(
    const uint8_t* data, size_t feed_limit, bool use_update, uint8_t step_seed,
    WebPDecoderConfig* config, const ExternalDecBuffer& ext_buf,
    ExternalDecBuffer* replacement_buf = nullptr, bool* switched = nullptr) {
  if (switched != nullptr) *switched = false;
  WebPIDecoder* const idec = WebPIDecode(nullptr, 0, config);
  if (idec == nullptr) return VP8_STATUS_OUT_OF_MEMORY;

  bool did_switch = false;
  const auto maybe_rebind = [&](VP8StatusCode st) {
    if (replacement_buf == nullptr || did_switch || st != VP8_STATUS_SUSPENDED)
      return;
    if (WebPIDecodedArea(idec, nullptr, nullptr, nullptr, nullptr) != nullptr) {
      EXPECT_TRUE(ext_buf.DescriptorMatches(config->output));
      replacement_buf->Bind(&config->output);
      did_switch = true;
    }
  };

  VP8StatusCode status = VP8_STATUS_SUSPENDED;
  size_t step = 1 + (step_seed % 64);
  if (use_update) {
    size_t avail = std::min(step, feed_limit);
    while (true) {
      status = WebPIUpdate(idec, data, avail);
      maybe_rebind(status);
      if (status != VP8_STATUS_SUSPENDED || avail == feed_limit) break;
      avail = std::min(avail * 2, feed_limit);
    }
  } else {
    size_t pos = 0;
    while (status == VP8_STATUS_SUSPENDED) {
      const size_t chunk = std::min(step, feed_limit - pos);
      status = WebPIAppend(idec, data + pos, chunk);
      maybe_rebind(status);
      pos += chunk;
      if (pos == feed_limit || chunk == 0) break;
      step *= 2;
    }
  }
  if (switched != nullptr) *switched = did_switch;
  const ExternalDecBuffer& active_buf = did_switch ? *replacement_buf : ext_buf;

  // Fuzz the output getters across all states; status cannot be asserted
  // VP8_STATUS_OK here because this fuzzer intentionally tests corrupt inputs,
  // early cancellation (VP8_STATUS_SUSPENDED), and undersized buffers
  // (VP8_STATUS_INVALID_PARAM). Still verify the getter contracts on terminal
  // success and bitstream-error states.
  int left, top, width, height, last_y, stride, uv_stride, a_stride;
  uint8_t *u, *v, *a;
  const WebPDecBuffer* const area =
      WebPIDecodedArea(idec, &left, &top, &width, &height);
  const uint8_t* const rgb =
      WebPIDecGetRGB(idec, &last_y, &width, &height, &stride);
  const uint8_t* const y =
      WebPIDecGetYUVA(idec, &last_y, &u, &v, &a, &width, &height, &stride,
                      &uv_stride, &a_stride);
  if (status == VP8_STATUS_OK) {
    EXPECT_NE(area, nullptr);
    EXPECT_EQ(WebPIsRGBMode(config->output.colorspace), rgb != nullptr);
    EXPECT_EQ(!WebPIsRGBMode(config->output.colorspace), y != nullptr);
  } else if (status == VP8_STATUS_BITSTREAM_ERROR) {
    EXPECT_EQ(area, nullptr);
    EXPECT_EQ(rgb, nullptr);
    EXPECT_EQ(y, nullptr);
  }

  // On completion or bitstream error, IDecError()/FinishDecoding() must have
  // already restored the external buffer even before WebPIDelete().
  if (status == VP8_STATUS_OK || status == VP8_STATUS_BITSTREAM_ERROR) {
    EXPECT_TRUE(active_buf.DescriptorMatches(config->output));
  }
  WebPIDelete(idec);
  WebPFreeDecBuffer(&config->output);
  EXPECT_NE(status, VP8_STATUS_NOT_ENOUGH_DATA);
  EXPECT_NE(status, VP8_STATUS_USER_ABORT);
  EXPECT_TRUE(active_buf.DescriptorMatches(config->output));
  return status;
}

// Fuzzes incremental decoding into caller-owned external memory
// (is_external_memory = 1 or 2) with flip, cropping/scaling, padded strides,
// optional early cancellation and mid-stream buffer replacement while
// suspended, and subsequent WebPDecoderConfig reuse at full image height,
// cross-checking successful outputs against one-shot WebPDecode().
void IncrementalExternalMemoryTest(
    std::string_view blob, uint8_t factor_u8, uint8_t cancel_u8, int colorspace,
    int external_memory_mode, bool use_update, uint8_t extra_stride,
    const fuzz_utils::WebPDecoderOptionsCpp& decoder_options) {
  WebPDecoderConfig config;
  if (!WebPInitDecoderConfig(&config)) return;
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(blob.data());
  const size_t size = blob.size();
  if (WebPGetFeatures(data, size, &config.input) != VP8_STATUS_OK) return;
  if (config.input.width <= 0 || config.input.height <= 0) return;

  const uint8_t step_seed = fuzz_utils::FuzzHash(data, size);
  const float factor = factor_u8 / 255.f;
  std::memcpy(&config.options, &decoder_options, sizeof(decoder_options));

  int out_w = config.input.width;
  int out_h = config.input.height;
  if (config.options.use_cropping) {
    config.options.crop_width =
        std::max(1, static_cast<int>(config.input.width * (1.f - factor)));
    config.options.crop_height =
        std::max(1, static_cast<int>(config.input.height * (1.f - factor)));
    config.options.crop_left =
        decoder_options.crop_left %
        (config.input.width - config.options.crop_width + 1);
    config.options.crop_top =
        decoder_options.crop_top %
        (config.input.height - config.options.crop_height + 1);
    out_w = config.options.crop_width;
    out_h = config.options.crop_height;
  }
  if (config.options.use_scaling) {
    config.options.scaled_width =
        std::max(1, static_cast<int>(out_w * factor * 2.f));
    config.options.scaled_height =
        std::max(1, static_cast<int>(out_h * factor * 2.f));
    out_w = config.options.scaled_width;
    out_h = config.options.scaled_height;
  }

  const int buf_w = std::max(config.input.width, out_w);
  const int buf_h = std::max(config.input.height, out_h);
  const uint64_t px_limit = config.options.use_scaling
                                ? (fuzz_utils::kFuzzPxLimit / 2)
                                : fuzz_utils::kFuzzPxLimit;
  if (static_cast<uint64_t>(buf_w) * buf_h > px_limit) return;

  const WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(colorspace);
  // Occasionally allocate a 1-row buffer to exercise allocation failure paths.
  const bool undersized = (extra_stride == 32 && buf_h > 1);
  const int alloc_h = undersized ? 1 : buf_h;
  ExternalDecBuffer ext_buf;
  const StridePadding pad{/*y_or_rgba=*/extra_stride & 31,
                          /*u=*/(extra_stride >> 1) & 15,
                          /*v=*/(extra_stride >> 2) & 15,
                          /*a=*/(extra_stride >> 3) & 31};
  if (!ext_buf.Init(buf_w, alloc_h, mode, &config.output, external_memory_mode,
                    pad)) {
    return;
  }

  ExternalDecBuffer ext_buf_b;
  ExternalDecBuffer* replacement_buf = nullptr;
  if (!undersized && (cancel_u8 & 1) != 0) {
    const uint8_t alt_stride = extra_stride ^ 0x15;
    const StridePadding pad_b{/*y_or_rgba=*/alt_stride & 31,
                              /*u=*/(alt_stride >> 1) & 15,
                              /*v=*/(alt_stride >> 2) & 15,
                              /*a=*/(alt_stride >> 3) & 31};
    if (ext_buf_b.Init(buf_w, alloc_h, mode, /*out=*/nullptr,
                       external_memory_mode, pad_b)) {
      replacement_buf = &ext_buf_b;
    }
  }

  // Pass 1: incremental decode with fuzzed options (including flip, crop,
  // scale) and optional early cancellation / mid-stream buffer replacement.
  const size_t feed_limit =
      (cancel_u8 < 128) ? std::max<size_t>(1, (size * cancel_u8) / 128) : size;
  bool switched = false;
  (void)RunIncrementalWithExternalBuffer(data, feed_limit, use_update,
                                         step_seed, &config, ext_buf,
                                         replacement_buf, &switched);
  const ExternalDecBuffer& pass2_buf = switched ? ext_buf_b : ext_buf;

  // Pass 2: reuse the same config and active external buffer at full image
  // height (taller whenever Pass 1 cropped or downscaled) with the other feed
  // mode and optionally toggled flip.
  config.options.use_cropping = 0;
  config.options.use_scaling = 0;
  if ((cancel_u8 & 2) != 0) {
    config.options.flip = config.options.flip ? 0 : 1;
  }
  const VP8StatusCode status2 = RunIncrementalWithExternalBuffer(
      data, size, !use_update, step_seed, &config, pass2_buf);

  if (status2 == VP8_STATUS_OK) {
    WebPDecoderConfig ref_config;
    if (WebPInitDecoderConfig(&ref_config)) {
      ref_config.options = config.options;
      ref_config.output.colorspace = mode;
      const VP8StatusCode ref_status = WebPDecode(data, size, &ref_config);
      if (ref_status == VP8_STATUS_OK) {
        EXPECT_TRUE(
            fuzz_utils::CompareDecBuffers(config.output, ref_config.output));
      }
      WebPFreeDecBuffer(&ref_config.output);
    }
  }
}

}  // namespace

FUZZ_TEST(AdvancedApi, IncrementalExternalMemoryTest)
    .WithDomains(fuzz_utils::ArbitraryImageWithSeeds(
                     fuzz_utils::FuzzSeedFormat::kWebPOnly),
                 /*factor_u8=*/fuzztest::Arbitrary<uint8_t>(),
                 /*cancel_u8=*/fuzztest::Arbitrary<uint8_t>(),
#if defined(WEBP_REDUCE_CSP)
                 fuzztest::ElementOf<int>({static_cast<int>(MODE_RGBA),
                                           static_cast<int>(MODE_BGRA),
                                           static_cast<int>(MODE_rgbA),
                                           static_cast<int>(MODE_bgrA)}),
#else
                 fuzztest::InRange<int>(0, static_cast<int>(MODE_LAST) - 1),
#endif
                 /*external_memory_mode=*/fuzztest::InRange<int>(1, 2),
                 /*use_update=*/fuzztest::Arbitrary<bool>(),
                 /*extra_stride=*/fuzztest::InRange<uint8_t>(0, 32),
                 fuzz_utils::ArbitraryValidWebPDecoderOptions());

#if !defined(WEBP_REDUCE_SIZE)

namespace {

void RescalerGetScaledDimensionsTest(int src_width, int src_height,
                                     int init_width, int init_height) {
  constexpr uint64_t kMaxSize =
      static_cast<uint64_t>(std::numeric_limits<int>::max() / 2);

  int scaled_width = init_width;
  int scaled_height = init_height;
  const int ok = WebPRescalerGetScaledDimensions(src_width, src_height,
                                                 &scaled_width, &scaled_height);

  int expected_ok = 0;
  uint64_t expected_w = 0;
  uint64_t expected_h = 0;
  if (src_width > 0 && src_height > 0 && init_width >= 0 && init_height >= 0 &&
      (init_width > 0 || init_height > 0)) {
    expected_w = static_cast<uint64_t>(init_width);
    expected_h = static_cast<uint64_t>(init_height);
    if (expected_w == 0) {
      expected_w =
          (static_cast<uint64_t>(src_width) * expected_h + src_height - 1) /
          src_height;
    } else if (expected_h == 0) {
      expected_h =
          (static_cast<uint64_t>(src_height) * expected_w + src_width - 1) /
          src_width;
    }
    if (expected_w > 0 && expected_h > 0 && expected_w <= kMaxSize &&
        expected_h <= kMaxSize) {
      expected_ok = 1;
    }
  }

  ASSERT_EQ(ok, expected_ok)
      << "src=" << src_width << "x" << src_height << " init=" << init_width
      << "x" << init_height << " scaled=" << scaled_width << "x"
      << scaled_height;
  if (ok) {
    EXPECT_EQ(scaled_width, static_cast<int>(expected_w));
    EXPECT_EQ(scaled_height, static_cast<int>(expected_h));
  } else {
    EXPECT_EQ(scaled_width, init_width);
    EXPECT_EQ(scaled_height, init_height);
  }
}

// Rescales a virtual `src_width x src_height` image formed by repeating
// `src_row` (`src_stride == 0`) under the requested SIMD `optimization_index`.
// Reusing a single row lets the fuzzer reach extreme aspect/shrink ratios
// without allocating a full 2D source buffer.
std::vector<uint8_t> RunRescaler(int src_width, int src_height, int dst_width,
                                 int dst_height, int num_channels,
                                 const std::vector<uint8_t>& src_row,
                                 uint32_t optimization_index,
                                 bool* has_zero_expand_scale = nullptr) {
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo, optimization_index);
  const uint64_t work_size = WebPRescalerWorkSize(
      src_width, src_height, dst_width, dst_height, num_channels);
  // Allocate as rescaler_accum_t so `work` meets the 64-bit alignment required
  // when WebPRescalerInit selects the 64-bit accumulator path.
  std::vector<rescaler_accum_t> work(
      (work_size + sizeof(rescaler_accum_t) - 1) / sizeof(rescaler_accum_t));
  std::vector<uint8_t> dst(
      static_cast<size_t>(dst_width) * dst_height * num_channels, 0);
  WebPRescaler rescaler;
  if (!WebPRescalerInit(&rescaler, src_width, src_height, dst.data(), dst_width,
                        dst_height, dst_width * num_channels, num_channels,
                        reinterpret_cast<rescaler_t*>(work.data()))) {
    return {};
  }
  if (has_zero_expand_scale != nullptr) {
    // When y_expand is set and x_add == 1, WEBP_RESCALER_FRAC(1, 1) wraps
    // (1ull << 32) to 0 in uint32_t, causing both C and SIMD to output zeros.
    *has_zero_expand_scale = (rescaler.y_expand && rescaler.fy_scale == 0);
  }
  int y = 0;
  while (y < src_height) {
    y += WebPRescalerImport(&rescaler, src_height - y, src_row.data(),
                            /*src_stride=*/0);
    WebPRescalerExport(&rescaler);
  }
  EXPECT_TRUE(WebPRescalerInputDone(&rescaler));
  EXPECT_TRUE(WebPRescalerOutputDone(&rescaler));
  return dst;
}

// Fuzzes WebPRescaler shrink and expand paths for bit-exact C-vs-SIMD parity
// and verifies output samples stay within [min - 1, max + 1] of the input
// channel range (catching fixed-point accumulator overflow or wraparound).
void RescalerTest(int src_width, int src_height, int dst_width, int dst_height,
                  int num_channels, const std::vector<uint8_t>& row_pattern,
                  uint32_t optimization_index) {
  if (row_pattern.empty()) return;
  // Cap output size (1 MiB) and total work (~16M sample ops) to avoid timeouts
  // and OOMs while still covering large shrink ratios (e.g. 16383x800 -> 8x1).
  const uint64_t dst_bytes =
      static_cast<uint64_t>(dst_width) * dst_height * num_channels;
  if (dst_bytes > (1u << 20)) return;
  const uint64_t import_ops =
      static_cast<uint64_t>(std::max(src_width, dst_width)) * src_height *
      num_channels;
  if (import_ops + dst_bytes > (16u << 20)) return;

  // Tile the fuzzed pattern across one source row and record per-channel
  // [min, max] bounds for the range invariant below.
  std::vector<uint8_t> src_row(static_cast<size_t>(src_width) * num_channels);
  for (size_t i = 0; i < src_row.size(); ++i) {
    src_row[i] = row_pattern[i % row_pattern.size()];
  }

  uint8_t min_ch[4] = {255, 255, 255, 255};
  uint8_t max_ch[4] = {0, 0, 0, 0};
  for (int x = 0; x < src_width; ++x) {
    for (int c = 0; c < num_channels; ++c) {
      const uint8_t v = src_row[static_cast<size_t>(x) * num_channels + c];
      min_ch[c] = std::min(min_ch[c], v);
      max_ch[c] = std::max(max_ch[c], v);
    }
  }

  // Compare pure C (optimization_index == 0) against the fuzzed SIMD tier,
  // then restore default CPU dispatch so other tests are unaffected.
  bool has_zero_expand_scale = false;
  const std::vector<uint8_t> dst_c =
      RunRescaler(src_width, src_height, dst_width, dst_height, num_channels,
                  src_row, /*optimization_index=*/0, &has_zero_expand_scale);
  const std::vector<uint8_t> dst_simd =
      RunRescaler(src_width, src_height, dst_width, dst_height, num_channels,
                  src_row, optimization_index);
#if defined(WEBP_HAVE_NEON)
  const bool is_neon =
      WEBP_NEON_OMIT_C_CODE || (fuzz_utils::VP8GetCPUInfo != nullptr &&
                                fuzz_utils::VP8GetCPUInfo(kNEON));
#else
  const bool is_neon = false;
#endif
  fuzz_utils::SetOptimization(default_VP8GetCPUInfo,
                              fuzz_utils::kMaxOptimizationIndex);

  ASSERT_FALSE(dst_c.empty());
  if (is_neon) {
    ASSERT_EQ(dst_simd.size(), dst_c.size());
    for (size_t i = 0; i < dst_c.size(); ++i) {
      EXPECT_NEAR(dst_simd[i], dst_c[i], 1) << "at index " << i;
    }
  } else {
    EXPECT_EQ(dst_simd, dst_c);
  }

  // Skip the value-range check when fy_scale wrapped to 0 (all-zero output).
  if (!has_zero_expand_scale) {
    for (int y = 0; y < dst_height; ++y) {
      for (int x = 0; x < dst_width; ++x) {
        for (int c = 0; c < num_channels; ++c) {
          const uint8_t v =
              dst_simd[(static_cast<size_t>(y) * dst_width + x) * num_channels +
                       c];
          const int lo = std::max(0, static_cast<int>(min_ch[c]) - 1);
          const int hi = std::min(255, static_cast<int>(max_ch[c]) + 1);
          EXPECT_GE(v, lo);
          EXPECT_LE(v, hi);
        }
      }
    }
  }
}

}  // namespace

FUZZ_TEST(AdvancedApi, RescalerGetScaledDimensionsTest)
    .WithDomains(
        /*src_width=*/fuzztest::OneOf(fuzztest::Just(0),
                                      fuzztest::InRange(1, WEBP_MAX_DIMENSION),
                                      fuzztest::Arbitrary<int>()),
        /*src_height=*/
        fuzztest::OneOf(fuzztest::Just(0),
                        fuzztest::InRange(1, WEBP_MAX_DIMENSION),
                        fuzztest::Arbitrary<int>()),
        /*init_width=*/
        fuzztest::OneOf(fuzztest::Just(0),
                        fuzztest::InRange(0, WEBP_MAX_DIMENSION),
                        fuzztest::Arbitrary<int>()),
        /*init_height=*/
        fuzztest::OneOf(fuzztest::Just(0),
                        fuzztest::InRange(0, WEBP_MAX_DIMENSION),
                        fuzztest::Arbitrary<int>()));

// Mix small dimensions (1..64) with full WEBP_MAX_DIMENSION ranges so the
// fuzzer hits both short SIMD tails and large 32-bit/64-bit accumulator paths.
FUZZ_TEST(AdvancedApi, RescalerTest)
    .WithDomains(
        /*src_width=*/fuzztest::OneOf(fuzztest::InRange(1, 64),
                                      fuzztest::InRange(1, WEBP_MAX_DIMENSION)),
        /*src_height=*/
        fuzztest::OneOf(fuzztest::InRange(1, 64),
                        fuzztest::InRange(1, WEBP_MAX_DIMENSION)),
        /*dst_width=*/
        fuzztest::OneOf(fuzztest::InRange(1, 64),
                        fuzztest::InRange(1, WEBP_MAX_DIMENSION)),
        /*dst_height=*/
        fuzztest::OneOf(fuzztest::InRange(1, 64),
                        fuzztest::InRange(1, WEBP_MAX_DIMENSION)),
        /*num_channels=*/fuzztest::ElementOf<int>({1, 4}),
        /*row_pattern=*/
        fuzztest::VectorOf(fuzztest::Arbitrary<uint8_t>())
            .WithMinSize(1)
            .WithMaxSize(32),
        /*optimization_index=*/
        fuzztest::InRange<uint32_t>(1, fuzz_utils::kMaxOptimizationIndex));

#endif  // !defined(WEBP_REDUCE_SIZE)
