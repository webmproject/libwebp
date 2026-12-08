// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Shared helpers for incremental WebP decoding unit tests.

#ifndef WEBP_TESTS_TEST_IDEC_H_
#define WEBP_TESTS_TEST_IDEC_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "absl/log/check.h"
#include "absl/random/random.h"
#include "gtest/gtest.h"
#include "src/webp/decode.h"
#include "tests/file_utils.h"
#include "tests/test_utils.h"

inline bool MemCmp(const uint8_t* src1, const uint8_t* src2, int stride1,
                   int stride2, int width, int height) {
  for (int y = 0; y < height; y++) {
    if (memcmp(src1 + y * stride1, src2 + y * stride2, width)) {
      return false;
    }
  }
  return true;
}

inline void TestImgBitStream(WEBP_CSP_MODE mode, const uint8_t* src1,
                             const uint8_t* src2, const uint8_t* u1,
                             const uint8_t* u2, const uint8_t* v1,
                             const uint8_t* v2, const uint8_t* a1,
                             const uint8_t* a2, int stride1, int stride2,
                             int uv_stride1, int uv_stride2, int a_stride1,
                             int a_stride2, int width1, int width2, int height1,
                             int height2, int flip) {
  ASSERT_TRUE(src1 != nullptr);
  ASSERT_TRUE(src2 != nullptr);
  ASSERT_EQ(width1, width2);
  ASSERT_EQ(height1, height2);

  const int bytes_to_match = width1 * kModeBpp[mode];

  if (flip) {
    src2 = src2 + (height2 - 1) * stride2;
    stride2 = -stride2;
  }
  EXPECT_TRUE(MemCmp(src1, src2, stride1, stride2, bytes_to_match, height1))
      << "Y or RGB(A)-plane is different";

  EXPECT_GE(stride1, bytes_to_match);
  EXPECT_GE(abs(stride2), bytes_to_match);

  if (mode == MODE_YUV || mode == MODE_YUVA) {
    const int uv_w = (width1 + 1) / 2;
    const int uv_h = (height1 + 1) / 2;

    if (flip) {
      u2 = u2 + (uv_h - 1) * uv_stride2;
      v2 = v2 + (uv_h - 1) * uv_stride2;
      uv_stride2 = -uv_stride2;
    }

    ASSERT_TRUE(u2 != nullptr);
    ASSERT_TRUE(v2 != nullptr);
    EXPECT_GE(uv_stride1, uv_w);
    EXPECT_GE(abs(uv_stride2), uv_w);
    EXPECT_TRUE(MemCmp(u1, u2, uv_stride1, uv_stride2, uv_w, uv_h))
        << "U-plane is different";
    EXPECT_TRUE(MemCmp(v1, v2, uv_stride1, uv_stride2, uv_w, uv_h))
        << "V-plane is different";
    if (mode == MODE_YUVA) {
      CHECK(a1 != nullptr);
      if (flip) {
        a2 = a2 + (height2 - 1) * a_stride2;
        a_stride2 = -a_stride2;
      }

      EXPECT_GE(a_stride1, width1);
      EXPECT_GE(abs(a_stride2), width2);
      EXPECT_TRUE(MemCmp(a1, a2, a_stride1, a_stride2, width1, height1))
          << "A-plane is different";
    }
  }
}

inline void RunDecodeMixTest(const std::string& filename) {
  std::string out;
  testing::ReadTestFileToStringOrDie(filename, &out);
  // Make a copy, to be able to switch bitstreams.
  std::string out_copy = out;

  const int webp_size = out.size();
  const int half = webp_size / 2;
  const int two_third = webp_size * 2 / 3;
  const uint8_t* webp_data = reinterpret_cast<const uint8_t*>(out.data());
  const uint8_t* webp_data_copy =
      reinterpret_cast<const uint8_t*>(out_copy.data());
  int width, height;
  uint8_t* const rgb = WebPDecodeRGB(webp_data, webp_size, &width, &height);
  ASSERT_TRUE(rgb != nullptr);

  for (int mode = 0; mode <= 1; ++mode) {
    WebPDecBuffer buffer;
    CHECK(WebPInitDecBuffer(&buffer));
    buffer.colorspace = MODE_RGB;
    WebPIDecoder* const idec = WebPINewDecoder(&buffer);
    ASSERT_TRUE(idec != nullptr);
    if (mode == 0) {
      // Append first, then mix with Update
      EXPECT_EQ(WebPIAppend(idec, webp_data, half), VP8_STATUS_SUSPENDED);
      EXPECT_EQ(WebPIUpdate(idec, webp_data_copy, two_third),
                VP8_STATUS_INVALID_PARAM);
      EXPECT_EQ(WebPIAppend(idec, webp_data_copy + half, webp_size - half),
                VP8_STATUS_OK);
    } else {
      // Update first, then mix with Append
      EXPECT_EQ(WebPIUpdate(idec, webp_data, half), VP8_STATUS_SUSPENDED);
      EXPECT_EQ(WebPIUpdate(idec, webp_data_copy, half / 2),
                VP8_STATUS_INVALID_PARAM);
      EXPECT_EQ(WebPIAppend(idec, webp_data_copy + half, webp_size - half),
                VP8_STATUS_INVALID_PARAM);
      EXPECT_EQ(WebPIUpdate(idec, webp_data_copy, webp_size), VP8_STATUS_OK);
    }
    int iwidth, iheight, istride, last_y;
    const uint8_t* const irgb =
        WebPIDecGetRGB(idec, &last_y, &iwidth, &iheight, &istride);
    ASSERT_TRUE(irgb != nullptr);
    EXPECT_EQ(iheight, last_y);
    TestImgBitStream(MODE_RGB, rgb, irgb, nullptr, nullptr, nullptr, nullptr,
                     nullptr, nullptr, width * 3, iwidth * 3, 0, 0, 0, 0, width,
                     iwidth, height, iheight, 0);
    WebPIDelete(idec);
    WebPFreeDecBuffer(&buffer);
  }
  free(reinterpret_cast<void*>(rgb));
}

inline void ReallocPlane(int new_stride, int length, int height, uint8_t** src,
                         int* stride, size_t* size) {
  CHECK_GE(new_stride, length);
  uint8_t* const new_mem = new uint8_t[new_stride * height];
  if (*src != nullptr) {
    for (int y = 0; y < height; ++y) {
      memcpy(new_mem + y * new_stride, (*src) + y * (*stride), length);
    }
    delete[] *src;
  }
  *src = new_mem;
  *stride = new_stride;
  *size = new_stride * height;
}

class TestVolatileBuffer : public ::testing::TestWithParam<std::string> {};

inline void RunVolatileOutputTest(const std::string& filename) {
  std::string webp_string;
  testing::ReadTestFileToStringOrDie(filename, &webp_string);

  const uint8_t* data = reinterpret_cast<const uint8_t*>(webp_string.data());
  const size_t data_size = webp_string.size();
  int w, h;
  CHECK(WebPGetInfo(data, data_size, &w, &h));
  const int uv_w = (w + 1) / 2;
  const int uv_h = (h + 1) / 2;

  absl::BitGen rnd;
  for (int csp = MODE_RGB; csp < MODE_LAST; ++csp) {
    WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(csp);
    WebPDecoderConfig ref_config;
    CHECK(WebPInitDecoderConfig(&ref_config));
    ref_config.output.colorspace = mode;
    EXPECT_TRUE(WebPValidateDecoderConfig(&ref_config));
    CHECK(WebPDecode(data, data_size, &ref_config) == VP8_STATUS_OK);
    const int bpp = kModeBpp[csp];

    WebPDecBuffer buffer;
    CHECK(WebPInitDecBuffer(&buffer));
    buffer.colorspace = ref_config.output.colorspace;
    // buffer memory is left nullptr intentionally.
    buffer.is_external_memory = 1;

    for (int test_type = 0; test_type <= 1; ++test_type) {
      buffer.width = buffer.height = 0;  // reset
      WebPIDecoder* const idec = WebPINewDecoder(&buffer);
      VP8StatusCode st = VP8_STATUS_INVALID_PARAM;
      int cnt = 0;
      size_t bytes_done = 0;
      while (bytes_done < data_size) {
        // randomly realloc the output buffer every few calls
        if ((cnt % 5) == 0) {
          if (WebPIsRGBMode(mode)) {
            WebPRGBABuffer& buf = buffer.u.RGBA;
            const int stride = w * bpp + absl::Uniform<int32_t>(rnd, 0, 40);
            ReallocPlane(stride, w * bpp, h, &buf.rgba, &buf.stride, &buf.size);
          } else {
            WebPYUVABuffer& buf = buffer.u.YUVA;
            ReallocPlane(w + absl::Uniform<int32_t>(rnd, 0, w), w, h, &buf.y,
                         &buf.y_stride, &buf.y_size);
            ReallocPlane(uv_w + absl::Uniform<int32_t>(rnd, 0, 30), uv_w, uv_h,
                         &buf.u, &buf.u_stride, &buf.u_size);
            ReallocPlane(uv_w + absl::Uniform<int32_t>(rnd, 0, 10), uv_w, uv_h,
                         &buf.v, &buf.v_stride, &buf.v_size);
            if (mode == MODE_YUVA) {
              ReallocPlane(w + absl::Uniform<int32_t>(rnd, 0, 20), w, h, &buf.a,
                           &buf.a_stride, &buf.a_size);
            }
          }
        }
        ++cnt;

        // feed few more bytes (default: byte by byte)
        size_t next_len = 4;
        if (test_type == 1) {
          next_len =
              absl::Uniform<int32_t>(rnd, 0, (data_size - bytes_done) / 2) + 1;
        }
        if (bytes_done + next_len > data_size) {
          next_len = data_size - bytes_done;
        }
        st = WebPIAppend(idec, data + bytes_done, next_len);
        bytes_done += next_len;
        if (bytes_done < data_size) {
          ASSERT_TRUE(st == VP8_STATUS_SUSPENDED || st == VP8_STATUS_OK)
              << "Decode status " << st << " position " << bytes_done
              << " data_size " << data_size;
        }
      }
      CHECK_EQ(st, VP8_STATUS_OK) << "File:" << filename;
      WebPIDelete(idec);
      if (WebPIsRGBMode(mode)) {
        WebPRGBABuffer& buf = buffer.u.RGBA;
        WebPRGBABuffer& ref = ref_config.output.u.RGBA;
        CHECK(ComparePlane(buf.rgba, ref.rgba, buf.stride, ref.stride, w * bpp,
                           h));
      } else {
        WebPYUVABuffer& buf = buffer.u.YUVA;
        WebPYUVABuffer& ref = ref_config.output.u.YUVA;
        CHECK(ComparePlane(buf.y, ref.y, buf.y_stride, ref.y_stride, w, h));
        CHECK(
            ComparePlane(buf.u, ref.u, buf.u_stride, ref.u_stride, uv_w, uv_h));
        CHECK(
            ComparePlane(buf.v, ref.v, buf.v_stride, ref.v_stride, uv_w, uv_h));
        if (mode == MODE_YUVA) {
          CHECK(ComparePlane(buf.a, ref.a, buf.a_stride, ref.a_stride, w, h));
        }
      }
    }
    if (WebPIsRGBMode(mode)) {
      delete[] buffer.u.RGBA.rgba;
    } else {
      delete[] buffer.u.YUVA.y;
      delete[] buffer.u.YUVA.u;
      delete[] buffer.u.YUVA.v;
      delete[] buffer.u.YUVA.a;
    }
    WebPFreeDecBuffer(&buffer);
    WebPFreeDecBuffer(&ref_config.output);
  }
}

inline void TestPartialDecode(const std::string& filename) {
  std::string webp;
  testing::ReadTestFileToStringOrDie(filename, &webp);
  const uint8_t* const data = reinterpret_cast<const uint8_t*>(webp.data());
  for (int mode = MODE_RGB; mode < MODE_LAST; ++mode) {
    for (int percent = 10; percent <= 90; percent += 10) {
      const size_t partial_size = percent * webp.size() / 100;
      // Set up the incremental decoder.
      WebPDecBuffer buffer;
      CHECK(WebPInitDecBuffer(&buffer));
      buffer.colorspace = static_cast<WEBP_CSP_MODE>(mode);
      WebPIDecoder* const idec = WebPINewDecoder(&buffer);
      ASSERT_TRUE(idec != nullptr);

      // We decode data up to 'partial_size'.
      VP8StatusCode st = WebPIUpdate(idec, data, partial_size);
      ASSERT_EQ(VP8_STATUS_SUSPENDED, st)
          << "Decode status " << st << " position " << partial_size
          << " percent " << percent;
      // We stopped without decoding all the data. Yet, there shouldn't be any
      // leaks after the following calls.
      WebPIDelete(idec);
      WebPFreeDecBuffer(&buffer);
    }
  }
}

inline void IDecodeImage(const uint8_t* data, uint32_t data_size,
                         WebPIDecoder* idec, absl::BitGen* const rnd,
                         int min_len, int max_len) {
  size_t bytes_done = 0;
  VP8StatusCode st = VP8_STATUS_INVALID_PARAM;
  while (bytes_done < data_size) {
    size_t next_len = Uniform(rnd, min_len, max_len);
    next_len = std::min<size_t>(next_len, data_size - bytes_done);
    st = WebPIAppend(idec, data + bytes_done, next_len);
    bytes_done += next_len;
    // Any chunks after the first VP8 chunk are skipped, so status may become
    // VP8_STATUS_OK before reaching end of file.
    if (bytes_done < data_size) {
      ASSERT_TRUE(st == VP8_STATUS_SUSPENDED || st == VP8_STATUS_OK)
          << "Decode status " << st << " position " << bytes_done
          << " data_size " << data_size;
    }
  }
  ASSERT_EQ(st, VP8_STATUS_OK) << "Decode status " << st << " position "
                               << bytes_done << " data_size " << data_size;
  // Try to read extra fake bytes, even after decoding is finished.
  st = WebPIAppend(idec, data, data_size / 2);
  ASSERT_EQ(st, VP8_STATUS_OK);
}

inline void IUpdateImage(const uint8_t* data, uint32_t data_size,
                         WebPIDecoder* idec, absl::BitGen* const rnd,
                         int min_len, int max_len) {
  uint32_t bytes_done = 0;
  VP8StatusCode st = VP8_STATUS_INVALID_PARAM;

  while (bytes_done < data_size) {
    bytes_done += Uniform(rnd, min_len, max_len);
    bytes_done = std::min(bytes_done, data_size);

    if (absl::Uniform<float>(*rnd, 0, 1) > 0.5) {
      // Randomly switch to new buffer.
      std::unique_ptr<uint8_t[]> tmp_data(new uint8_t[bytes_done]);
      memcpy(tmp_data.get(), data, bytes_done);
      st = WebPIUpdate(idec, tmp_data.get(), bytes_done);
    } else {
      st = WebPIUpdate(idec, data, bytes_done);
    }
    if (bytes_done < data_size) {
      ASSERT_TRUE(st == VP8_STATUS_SUSPENDED || st == VP8_STATUS_OK)
          << "Decode status " << st << " position " << bytes_done
          << " data_size " << data_size;
    }
  }
  ASSERT_EQ(st, VP8_STATUS_OK) << "Decode status " << st << " position "
                               << bytes_done << " data_size " << data_size;
}

inline void CheckDecodedArea(const WebPIDecoder& idec, int expected_width,
                             int expected_height, int expected_partial_height,
                             int is_external_memory) {
  int height = -1;
  int left, top, width;
  const WebPDecBuffer* const buffer =
      WebPIDecodedArea(&idec, &left, &top, &width, &height);
  CHECK(buffer != nullptr);
  ASSERT_EQ(left, 0);
  ASSERT_EQ(top, 0);
  ASSERT_EQ(width, expected_width);
  ASSERT_EQ(height, expected_partial_height);
  ASSERT_EQ(buffer->width, expected_width);
  ASSERT_EQ(buffer->height, expected_height);
  ASSERT_EQ(buffer->is_external_memory, is_external_memory);
}

inline void DecodeAndCompareRGB(const uint8_t* webp_data, uint32_t webp_size,
                                WEBP_CSP_MODE mode, int idec_mode,
                                int num_trial, int min_len, int max_len) {
  int width, height;
  uint8_t* rgb = nullptr;

  switch (mode) {
    case MODE_RGB:
      rgb = WebPDecodeRGB(webp_data, webp_size, &width, &height);
      break;
    case MODE_RGBA:
      rgb = WebPDecodeRGBA(webp_data, webp_size, &width, &height);
      break;
    case MODE_BGR:
      rgb = WebPDecodeBGR(webp_data, webp_size, &width, &height);
      break;
    case MODE_BGRA:
      rgb = WebPDecodeBGRA(webp_data, webp_size, &width, &height);
      break;
    case MODE_ARGB:
      rgb = WebPDecodeARGB(webp_data, webp_size, &width, &height);
      break;
    default:
      FAIL() << "Wrong input mode";
  }
  ASSERT_NE(rgb, nullptr);

  absl::BitGen rnd;
  for (int into = 0; into <= 2; ++into) {
    for (int trial = 0; trial < num_trial; trial++) {
      uint8_t* irgb = nullptr;
      int iwidth, iheight, last_y, istride;
      bool buffer_is_internal;
      WebPDecBuffer buffer;
      CHECK(WebPInitDecBuffer(&buffer));
      WebPIDecoder* idec;
      int external_memory_type;  // 0, 1 or 2
      int flip = 0;
      WebPDecoderConfig config;
      if (into == 0) {
        if (trial & 2) {
          if ((mode != MODE_RGB) || (trial & 1)) {
            buffer.colorspace = mode;
            idec = WebPINewDecoder(&buffer);
            buffer_is_internal = false;
          } else {
            // When possible (RGB), try to use the default buffer.
            idec = WebPINewDecoder(nullptr);
            buffer_is_internal = true;
          }
        } else {
          idec = WebPINewRGB(mode, nullptr, 2131142, 123121);
          buffer_is_internal = true;
        }
        external_memory_type = 0;
        ASSERT_NE(idec, nullptr);
      } else {
        // Use a greater-than-expected stride.
        istride = width * kModeBpp[mode] + 17;
        const int total_size = height * istride + 23;
        irgb = new uint8_t[total_size];
        buffer_is_internal = false;
        if (trial & 1) {  // test both APIs
          idec = WebPINewRGB(mode, irgb, total_size, istride);
          external_memory_type = 1;
        } else {
          CHECK(WebPInitDecoderConfig(&config));
          config.output.colorspace = mode;
          config.output.u.RGBA.rgba = irgb;
          config.output.u.RGBA.stride = istride;
          config.output.u.RGBA.size = total_size;
          external_memory_type = (into == 1) ? 1 : 2;
          flip = (trial % 3) == 0;
          config.output.is_external_memory = external_memory_type;
          config.options.flip = flip;
          EXPECT_TRUE(WebPValidateDecoderConfig(&config));
          idec = WebPIDecode(webp_data, webp_size, &config);
          // Shouldn't free the irgb memory, since it's declared external:
          WebPFreeDecBuffer(&config.output);
        }
      }
      if (idec_mode == 0) {
        IDecodeImage(webp_data, webp_size, idec, &rnd, min_len, max_len);
      } else {
        IUpdateImage(webp_data, webp_size, idec, &rnd, min_len, max_len);
      }
      uint8_t* tmp_ptr =
          WebPIDecGetRGB(idec, &last_y, &iwidth, &iheight, &istride);
      if (into == 0) {
        irgb = tmp_ptr;
      } else {
        ASSERT_EQ(irgb, tmp_ptr);
      }
      CheckDecodedArea(*idec, iwidth, iheight, last_y, external_memory_type);
      if (!buffer_is_internal) {
        WebPIDelete(idec);  // delete early, to check buffer lifespan.
      }
      TestImgBitStream(mode, rgb, irgb, nullptr, nullptr, nullptr, nullptr,
                       nullptr, nullptr, width * kModeBpp[mode], istride, 0, 0,
                       0, 0, width, iwidth, height, iheight, flip);
      ASSERT_EQ(iheight, last_y);
      if (buffer_is_internal) {
        WebPIDelete(idec);
      }
      if (into != 0) delete[] irgb;
      WebPFreeDecBuffer(&buffer);
    }
  }

  free(rgb);
}

inline void DecodeAndCompareYUVA(const uint8_t* webp_data, uint32_t webp_size,
                                 WEBP_CSP_MODE mode, int dec_mode,
                                 int num_trial, int min_len, int max_len) {
  WebPDecoderConfig ref_config;
  CHECK_EQ(WebPInitDecoderConfig(&ref_config), 1);
  ref_config.output.colorspace = mode;
  EXPECT_TRUE(WebPValidateDecoderConfig(&ref_config));
  CHECK_EQ(WebPDecode(webp_data, webp_size, &ref_config), VP8_STATUS_OK);
  WebPDecBuffer* output = &ref_config.output;
  const WebPYUVABuffer* const buf = &output->u.YUVA;
  const int width = output->width;
  const int height = output->height;
  const int stride = buf->y_stride;
  const int uv_stride = buf->u_stride;
  const int a_stride = buf->a_stride;
  uint8_t* const yuv = buf->y;
  uint8_t* const u = buf->u;
  uint8_t* const v = buf->v;
  uint8_t* const a = (mode == MODE_YUVA) ? buf->a : nullptr;
  CHECK_EQ(buf->u_stride, buf->v_stride);
  ASSERT_NE(yuv, nullptr);

  absl::BitGen rnd;
  for (int into = 0; into <= 2; ++into) {
    for (int trial = 0; trial < num_trial; trial++) {
      int iwidth, iheight, istride, iuv_stride, ia_stride, last_y;
      uint8_t *iyuv = nullptr, *iu = nullptr, *iv = nullptr, *ia = nullptr;

      WebPDecBuffer buffer;
      CHECK(WebPInitDecBuffer(&buffer));
      WebPIDecoder* idec;
      int external_memory_type;  // 0, 1 or 2
      int flip = 0;
      WebPDecoderConfig config;
      if (into == 0) {
        if (trial & 1) {
          buffer.colorspace = mode;
          idec = WebPINewDecoder(&buffer);
        } else {
          auto dummy = std::make_unique<uint8_t[]>(8);
          idec = WebPINewYUVA(nullptr, 12415, 1541, dummy.get() + 7, 532, 75641,
                              dummy.get() + 5, 654, 124, dummy.get() + 6, 654,
                              65421);
        }
        external_memory_type = 0;
        ASSERT_NE(idec, nullptr);
      } else {
        const int uv_height = (height + 1) / 2;
        istride = width + 17;  // use a greater-than-expected stride
        iuv_stride = width / 2 + 3;
        ia_stride = width + 21;
        const int luma_size = height * istride + 17;
        const int u_size = uv_height * iuv_stride + 9;
        const int v_size = uv_height * iuv_stride + 13;
        const int a_size = (mode == MODE_YUVA) ? (height * ia_stride + 23) : 0;
        iyuv = new uint8_t[luma_size + u_size + v_size + a_size];
        iu = iyuv + height * istride;
        iv = iu + uv_height * iuv_stride;
        ia = (mode == MODE_YUVA) ? (iv + uv_height * iuv_stride) : nullptr;
        if (trial & 1) {  // test both APIs
          idec = WebPINewYUVA(iyuv, luma_size, istride, iu, u_size, iuv_stride,
                              iv, v_size, iuv_stride, ia, a_size, ia_stride);
          external_memory_type = 1;
        } else {
          CHECK(WebPInitDecoderConfig(&config));
          config.output.colorspace = mode;
          config.output.u.YUVA.y = iyuv;
          config.output.u.YUVA.y_stride = istride;
          config.output.u.YUVA.y_size = luma_size;
          config.output.u.YUVA.u = iu;
          config.output.u.YUVA.u_stride = iuv_stride;
          config.output.u.YUVA.u_size = u_size;
          config.output.u.YUVA.v = iv;
          config.output.u.YUVA.v_stride = iuv_stride;
          config.output.u.YUVA.v_size = v_size;
          config.output.u.YUVA.a = ia;
          config.output.u.YUVA.a_stride = ia_stride;
          config.output.u.YUVA.a_size = a_size;
          external_memory_type = (into == 1) ? 1 : 2;
          flip = (trial % 3) == 0;
          config.output.is_external_memory = external_memory_type;
          config.options.flip = flip;
          EXPECT_TRUE(WebPValidateDecoderConfig(&config));
          idec = WebPIDecode(webp_data, webp_size, &config);
          WebPFreeDecBuffer(&config.output);
        }
      }
      if (dec_mode == 0) {
        IDecodeImage(webp_data, webp_size, idec, &rnd, min_len, max_len);
      } else {
        IUpdateImage(webp_data, webp_size, idec, &rnd, min_len, max_len);
      }
      uint8_t* const tmp_ptr =
          WebPIDecGetYUVA(idec, &last_y, &iu, &iv, &ia, &iwidth, &iheight,
                          &istride, &iuv_stride, &ia_stride);
      if (into == 0) {
        iyuv = tmp_ptr;
      } else {
        ASSERT_EQ(iyuv, tmp_ptr);
      }
      CheckDecodedArea(*idec, iwidth, iheight, last_y, external_memory_type);
      if (into) {
        WebPIDelete(idec);  // delete early, to check buffer lifespan.
      }
      TestImgBitStream(mode, yuv, iyuv, u, iu, v, iv, a, ia, stride, istride,
                       uv_stride, iuv_stride, a_stride, ia_stride, width,
                       iwidth, height, iheight, flip);
      ASSERT_EQ(last_y, iheight);
      if (into) {
        delete[] iyuv;
      } else {
        WebPIDelete(idec);
      }
      WebPFreeDecBuffer(&buffer);
    }
  }
  free(yuv);
}

class TestIDecode : public ::testing::TestWithParam<std::string> {};

inline void RunIDecodeTest(const std::string& filename, int num_trial,
                           int min_len, int max_len) {
  std::string out;
  testing::ReadTestFileToStringOrDie(filename, &out);
  const int webp_size = out.size();
  const uint8_t* webp_data = reinterpret_cast<const uint8_t*>(out.data());

  for (int m = MODE_RGB; m < MODE_YUV; ++m) {
    WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(m);
    if (WebPIsRGB4444Mode(mode) || mode == MODE_RGB_565 ||
        WebPIsPremultipliedMode(mode)) {
      continue;
    }
    DecodeAndCompareRGB(webp_data, webp_size, mode, 0, num_trial, min_len,
                        max_len);
    DecodeAndCompareRGB(webp_data, webp_size, mode, 1, num_trial, min_len,
                        max_len);
  }
  for (int m = MODE_YUV; m <= MODE_YUVA; ++m) {
    WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(m);
    DecodeAndCompareYUVA(webp_data, webp_size, mode, 0, num_trial, min_len,
                         max_len);
    DecodeAndCompareYUVA(webp_data, webp_size, mode, 1, num_trial, min_len,
                         max_len);
  }

  // Decode full image in one go.
  for (int m = MODE_RGB; m < MODE_YUV; ++m) {
    WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(m);
    if (WebPIsRGB4444Mode(mode) || mode == MODE_RGB_565 ||
        WebPIsPremultipliedMode(mode)) {
      continue;
    }
    DecodeAndCompareRGB(webp_data, webp_size, mode, 0, 1, webp_size, webp_size);
    DecodeAndCompareRGB(webp_data, webp_size, mode, 1, 1, webp_size, webp_size);
  }
  for (int m = MODE_YUV; m <= MODE_YUVA; ++m) {
    WEBP_CSP_MODE mode = static_cast<WEBP_CSP_MODE>(m);
    DecodeAndCompareYUVA(webp_data, webp_size, mode, 0, 1, webp_size,
                         webp_size);
    DecodeAndCompareYUVA(webp_data, webp_size, mode, 1, 1, webp_size,
                         webp_size);
  }
}

inline void TestIDecProgress(const uint8_t* data, uint32_t data_size,
                             uint32_t partition1_offset, WEBP_CSP_MODE mode,
                             int dec_mode, int into) {
  int width, height, stride, uv_stride = 0;
  uint8_t *output = nullptr, *u = nullptr, *v = nullptr;
  switch (mode) {
    case MODE_RGB:
      output = WebPDecodeRGB(data, data_size, &width, &height);
      stride = width * kModeBpp[mode];
      break;
    case MODE_YUV:
      output = WebPDecodeYUV(data, data_size, &width, &height, &u, &v, &stride,
                             &uv_stride);
      break;
    default:
      FAIL() << "Unsupported mode";
  }
  ASSERT_NE(output, nullptr);

  WebPDecBuffer buffer;
  CHECK(WebPInitDecBuffer(&buffer));
  WebPIDecoder* idec;
  int istride, iuv_stride = 0;
  uint8_t *ioutput = nullptr, *iu = nullptr, *iv = nullptr;
  if (!into) {
    buffer.colorspace = mode;
    idec = WebPINewDecoder(&buffer);
  } else {
    if (mode == MODE_YUV) {
      istride = width + 5;
      iuv_stride = ((width + 1) / 2) + 7;
      const int luma_size = istride * height;
      const int uv_size = iuv_stride * ((height + 1) / 2);
      ioutput = new uint8_t[luma_size + 2 * uv_size];
      iu = ioutput + luma_size;
      iv = iu + uv_size;
      idec = WebPINewYUVA(ioutput, luma_size, istride, iu, uv_size, iuv_stride,
                          iv, uv_size, iuv_stride, nullptr, 0, 0);
    } else {
      istride = width * kModeBpp[mode] + 3;
      int rgb_size = istride * height + 11;
      ioutput = new uint8_t[rgb_size];
      idec = WebPINewRGB(mode, ioutput, rgb_size, istride);
    }
  }
  ASSERT_NE(idec, nullptr);

  int y_idx = -1;
  uint32_t bytes_done = 0;
  while (bytes_done < data_size) {
    // Decode 1 byte at a time.
    VP8StatusCode status;
    if (dec_mode == 0) {
      status = WebPIAppend(idec, data + bytes_done, 1);
    } else {
      status = WebPIUpdate(idec, data, bytes_done + 1);
    }
    ASSERT_TRUE(status == VP8_STATUS_OK || status == VP8_STATUS_SUSPENDED)
        << "Decode status " << status;

    int new_y_idx = -1;
    int iwidth = -1, iheight = -1;
    uint8_t* tmp_ptr = nullptr;
    switch (mode) {
      case MODE_RGB:
        tmp_ptr = WebPIDecGetRGB(idec, &new_y_idx, &iwidth, &iheight, &istride);
        break;
      case MODE_YUV:
        tmp_ptr = WebPIDecGetYUV(idec, &new_y_idx, &iu, &iv, &iwidth, &iheight,
                                 &istride, &iuv_stride);
        break;
      default:
        FAIL() << "Unsupported mode";
    }

    if (bytes_done + 1 == partition1_offset) {
      // State should be STATE_VP8_DATA now, and STATE_VP8_PARTS0 before.
      EXPECT_EQ(-1, y_idx);
      EXPECT_LE(0, new_y_idx);
    }

    if (new_y_idx != -1) {
      if (!into) {
        ioutput = tmp_ptr;
      } else {
        EXPECT_EQ(tmp_ptr, ioutput);
      }
      EXPECT_GE(new_y_idx, y_idx);
      EXPECT_LE(new_y_idx, iheight)
          << "new_y_idx: " << new_y_idx << " y_idx: " << y_idx
          << " iheight: " << iheight;

      if (new_y_idx > y_idx) {
        TestImgBitStream(mode, output, ioutput, u, iu, v, iv, nullptr, nullptr,
                         stride, istride, uv_stride, iuv_stride, 0, 0, width,
                         iwidth, new_y_idx, new_y_idx, 0);
      }
      CheckDecodedArea(*idec, iwidth, iheight, new_y_idx, into ? 1 : 0);
      y_idx = new_y_idx;
    } else {
      ASSERT_EQ(tmp_ptr, nullptr);
      ASSERT_EQ(-1, iwidth);
      ASSERT_EQ(-1, iheight);
    }
    bytes_done++;
  }
  WebPIDelete(idec);
  free(output);
  if (into) {
    delete[] ioutput;
  }
  WebPFreeDecBuffer(&buffer);
}

struct IDecProgressTestCase {
  const char* filename;
  uint32_t partition1_offset;
};

inline void RunIDecProgressTests(const IDecProgressTestCase cases[],
                                 size_t num_cases) {
  for (int into = 0; into <= 1; ++into) {
    for (size_t i = 0; i < num_cases; ++i) {
      std::string out;
      testing::ReadTestFileToStringOrDie(cases[i].filename, &out);
      const uint32_t webp_size = out.size();
      const uint8_t* webp_data = reinterpret_cast<const uint8_t*>(out.data());

      TestIDecProgress(webp_data, webp_size, cases[i].partition1_offset,
                       MODE_RGB, 0, into);
      TestIDecProgress(webp_data, webp_size, cases[i].partition1_offset,
                       MODE_YUV, 0, into);
      TestIDecProgress(webp_data, webp_size, cases[i].partition1_offset,
                       MODE_RGB, 1, into);
      TestIDecProgress(webp_data, webp_size, cases[i].partition1_offset,
                       MODE_YUV, 1, into);
    }
  }
}

#endif  // WEBP_TESTS_TEST_IDEC_H_
