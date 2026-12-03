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
          WEBP_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}"
          WEBP_TEST_DATA_LOSSLESS_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(
  file_utils PUBLIC imagedec imageenc webp webpdsp absl::check absl::strings)

add_library(test_utils STATIC test_utils.cc test_utils.h)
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

macro(add_webp_cc_test TEST_NAME)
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
            ${ARGN})
  add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
  set_tests_properties(${TEST_NAME} PROPERTIES ENVIRONMENT "${WEBP_TEST_ENV}")
endmacro()

macro(add_webp_gtest TEST_NAME)
  add_webp_cc_test(${TEST_NAME} GTest::gtest_main ${ARGN})
endmacro()

add_webp_gtest(test_file_utils imagedec absl::str_format)
