// Copyright 2012 Google Inc.
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Author: skal@google.com (Pascal Massimino)
//
// Useful functions and defines for tests

#include "tests/test_utils.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

#include "absl/crc/crc32c.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/random/random.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "imageio/image_enc.h"
#include "src/dec/common_dec.h"
#include "src/dec/webpi_dec.h"
#include "src/dsp/cpu.h"
#include "src/dsp/dsp.h"
#include "src/dsp/lossless.h"
#include "src/webp/decode.h"
#include "src/webp/encode.h"
#include "src/webp/mux_types.h"
#include "tests/file_utils.h"

//------------------------------------------------------------------------------

int WebPIsRGB4444Mode(WEBP_CSP_MODE mode) {
  return (mode == MODE_RGBA_4444 || mode == MODE_rgbA_4444);
}

const int kModeBpp[] =  // taken from dec/buffer.c
    {3, 4, 3, 4, 4, 2, 2, 4, 4, 4, 2, 1, 1};

const char* const kModeNames[] = {
    "MODE_RGB",       "MODE_RGBA",    "MODE_BGR",  "MODE_BGRA", "MODE_ARGB",
    "MODE_RGBA_4444", "MODE_RGB_565", "MODE_rgbA", "MODE_bgrA", "MODE_Argb",
    "MODE_rgbA_4444", "MODE_YUV",     "MODE_YUVA",
    "MODE_LAST"  // <- 13
};

//------------------------------------------------------------------------------

static VP8CPUInfo kBaseGetInfo = NULL;

// We need to generate two function addresses to avoid collision. We call the
// *Init() with the first one and process afterward with the regular one
static int FakeGetInfo(CPUFeature feature) { return kBaseGetInfo(feature); }

void ResetDSPFunctionPointers() {
  if (kBaseGetInfo == NULL) {
    kBaseGetInfo = VP8GetCPUInfo;  // init once
  }
  VP8GetCPUInfo = &FakeGetInfo;
  WebPInitAlphaProcessing();
  VP8EncDspCostInit();
  VP8DspInit();
  VP8SSIMDspInit();
  VP8EncDspInit();
  VP8FiltersInit();
  VP8LDspInit();
  VP8LEncDspInit();
  WebPRescalerDspInit();
  WebPInitYUV444Converters();
  WebPInitUpsamplers();
  WebPInitSamplers();
  WebPInitConvertARGBToYUV();

  VP8GetCPUInfo = kBaseGetInfo;  // should make sure everything is re-inited
  VP8ITransform = NULL;
  VP8FTransform = NULL;
  VP8FTransform2 = NULL;
  VP8FTransformWHT = NULL;
  VP8EncPredLuma4 = NULL;
  VP8EncPredLuma16 = NULL;
  VP8EncPredChroma8 = NULL;
  VP8SSE16x16 = NULL;
  VP8SSE16x8 = NULL;
  VP8SSE8x8 = NULL;
  VP8SSE4x4 = NULL;
  VP8TDisto4x4 = NULL;
  VP8TDisto16x16 = NULL;
  VP8Mean16x4 = NULL;
  VP8Copy4x4 = NULL;
  VP8Copy16x8 = NULL;
  VP8EncQuantizeBlock = NULL;
  VP8EncQuantize2Blocks = NULL;
  VP8EncQuantizeBlockWHT = NULL;
  VP8CollectHistogram = NULL;
  VP8SetResidualCoeffs = NULL;
  VP8GetResidualCost = NULL;
  VP8Transform = NULL;
  VP8TransformAC3 = NULL;
  VP8TransformUV = NULL;
  VP8TransformDC = NULL;
  VP8TransformDCUV = NULL;
  VP8TransformWHT = NULL;
  VP8SimpleVFilter16 = NULL;
  VP8SimpleHFilter16 = NULL;
  VP8SimpleVFilter16i = NULL;
  VP8SimpleHFilter16i = NULL;
  VP8VFilter16 = NULL;
  VP8HFilter16 = NULL;
  VP8VFilter8 = NULL;
  VP8HFilter8 = NULL;
  VP8VFilter16i = NULL;
  VP8HFilter16i = NULL;
  VP8VFilter8i = NULL;
  VP8HFilter8i = NULL;
  memset(WebPUpsamplers, 0, MODE_LAST * sizeof(WebPUpsamplers[0]));
  memset(WebPSamplers, 0, MODE_LAST * sizeof(WebPSamplers[0]));
  memset(WebPYUV444Converters, 0, MODE_LAST * sizeof(WebPYUV444Converters[0]));

  WebPConvertARGBToY = NULL;
  WebPConvertARGBToUV = NULL;
  WebPConvertRGBA32ToUV = NULL;
  WebPConvertRGBToY = NULL;
  WebPConvertBGRToY = NULL;

  WebPRescalerImportRowExpand = NULL;
  WebPRescalerImportRowShrink = NULL;
  WebPRescalerExportRowExpand = NULL;
  WebPRescalerExportRowShrink = NULL;

  WebPApplyAlphaMultiply = NULL;
  WebPApplyAlphaMultiply4444 = NULL;
  WebPDispatchAlpha = NULL;
  WebPDispatchAlphaToGreen = NULL;
  WebPMultARGBRow = NULL;
  WebPMultRow = NULL;

  WebPExtractAlpha = NULL;
  WebPExtractGreen = NULL;

  WebPPackRGB = NULL;
  WebPHasAlpha8b = NULL;
  WebPHasAlpha32b = NULL;
  WebPAlphaReplace = NULL;

  memset(VP8PredChroma8, 0, NUM_B_DC_MODES * sizeof(VP8PredChroma8[0]));
  memset(VP8PredLuma4, 0, NUM_BMODES * sizeof(VP8PredLuma4[0]));
  memset(VP8PredLuma16, 0, NUM_B_DC_MODES * sizeof(VP8PredLuma16[0]));
#if 0
  // These pointers can't be reset to NULL because they are declared 'const'
  // (just because we don't have alternate implementation yet).
  // This must be updated if they are ever de-constified.
  VP8ksclip1 = NULL;
  VP8ksclip2 = NULL;
  VP8kclip1 = NULL;
  VP8kabs0 = NULL;
#endif

  VP8SSIMGet = NULL;
  VP8SSIMGetClipped = NULL;
  VP8AccumulateSSE = NULL;

  VP8DitherCombine8x8 = NULL;

  VP8LBundleColorMap = NULL;

  memset(VP8LPredictors, 0, 16 * sizeof(VP8LPredictors[0]));
  memset(VP8LPredictorsAdd, 0, sizeof(VP8LPredictorsAdd));
  memset(VP8LPredictorsAdd_C, 0, sizeof(VP8LPredictorsAdd_C));
}

//------------------------------------------------------------------------------

namespace {

const VP8CPUInfo LibGetCPUInfo = VP8GetCPUInfo;

int GetCPUInfoNoSSE41(CPUFeature feature) {
  if (feature == kSSE4_1 || feature == kAVX || feature == kAVX2) return 0;
  return LibGetCPUInfo(feature);
}

int GetCPUInfoNoAVX(CPUFeature feature) {
  if (feature == kAVX || feature == kAVX2) return 0;
  return LibGetCPUInfo(feature);
}

int GetCPUInfoNoAVX2(CPUFeature feature) {
  if (feature == kAVX2) return 0;
  return LibGetCPUInfo(feature);
}

int GetCPUInfoForceSlowSSSE3(CPUFeature feature) {
  if (feature == kSlowSSSE3 && LibGetCPUInfo(kSSE3)) {
    return 1;  // we have SSE3 -> force SlowSSSE3
  }
  return LibGetCPUInfo(feature);
}

int GetCPUInfoOnlyC(CPUFeature feature) { return false; }

}  //  namespace

#if defined(WEBP_USE_NEON)
// With WEBP_NEON_OMIT_C_CODE the function pointers should still be set when
// using GetCPUInfoOnlyC().
const VP8CPUInfo kCPUInfosArm[2] = {GetCPUInfoOnlyC, LibGetCPUInfo};
#else
const VP8CPUInfo kCPUInfosX86[6] = {GetCPUInfoOnlyC,   GetCPUInfoForceSlowSSSE3,
                                    GetCPUInfoNoSSE41, GetCPUInfoNoAVX,
                                    GetCPUInfoNoAVX2,  LibGetCPUInfo};
#endif

//------------------------------------------------------------------------------
// I/O

int Dither(int value, int upper_bits) {
  // Replicates 'upper_bits' bits to the '8-upper_bits' lower ones.
  const int num_low_bits = 8 - upper_bits;
  const int useful_bits = ((value & 0xff) >> num_low_bits) << num_low_bits;
  return useful_bits | (useful_bits >> upper_bits);
}

int Remultiply(int value, int alpha) {
  if (alpha > 0) {
    const int v = (value * 255 + alpha / 2) / alpha;
    return (v > 255) ? 255 : v;
  } else {
    return value;
  }
}

void RemultiplyBuffer(uint8_t* rgba, int width, int height, int stride) {
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {  // re-multiply RGB by alpha
      const int alpha = rgba[4 * x + 3];
      for (int i = 0; i < 3; ++i) {
        rgba[4 * x + i] = Remultiply(rgba[4 * x + i], alpha);
      }
    }
    rgba += stride;
  }
}

void RGBA4444ToARGB(const WebPDecBuffer& in, WebPPicture* const out) {
  CHECK(WebPIsRGB4444Mode(in.colorspace));
  const int width = in.width;
  const int height = in.height;
  const uint8_t* in_rgba4444 = in.u.RGBA.rgba;
  const int in_stride = in.u.RGBA.stride;
  CHECK_GE(in_stride, kModeBpp[in.colorspace] * width);
  WebPPictureFree(out);
  out->width = width;
  out->height = height;
  out->use_argb = 1;
  CHECK(WebPPictureAlloc(out));
  uint32_t* out_argb = out->argb;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int rg = in_rgba4444[2 * x + 0];
      const int ba = in_rgba4444[2 * x + 1];
      // convert rgba4444 to argb
      const uint32_t r = Dither(rg, 4);       // red, 4 bits
      const uint32_t g = Dither(rg << 4, 4);  // green, 4 bits
      const uint32_t b = Dither(ba, 4);       // blue, 4 bits
      const uint32_t a = Dither(ba << 4, 4);  // alpha, 4 bits
      out_argb[x] = (a << 24) | (r << 16) | (g << 8) | (b << 0);
    }
    in_rgba4444 += in_stride;
    out_argb += out->argb_stride;
  }
  if (in.colorspace == MODE_rgbA_4444) {
    RemultiplyBuffer(reinterpret_cast<uint8_t*>(out->argb), width, height,
                     out->argb_stride * sizeof(uint32_t));
  }
}

void RGB565ToARGB(const WebPDecBuffer& in, WebPPicture* const out) {
  CHECK_EQ(in.colorspace, MODE_RGB_565);
  const int width = in.width;
  const int height = in.height;
  const uint8_t* in_rgb565 = in.u.RGBA.rgba;
  const int in_stride = in.u.RGBA.stride;
  CHECK_GE(in_stride, kModeBpp[MODE_RGB_565] * width);
  WebPPictureFree(out);
  out->width = width;
  out->height = height;
  out->use_argb = 1;
  CHECK(WebPPictureAlloc(out));
  uint32_t* out_argb = out->argb;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int rg = in_rgb565[2 * x + 0];
      const int gb = in_rgb565[2 * x + 1];
      // convert rgb565 to rgb888
      const uint32_t r = Dither(rg, 5);                     // red, 5bits
      const uint32_t g = Dither((rg << 5) | (gb >> 3), 6);  // green, 6bits
      const uint32_t b = Dither(gb << 3, 5);                // blue, 5bits
      out_argb[x] = 0xff000000u | (r << 16) | (g << 8) | (b << 0);
    }
    in_rgb565 += in_stride;
    out_argb += out->argb_stride;
  }
}

bool SavePNG(const WebPDecBuffer* const pic, const std::string& name) {
  const WEBP_CSP_MODE csp = pic->colorspace;
  WebPPicture out;
  CHECK(WebPPictureInit(&out));
  if (csp == MODE_RGB || csp == MODE_BGR || csp == MODE_RGBA ||
      csp == MODE_BGRA || csp == MODE_rgbA || csp == MODE_bgrA) {
    if (csp == MODE_rgbA || csp == MODE_bgrA) {
      RemultiplyBuffer(pic->u.RGBA.rgba, pic->width, pic->height,
                       pic->u.RGBA.stride);
    }
    return WebPSaveImage(pic, PNG, name.c_str());
  } else if (WebPIsRGB4444Mode(csp) || csp == MODE_RGB_565) {
    if (WebPIsRGB4444Mode(csp)) {
      RGBA4444ToARGB(*pic, &out);
    } else {
      RGB565ToARGB(*pic, &out);
    }
    for (int y = 0; y < out.height; ++y) {
      uint32_t* const row = out.argb + y * out.argb_stride;
      for (int x = 0; x < out.width; ++x) {
        const uint32_t v = row[x];
        uint8_t* const rgba = reinterpret_cast<uint8_t*>(&row[x]);
        rgba[0] = (v >> 16) & 0xff;
        rgba[1] = (v >> 8) & 0xff;
        rgba[2] = (v >> 0) & 0xff;
        rgba[3] = (v >> 24) & 0xff;
      }
    }
    WebPDecBuffer buf;
    CHECK(WebPInitDecBuffer(&buf));
    buf.colorspace = MODE_RGBA;
    buf.width = out.width;
    buf.height = out.height;
    buf.is_external_memory = 1;
    buf.u.RGBA.rgba = reinterpret_cast<uint8_t*>(out.argb);
    buf.u.RGBA.stride = out.argb_stride * sizeof(uint32_t);
    buf.u.RGBA.size = static_cast<size_t>(buf.u.RGBA.stride) * out.height;
    const bool ok = WebPSaveImage(&buf, PNG, name.c_str());
    WebPPictureFree(&out);
    return ok;
  } else {
    LOG(INFO) << "Unsupported CSP for saving PNG: " << csp;
    return true;
  }
}

bool SaveCroppedPNG(const WebPDecBuffer* const pic, int top, int left,
                    int width, int height, const std::string& name) {
  const WEBP_CSP_MODE mode = pic->colorspace;
  WebPDecBuffer tmp;
  WebPCopyDecBuffer(pic, &tmp);
  if (WebPIsRGBMode(mode)) {
    const size_t offset = top * tmp.u.RGBA.stride + left * kModeBpp[mode];
    tmp.u.RGBA.rgba += offset;
    tmp.u.RGBA.size -= offset;
  } else {
    const int uv_top = (top + 1) >> 1;
    const int uv_left = (left + 1) >> 1;
    const int y_offset = top * tmp.u.YUVA.y_stride + left;
    const int u_offset = uv_top * tmp.u.YUVA.u_stride + uv_left;
    const int v_offset = uv_top * tmp.u.YUVA.v_stride + uv_left;
    const int a_offset = top * tmp.u.YUVA.a_stride + left;
    tmp.u.YUVA.y += y_offset;
    tmp.u.YUVA.u += u_offset;
    tmp.u.YUVA.v += v_offset;
    tmp.u.YUVA.y_size -= y_offset;
    tmp.u.YUVA.u_size -= u_offset;
    tmp.u.YUVA.v_size -= v_offset;
    if (tmp.u.YUVA.a != NULL) {
      tmp.u.YUVA.a += a_offset;
      tmp.u.YUVA.a_size -= a_offset;
    }
  }
  tmp.width = width;
  tmp.height = height;
  return SavePNG(&tmp, name);
}

//------------------------------------------------------------------------------
// Picture/Plane comparators

int GetMaxAbsDiff(const WebPDecoderConfig* const config,
                  const WebPDecBuffer* const ref, bool include_boundary,
                  int snap_unit, bool dump) {
  const WebPDecBuffer* const decoded = &config->output;
  CHECK_GE(ref->width, decoded->width);
  CHECK_GE(ref->height, decoded->height);
  CHECK_EQ(config->options.crop_width, decoded->width);
  CHECK_EQ(config->options.crop_height, decoded->height);
  const int top = config->options.crop_top & ~snap_unit;
  const int left = config->options.crop_left & ~snap_unit;
  int max_error = 0;
  if (!WebPIsRGBMode(decoded->colorspace)) {
    const WebPYUVABuffer* const buf1 = &ref->u.YUVA;
    WebPYUVABuffer buf2 = decoded->u.YUVA;
    if (config->options.flip) {
      buf2.y += (decoded->height - 1) * buf2.y_stride;
      buf2.y_stride = -buf2.y_stride;
      buf2.u += (((decoded->height + 1) >> 1) - 1) * buf2.u_stride;
      buf2.u_stride = -buf2.u_stride;
      buf2.v += (((decoded->height + 1) >> 1) - 1) * buf2.v_stride;
      buf2.v_stride = -buf2.v_stride;
      if (buf2.a != NULL) {
        buf2.a += (decoded->height - 1) * buf2.a_stride;
        buf2.a_stride = -buf2.a_stride;
      }
    }
    // luma
    const int y_offset = top * buf1->y_stride + left;
    for (int y = 0; y < decoded->height; ++y) {
      const uint8_t* const y1 = buf1->y + y * buf1->y_stride + y_offset;
      const uint8_t* const y2 = buf2.y + y * buf2.y_stride;
      for (int i = 0; i < decoded->width; ++i) {
        const int error = abs(y1[i] - y2[i]);
        max_error = std::max(error, max_error);
      }
    }
    // chroma
    const int u_offset = ((top + 1) >> 1) * buf1->u_stride + ((left + 1) >> 1);
    const int v_offset = ((top + 1) >> 1) * buf1->v_stride + ((left + 1) >> 1);
    for (int y = 0; y < ((decoded->height + 1) >> 1); ++y) {
      const uint8_t* const u1 = buf1->u + y * buf1->u_stride + u_offset;
      const uint8_t* const v1 = buf1->v + y * buf1->v_stride + v_offset;
      const uint8_t* const u2 = buf2.u + y * buf2.u_stride;
      const uint8_t* const v2 = buf2.v + y * buf2.v_stride;
      for (int i = 0; i < ((decoded->width + 1) >> 1); ++i) {
        const int u_error = abs(u1[i] - u2[i]);
        const int v_error = abs(v1[i] - v2[i]);
        max_error = std::max(u_error, max_error);
        max_error = std::max(v_error, max_error);
      }
    }
    // alpha
    if (decoded->colorspace == MODE_YUVA) {
      CHECK(buf2.a != NULL);
      const int a_offset = top * buf1->a_stride + left;
      for (int y = 0; y < decoded->height; ++y) {
        const uint8_t* const a1 = buf1->a + y * buf1->a_stride + a_offset;
        const uint8_t* const a2 = buf2.a + y * buf2.a_stride;
        for (int i = 0; i < decoded->width; ++i) {
          const int error = abs(a1[i] - a2[i]);
          max_error = std::max(error, max_error);
        }
      }
    }
  } else {
    const int boundary = include_boundary ? 0 : 1;
    const WebPRGBABuffer* const buf1 = &ref->u.RGBA;
    WebPRGBABuffer buf2 = decoded->u.RGBA;
    const int channels = kModeBpp[decoded->colorspace];
    if (config->options.flip) {
      buf2.rgba += (decoded->height - 1) * buf2.stride;
      buf2.stride = -buf2.stride;
    }
    const int offset = top * buf1->stride + left * channels;
    for (int y = boundary; y < decoded->height - boundary; ++y) {
      const uint8_t* const ptr1 = buf1->rgba + y * buf1->stride + offset;
      const uint8_t* const ptr2 = buf2.rgba + y * buf2.stride;
      for (int i = boundary * channels;
           i < (decoded->width - boundary) * channels; ++i) {
        const int error = abs(ptr1[i] - ptr2[i]);
        max_error = std::max(error, max_error);
      }
    }
  }

  if (dump && max_error > 0) {
    static int count = 0;
    SaveCroppedPNG(ref, top, left, decoded->width, decoded->height,
                   absl::StrFormat("ref%d.png", count));
    SavePNG(decoded, absl::StrFormat("dec%d.png", count));
    printf("Saved image #%d (max_diff=%d)\n", count, max_error);
    ++count;
  }
  return max_error;
}

bool ComparePlane(const uint8_t* src1, const uint8_t* src2, int stride1,
                  int stride2, int length, int height) {
  CHECK_GE(stride1, length);
  CHECK_GE(stride2, length);

  for (int y = 0; y < height; y++) {
    if (memcmp(src1 + y * stride1, src2 + y * stride2, length)) {
      LOG(ERROR) << "Error at line " << y << "/" << height;
      return false;
    }
  }
  return true;
}

bool CompareARGBPlane(const uint32_t* src1, const uint32_t* src2, int stride1,
                      int stride2, int width, int height, bool exact) {
  for (int y = 0; y < height; ++y, src1 += stride1, src2 += stride2) {
    for (int x = 0; x < width; ++x) {
      uint32_t v1 = src1[x], v2 = src2[x];
      if (!exact) {
        if ((v1 & 0xff000000u) == 0 || (v2 & 0xff000000u) == 0) {
          // only keep alpha for comparison for fully transparent area
          v1 &= 0xff000000u;
          v2 &= 0xff000000u;
        }
      }
      if (v1 != v2) {
        LOG(ERROR) << "Different ARGB values " << v1 << " and " << v2
                   << " at position y: " << y << ", x: " << x;
        return false;
      }
    }
  }
  return true;
}

//------------------------------------------------------------------------------

int WebPStringWrite(const uint8_t* data, size_t data_size,
                    const WebPPicture* const picture) {
  if (data_size) {
    std::string* const out = static_cast<std::string*>(picture->custom_ptr);
    out->append(reinterpret_cast<const char*>(data), data_size);
  }
  return 1;
}

//------------------------------------------------------------------------------

bool FillRandom(WebPPicture* const pic, uint32_t seed) {
  if (!WebPPictureAlloc(pic)) return false;

  std::mt19937 rnd(seed + (pic->width ^ pic->height) + 1);
  if (pic->use_argb) {
    for (int y = 0; y < pic->height; ++y) {
      for (int x = 0; x < pic->width; ++x) {
        pic->argb[x + y * pic->argb_stride] = absl::Uniform<uint32_t>(rnd);
      }
    }
  } else {
    for (int y = 0; y < pic->height; ++y) {
      for (int x = 0; x < pic->width; ++x) {
        pic->y[x + y * pic->y_stride] = absl::Uniform<int32_t>(rnd, 0, 256);
      }
      if (!(y & 1)) {
        for (int x = 0; x < (pic->width + 1) / 2; ++x) {
          pic->u[x + (y >> 1) * pic->uv_stride] =
              absl::Uniform<int32_t>(rnd, 0, 256);
          pic->v[x + (y >> 1) * pic->uv_stride] =
              absl::Uniform<int32_t>(rnd, 0, 256);
        }
      }
      if (pic->a != NULL) {
        for (int x = 0; x < pic->width; ++x) {
          pic->a[x + y * pic->a_stride] = absl::Uniform<int32_t>(rnd, 0, 256);
        }
      }
    }
  }
  return true;
}

void ReadData(const std::string& filename, WebPData* data) {
  CHECK(data != nullptr);

  std::string data_str;
  testing::ReadTestFileToStringOrDie(filename, &data_str);

  data->size = data_str.size();
  data->bytes = new uint8_t[data->size];
  memcpy(const_cast<uint8_t*>(data->bytes), data_str.c_str(), data_str.size());
}

std::string GetCRC32C(absl::string_view str) {
  return absl::StrCat(absl::ComputeCrc32c(str));
}

std::string GetCRC32C(const uint8_t* bytes, size_t size) {
  if (size == 0) return GetCRC32C(absl::string_view());
  return GetCRC32C(
      absl::string_view(reinterpret_cast<const char*>(bytes), size));
}

std::string GetCRC32C(const WebPData& data) {
  return GetCRC32C(data.bytes, data.size);
}

//------------------------------------------------------------------------------

std::string GetCPUInfoStr(VP8CPUInfo cpu_info) {
  if (cpu_info == nullptr)
    return std::string("The CPU supports no intrinsics.");
  std::string intrinsics;
  if (cpu_info(kSSE2)) absl::StrAppend(&intrinsics, " SSE2");
  if (cpu_info(kSSE3)) absl::StrAppend(&intrinsics, " SSE3");
  if (cpu_info(kSlowSSSE3)) absl::StrAppend(&intrinsics, " SlowSSSE3");
  if (cpu_info(kSSE4_1)) absl::StrAppend(&intrinsics, " SSE4.1");
  if (cpu_info(kAVX)) absl::StrAppend(&intrinsics, " AVX");
  if (cpu_info(kAVX2)) absl::StrAppend(&intrinsics, " AVX2");
  if (cpu_info(kNEON)) absl::StrAppend(&intrinsics, " NEON");
  if (cpu_info(kMIPS32)) absl::StrAppend(&intrinsics, " MIPS32");
  if (cpu_info(kMIPSdspR2)) absl::StrAppend(&intrinsics, " MIPSdspR2");

  if (intrinsics.empty()) intrinsics = " no intrinsics";
  return absl::StrCat("The CPU supports", intrinsics, ".");
}
