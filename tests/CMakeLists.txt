#  Copyright (c) 2026 Google LLC
#
#  Use of this source code is governed by a BSD-style license
#  that can be found in the COPYING file in the root of the source
#  tree. An additional intellectual property rights grant can be found
#  in the file PATENTS.  All contributing project authors may
#  be found in the AUTHORS file in the root of the source tree.

enable_language(CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

set(FETCHCONTENT_QUIET FALSE)

# Download the open-source test data repository before running the tests.
FetchContent_Declare(
  libwebp_test_data
  GIT_REPOSITORY https://chromium.googlesource.com/webm/libwebp-test-data
  GIT_TAG 06ddd96e276c2c638a72d39d3c0f340afd61978c
  GIT_PROGRESS TRUE)
FetchContent_MakeAvailable(libwebp_test_data)

function(webp_download_testdata FILENAME URL SHA256)
  set(dst "${libwebp_test_data_SOURCE_DIR}/${FILENAME}")
  file(
    DOWNLOAD "${URL}" "${dst}"
    EXPECTED_HASH SHA256=${SHA256}
    TLS_VERIFY ON
    STATUS dl_status)
  list(GET dl_status 0 status_code)
  if(NOT status_code EQUAL 0)
    list(GET dl_status 1 status_msg)
    message(FATAL_ERROR "Failed to download ${FILENAME}: ${status_msg}")
  endif()
endfunction()

string(CONCAT AVIF_DATA_URL
              "https://raw.githubusercontent.com/AOMediaCodec/libavif/"
              "78ac30a4e94b45f5389b9c701fc8fa6ec1ac7a98/tests/data")
string(CONCAT SJPEG_DATA_URL
              "https://raw.githubusercontent.com/webmproject/sjpeg/"
              "dd4d9857c58a25713711a46d37385ad23ca2177e/tests/testdata")
string(CONCAT PAGESPEED_DATA_URL
              "https://raw.githubusercontent.com/apache/"
              "incubator-pagespeed-mod/"
              "2ce278dbbbeeeb6543cf1e970ba47d99726f893a/"
              "test/pagespeed/kernel/image/testdata")
string(CONCAT BLINK_DATA_URL
              "https://raw.githubusercontent.com/chromium/chromium/"
              "23be990cc3f35120728ab5a85a7bcc914a0a253d/"
              "third_party/blink/web_tests/images/resources")

webp_download_testdata(
  "circle-trns-before-plte.png"
  "${AVIF_DATA_URL}/circle-trns-before-plte.png"
  0fb0a963f4552959650079499ac1b4c4081d463892f04b9644f3f1a05dfa508f)
webp_download_testdata(
  "circle-trns-after-plte.png"
  "${AVIF_DATA_URL}/circle-trns-after-plte.png"
  ce764335248751e965239365227608a27a93cea49bfd248794c241ae9f4a67b2)
webp_download_testdata(
  "test_exif_xmp.png"
  "${SJPEG_DATA_URL}/test_exif_xmp.png"
  fa4e4934d767039348b58c1642a2e58c4caf795b573934af618df73932187f95)
webp_download_testdata(
  "icc_xmp_ex.webp"
  "${PAGESPEED_DATA_URL}/webp/icc_xmp_ex.webp"
  659fc0b3c2cded3514206166a1c00a7d925362c242bd9ddf30bd626a40acdc23)
webp_download_testdata(
  "square3loop.GIF"
  "${PAGESPEED_DATA_URL}/gif/square2loop.gif"
  f6ee02ec9ae17b5c5f51b73f39b11ea99e4efa3b58eda63d86b07bdd71b42856)
webp_download_testdata(
  "invalid_truncated_riff.webp"
  "${BLINK_DATA_URL}/truncated2.webp"
  8b8c2c40cebf5fa0aa8f759a01f858c4ab7750e183683d1a0b30b490f1726a0c)
webp_download_testdata(
  "error_vp8_vp8x.webp"
  "${BLINK_DATA_URL}/invalid_vp8_vp8x.webp"
  e24942aa7281c77d94f0ded4ad3ac529b3bac2b3483833774c823ba65d2ad18e)
webp_download_testdata(
  "false_positive_vp8x_alpha_flag.webp"
  "${BLINK_DATA_URL}/webp-animated.webp"
  292753f066add623af1e30bbeeca58f15b3d6d1052e12b13e30f21f8d3c14505)
webp_download_testdata(
  "invalid_anmf_chunk_size.webp"
  "${BLINK_DATA_URL}/invalid-animated-webp.webp"
  a3d901b319e17977495306809f1c6042cadd5f5ec5789f2377fb601739eda16a)
webp_download_testdata(
  "crbug-310257-x_offset_overflow.webp"
  "${BLINK_DATA_URL}/invalid-animated-webp3.webp"
  d76d659fbe1d32084d3ce8b7ddcf9adc66901a970c6f32855600be31b7fce889)
webp_download_testdata(
  "anim_blend_test2.webp"
  "${BLINK_DATA_URL}/webp-animated-semitransparent1.webp"
  6a6fc8eebff3ed2bc5850b077842a4f73cd6518a68ebb424b6ae151c451f9bdc)
webp_download_testdata(
  "anim_blend_test3.webp"
  "${BLINK_DATA_URL}/webp-animated-semitransparent3.webp"
  dedbed5df053e58590b04cf523bf785c3590213ab901899a1de8e5142af071e3)
webp_download_testdata(
  "anim_blend_test4.webp"
  "${BLINK_DATA_URL}/webp-animated-semitransparent4.webp"
  51d62d303fee685645420a0213eb3238bfd7599807d262532b0227cbdf7e20e1)

if(NOT TARGET absl::base)
  find_package(absl QUIET)
endif()
if(NOT TARGET absl::base)
  set(ABSL_PROPAGATE_CXX_STD ON)
  set(ABSL_ENABLE_INSTALL OFF)
  # 20260817.0
  FetchContent_Declare(
    abseil-cpp
    GIT_REPOSITORY https://github.com/abseil/abseil-cpp.git
    GIT_TAG 2065f4ded0558c6f89fee67c8e5228feb4eb960e
    GIT_PROGRESS TRUE)
  FetchContent_MakeAvailable(abseil-cpp)
endif()

if(NOT TARGET GTest::gtest_main)
  find_package(GTest QUIET)
endif()
if(NOT TARGET GTest::gtest_main)
  set(INSTALL_GTEST OFF)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  # v1.18.0
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG 063de7e9578f82b369302001269680b4b1553359
    GIT_PROGRESS TRUE)
  FetchContent_MakeAvailable(googletest)
endif()

if(NOT TARGET yuv)
  set(LIBYUV_DISABLE_JPEG ON CACHE BOOL "" FORCE)
  if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.28")
    FetchContent_Declare(
      libyuv
      EXCLUDE_FROM_ALL
      GIT_REPOSITORY https://chromium.googlesource.com/libyuv/libyuv
      GIT_TAG 6c353fe691509afe8501424e8ac6845712eb6d83
      GIT_PROGRESS TRUE)
    FetchContent_MakeAvailable(libyuv)
  else()
    FetchContent_Declare(
      libyuv
      GIT_REPOSITORY https://chromium.googlesource.com/libyuv/libyuv
      GIT_TAG 6c353fe691509afe8501424e8ac6845712eb6d83
      GIT_PROGRESS TRUE)
    FetchContent_GetProperties(libyuv)
    if(NOT libyuv_POPULATED)
      FetchContent_Populate(libyuv)
      add_subdirectory(${libyuv_SOURCE_DIR} ${libyuv_BINARY_DIR}
                       EXCLUDE_FROM_ALL)
    endif()
  endif()
  target_include_directories(yuv INTERFACE ${libyuv_SOURCE_DIR}/include)
endif()

if(JPEG_FOUND)
  set(WEBP_HAVE_JPEG_ENV 1)
else()
  set(WEBP_HAVE_JPEG_ENV 0)
endif()
if(PNG_FOUND)
  set(WEBP_HAVE_PNG_ENV 1)
else()
  set(WEBP_HAVE_PNG_ENV 0)
endif()
if(TIFF_FOUND)
  set(WEBP_HAVE_TIFF_ENV 1)
else()
  set(WEBP_HAVE_TIFF_ENV 0)
endif()

set(WEBP_TEST_ENV
    "WEBP_BINDIR=${CMAKE_BINARY_DIR}"
    "TEST_ROOT_DIR=${CMAKE_SOURCE_DIR}"
    "TEST_DATA_DIR=${libwebp_test_data_SOURCE_DIR}"
    "TEST_DATA_LOSSLESS_DIR=${libwebp_test_data_SOURCE_DIR}"
    "WEBP_HAVE_JPEG=${WEBP_HAVE_JPEG_ENV}"
    "WEBP_HAVE_PNG=${WEBP_HAVE_PNG_ENV}"
    "WEBP_HAVE_TIFF=${WEBP_HAVE_TIFF_ENV}")

add_library(file_utils STATIC file_utils.cc file_utils.h)
target_include_directories(
  file_utils PUBLIC ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                    ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
target_compile_definitions(
  file_utils
  PRIVATE WEBP_ROOT_DIR="${CMAKE_SOURCE_DIR}"
          WEBP_TEST_DATA_DIR="${libwebp_test_data_SOURCE_DIR}"
          WEBP_TEST_DATA_LOSSLESS_DIR="${libwebp_test_data_SOURCE_DIR}")
target_link_libraries(
  file_utils PUBLIC imagedec imageenc webp webpdsp absl::check absl::strings)

add_library(test_utils STATIC test_utils.cc test_utils.h dec_buffer_utils.h)
target_include_directories(
  test_utils PUBLIC ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                    ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
target_link_libraries(
  test_utils
  PUBLIC file_utils
         imageenc
         webp
         webpdsp
         absl::check
         absl::crc32c
         absl::log
         absl::random_random
         absl::str_format
         absl::strings)

macro(add_webp_c_test TEST_NAME)
  add_executable(${TEST_NAME} ${TEST_NAME}.c)
  target_include_directories(
    ${TEST_NAME} PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                         ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
  target_link_libraries(${TEST_NAME} PRIVATE webp webpdecode webpdsp webpencode
                                             webputils ${ARGN})
  add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
  set_tests_properties(${TEST_NAME} PROPERTIES ENVIRONMENT "${WEBP_TEST_ENV}")
endmacro()

function(add_webp_cc_test TEST_NAME)
  cmake_parse_arguments(ARG "" "SHARD_COUNT" "" ${ARGN})
  add_executable(${TEST_NAME} ${TEST_NAME}.cc)
  target_include_directories(
    ${TEST_NAME} PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                         ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
  target_link_libraries(
    ${TEST_NAME}
    PRIVATE test_utils
            webp
            webpdecode
            webpdsp
            webpencode
            webputils
            GTest::gtest
            ${ARG_UNPARSED_ARGUMENTS})
  if(ARG_SHARD_COUNT AND ARG_SHARD_COUNT GREATER 1)
    math(EXPR _last_shard "${ARG_SHARD_COUNT} - 1")
    foreach(_shard RANGE 0 ${_last_shard})
      set(_shard_name "${TEST_NAME}_shard_${_shard}")
      add_test(NAME ${_shard_name} COMMAND ${TEST_NAME})
      set(_shard_env
          ${WEBP_TEST_ENV} "GTEST_TOTAL_SHARDS=${ARG_SHARD_COUNT}"
          "GTEST_SHARD_INDEX=${_shard}")
      set_tests_properties(${_shard_name} PROPERTIES ENVIRONMENT
                                                     "${_shard_env}")
    endforeach()
  else()
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
    set_tests_properties(${TEST_NAME} PROPERTIES ENVIRONMENT "${WEBP_TEST_ENV}")
  endif()
endfunction()

function(add_webp_gtest TEST_NAME)
  add_webp_cc_test(${TEST_NAME} GTest::gtest_main ${ARGN})
endfunction()

function(add_webp_sh_test TEST_NAME)
  cmake_parse_arguments(ARG "" "SHARD_COUNT" "" ${ARGN})
  if(ARG_SHARD_COUNT AND ARG_SHARD_COUNT GREATER 1)
    math(EXPR _last_shard "${ARG_SHARD_COUNT} - 1")
    foreach(_shard RANGE 0 ${_last_shard})
      set(_shard_name "${TEST_NAME}_shard_${_shard}")
      add_test(NAME ${_shard_name}
               COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/${TEST_NAME}.sh)
      set(_shard_env
          ${WEBP_TEST_ENV} "TEST_TOTAL_SHARDS=${ARG_SHARD_COUNT}"
          "TEST_SHARD_INDEX=${_shard}")
      set_tests_properties(${_shard_name} PROPERTIES ENVIRONMENT
                                                     "${_shard_env}")
    endforeach()
  else()
    add_test(NAME ${TEST_NAME}
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/${TEST_NAME}.sh)
    set_tests_properties(${TEST_NAME} PROPERTIES ENVIRONMENT "${WEBP_TEST_ENV}")
  endif()
endfunction()

add_webp_c_test(bit_test)
add_webp_c_test(dsp_test)

add_webp_cc_test(test_anim_dec_speed webpdemux absl::flags absl::flags_parse
                 absl::time)
add_webp_cc_test(test_rescaler_speed absl::flags absl::flags_parse absl::time)
add_webp_cc_test(test_rgb_yuv_speed imagedec absl::flags absl::flags_parse
                 absl::time)

add_webp_gtest(test_adv_dec absl::flags SHARD_COUNT 4)
add_webp_gtest(test_alpha_dithering absl::cleanup)
add_webp_gtest(test_bits absl::flags absl::time)
add_webp_gtest(test_dec_api)
add_webp_gtest(test_dec_sse2 absl::flags)
add_webp_gtest(test_decode_stride)
add_webp_gtest(test_demux webpdemux absl::cleanup)
add_webp_gtest(test_dsp_speed absl::flags absl::time SHARD_COUNT 32)
add_webp_gtest(test_enc imagedec absl::flags absl::str_format)
add_webp_gtest(test_enc_all imagedec absl::flags absl::str_format SHARD_COUNT 4)
add_webp_gtest(test_enc_api imagedec)
add_webp_gtest(test_example_util exampleutil)
add_webp_gtest(test_file_utils imagedec absl::str_format)
add_webp_gtest(test_filters absl::flags absl::time)
add_webp_gtest(test_huffman)
add_webp_gtest(test_idec absl::flags SHARD_COUNT 4)
add_webp_gtest(test_imagedec_api imagedec imageioutil absl::str_format)
if(JPEG_FOUND)
  add_webp_gtest(test_jpegdec imagedec)
endif()
add_webp_gtest(test_lossless absl::flags)
add_webp_gtest(test_lossless_cruncher imagedec SHARD_COUNT 5)
add_webp_gtest(test_lossless_enc_dec imagedec)
add_webp_gtest(test_lossless_enc_dsp)
add_webp_gtest(test_lossless_transforms)
add_webp_gtest(test_near_lossless_enc_dec imagedec SHARD_COUNT 4)
add_webp_gtest(test_palette)
if(PNG_FOUND)
  add_webp_gtest(test_lossless_alpha_cleanup imagedec)
  add_webp_gtest(test_pngdec imagedec imageioutil)
endif()
add_webp_gtest(test_progress_hook imagedec)
add_webp_gtest(test_rescaling imagedec absl::flags absl::str_format SHARD_COUNT
               5)
add_webp_gtest(test_sharpyuv sharpyuv yuv absl::str_format)
if(BUILD_SHARED_LIBS)
  target_sources(test_sharpyuv
                 PRIVATE ${CMAKE_SOURCE_DIR}/sharpyuv/sharpyuv_gamma.c)
endif()
add_webp_gtest(test_stdin exampleutil)
if(WEBP_USE_THREAD)
  add_webp_gtest(test_thread absl::cleanup absl::synchronization)
endif()
if(TIFF_FOUND)
  add_webp_gtest(test_tiffdec imagedec)
endif()
add_webp_gtest(test_vp8 absl::flags)
add_webp_gtest(test_worker_interface absl::synchronization)

add_executable(test_lossless_malloc test_lossless_malloc.cc
                                    ${WEBP_UTILS_COMMON_SRCS}
                                    ${WEBP_UTILS_DEC_SRCS})
target_include_directories(
  test_lossless_malloc PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                               ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
target_compile_definitions(test_lossless_malloc
                           PRIVATE WEBP_MAX_ALLOCABLE_MEMORY=53000000)
if(WEBP_ENABLE_FBOUNDS_SAFETY)
  target_compile_options(test_lossless_malloc
                         PRIVATE $<$<COMPILE_LANGUAGE:C>:-fbounds-safety>)
endif()
target_link_libraries(
  test_lossless_malloc PRIVATE webpdecode webpdspdecode ${WEBP_DEP_LIBRARIES}
                               GTest::gtest GTest::gtest_main)
add_test(NAME test_lossless_malloc COMMAND test_lossless_malloc)
set_tests_properties(test_lossless_malloc PROPERTIES ENVIRONMENT
                                                     "${WEBP_TEST_ENV}")

if(WEBP_BUILD_EXTRAS)
  add_webp_gtest(test_extras_api extras sharpyuv absl::flat_hash_set)
endif()

if(WEBP_BUILD_LIBWEBPMUX)
  add_webp_gtest(test_animcarryover imagedec libwebpmux webpdemux)
  if(BUILD_SHARED_LIBS)
    # test_mux calls internal mux size helpers (ChunkListDiskSize,
    # MuxImageDiskSize, MuxGetRiffSize, MuxGetSynthesizedSize) and
    # test_animencoder calls WebPAnimEncoderRefineRect(), which are not
    # exported from shared builds of libwebpmux.
    add_webp_gtest(test_mux webpdemux)
    target_sources(test_mux PRIVATE ${WEBP_MUX_SRCS})
    add_webp_gtest(test_animencoder webpdemux)
    target_sources(test_animencoder PRIVATE ${WEBP_MUX_SRCS})
    if(WEBP_ENABLE_FBOUNDS_SAFETY)
      target_compile_options(test_mux
                             PRIVATE $<$<COMPILE_LANGUAGE:C>:-fbounds-safety>)
      target_compile_options(test_animencoder
                             PRIVATE $<$<COMPILE_LANGUAGE:C>:-fbounds-safety>)
    endif()
  else()
    add_webp_gtest(test_mux libwebpmux webpdemux)
    add_webp_gtest(test_animencoder libwebpmux webpdemux)
  endif()
  if(WEBP_BUILD_ANIM_UTILS)
    add_webp_gtest(test_animdecoder anim_util webpdemux)
  endif()
endif()

if(WEBP_BUILD_CWEBP)
  add_executable(multi_instance_enc multi_instance.cc)
  target_compile_definitions(multi_instance_enc PRIVATE BUILD_ENC)
  target_include_directories(
    multi_instance_enc PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                               ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
  target_link_libraries(
    multi_instance_enc PRIVATE exampleutil imagedec webp webputils absl::check
                               absl::flags absl::flags_parse)
endif()

if(WEBP_BUILD_DWEBP)
  add_executable(multi_instance_dec multi_instance.cc)
  target_compile_definitions(multi_instance_dec PRIVATE BUILD_DEC)
  target_include_directories(
    multi_instance_dec PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src
                               ${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/src)
  target_link_libraries(
    multi_instance_dec PRIVATE exampleutil imagedec imageenc webputilsdecode
                               absl::check absl::flags absl::flags_parse)
endif()

if(WEBP_BUILD_CWEBP AND WEBP_BUILD_DWEBP)
  add_webp_sh_test(test_alpha)
  add_webp_sh_test(test_encode_all SHARD_COUNT 7)
  add_webp_sh_test(test_encode_webp)
  add_webp_sh_test(test_multi_instance_encode SHARD_COUNT 7)
  add_webp_sh_test(test_pnmdec SHARD_COUNT 5)
  add_webp_sh_test(test_sse2)
  if(JPEG_FOUND AND WEBP_BUILD_WEBPMUX)
    add_webp_sh_test(test_encode_jpg)
  endif()
  if(PNG_FOUND AND WEBP_BUILD_WEBPINFO AND WEBP_BUILD_WEBPMUX)
    add_webp_sh_test(test_encode_png)
  endif()
  if(TIFF_FOUND)
    add_webp_sh_test(test_encode_tiff)
  endif()
endif()

if(WEBP_BUILD_DWEBP)
  add_webp_sh_test(test_decode_lossless)
  add_webp_sh_test(test_decode_webp)
  add_webp_sh_test(test_multi_instance_decode)
endif()

if(WEBP_BUILD_EXTRAS AND WEBP_BUILD_CWEBP AND WEBP_BUILD_DWEBP)
  add_webp_sh_test(test_cruncher SHARD_COUNT 8)
  add_webp_sh_test(test_encode SHARD_COUNT 16)
  add_webp_sh_test(test_encode_near_lossless SHARD_COUNT 5)
  add_webp_sh_test(test_extras)
  if(PNG_FOUND)
    add_webp_sh_test(test_decode_output_modes SHARD_COUNT 6)
  endif()
endif()

if(WEBP_BUILD_WEBPINFO)
  add_webp_gtest(test_webpinfo_unit exampleutil imageioutil)
  add_webp_sh_test(test_webpinfo SHARD_COUNT 10)
endif()

if(WEBP_BUILD_WEBPMUX)
  add_webp_sh_test(test_webpmux)
endif()

if(WEBP_BUILD_IMG2WEBP
   AND WEBP_BUILD_CWEBP
   AND WEBP_BUILD_DWEBP
   AND WEBP_BUILD_WEBPMUX)
  add_webp_sh_test(test_img2webp)
endif()

if(WEBP_BUILD_ANIM_UTILS)
  add_webp_sh_test(test_anim_dump)
endif()

if(WEBP_BUILD_ANIM_UTILS AND WEBP_BUILD_GIF2WEBP)
  add_webp_sh_test(test_anim_diff)
  if(WEBP_BUILD_WEBPMUX)
    add_webp_sh_test(test_gif2webp_options)
  endif()
endif()

if(PNG_FOUND
   AND WEBP_BUILD_CWEBP
   AND WEBP_BUILD_DWEBP
   AND WEBP_BUILD_WEBPINFO
   AND WEBP_BUILD_WEBPMUX
   AND WEBP_BUILD_GIF2WEBP
   AND WEBP_BUILD_ANIM_UTILS
   AND WEBP_BUILD_IMG2WEBP
   AND WEBP_BUILD_EXTRAS)
  add_webp_sh_test(test_unicode)
endif()

if(TARGET vwebp AND TARGET vwebp_sdl)
  add_webp_sh_test(test_vwebp)
endif()
