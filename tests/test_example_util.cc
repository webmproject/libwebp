// Copyright 2026 Google LLC
//
// Use of this source code is governed by a BSD-style license
// that can be found in the COPYING file in the root of the source
// tree. An additional intellectual property rights grant can be found
// in the file PATENTS. All contributing project authors may
// be found in the AUTHORS file in the root of the source tree.
// -----------------------------------------------------------------------------
//
// Tests for ExUtilInitCommandLineArguments().

#include <cstddef>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <ios>
#include <string>
#include <vector>

#include "examples/example_util.h"
#include "gtest/gtest.h"

namespace {

constexpr int kMaxArgc = 16384;

struct ScopedCommandLineArguments {
  CommandLineArguments args{};
  ~ScopedCommandLineArguments() { ExUtilDeleteCommandLineArguments(&args); }
};

std::string WriteTempArgsFile(const std::string& name,
                              const std::string& contents) {
  const std::string path =
      (std::filesystem::path(::testing::TempDir()) / name).string();
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  EXPECT_TRUE(out.is_open()) << path;
  out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  out.close();
  EXPECT_TRUE(out.good()) << path;
  return path;
}

TEST(ExampleUtilTest, NullInputs) {
  ScopedCommandLineArguments scoped;
  const char* argv[] = {"-h"};
  EXPECT_FALSE(ExUtilInitCommandLineArguments(1, argv, nullptr));
  EXPECT_FALSE(ExUtilInitCommandLineArguments(1, nullptr, &scoped.args));
}

TEST(ExampleUtilTest, DirectArgumentsNotReadAsFile) {
  {
    ScopedCommandLineArguments scoped;
    const char* argv[] = {"-info"};
    ASSERT_TRUE(ExUtilInitCommandLineArguments(1, argv, &scoped.args));
    EXPECT_EQ(scoped.args.argc, 1);
    EXPECT_STREQ(scoped.args.argv[0], "-info");
    EXPECT_EQ(scoped.args.own_argv, 0);
  }
  {
    ScopedCommandLineArguments scoped;
    const char* argv[] = {"a.webp", "b.webp"};
    ASSERT_TRUE(ExUtilInitCommandLineArguments(2, argv, &scoped.args));
    EXPECT_EQ(scoped.args.argc, 2);
    EXPECT_STREQ(scoped.args.argv[0], "a.webp");
    EXPECT_STREQ(scoped.args.argv[1], "b.webp");
    EXPECT_EQ(scoped.args.own_argv, 0);
  }
  {
    ScopedCommandLineArguments scoped;
    const char* argv[] = {nullptr};
    ASSERT_TRUE(ExUtilInitCommandLineArguments(0, argv, &scoped.args));
    EXPECT_EQ(scoped.args.argc, 0);
    EXPECT_EQ(scoped.args.own_argv, 0);
  }
}

#if defined(_WIN32) && defined(_UNICODE)
TEST(ExampleUtilTest, FileUnavailableInUnicodeWindows) {
  const std::string path = WriteTempArgsFile("unicode_win.txt", "-h\n");
  ScopedCommandLineArguments scoped;
  const char* argv[] = {path.c_str()};
  EXPECT_FALSE(ExUtilInitCommandLineArguments(1, argv, &scoped.args));
}
#else
void ExpectParsedArgs(const std::string& name, const std::string& contents,
                      const std::vector<std::string>& expected) {
  const std::string path = WriteTempArgsFile(name, contents);
  ScopedCommandLineArguments scoped;
  const char* argv[] = {path.c_str()};
  ASSERT_TRUE(ExUtilInitCommandLineArguments(1, argv, &scoped.args))
      << "contents: [" << contents << "]";
  std::vector<std::string> actual;
  actual.reserve(scoped.args.argc);
  for (int i = 0; i < scoped.args.argc; ++i) {
    actual.emplace_back(scoped.args.argv[i]);
  }
  EXPECT_EQ(actual, expected);
}

TEST(ExampleUtilTest, MissingFile) {
  const std::string path =
      (std::filesystem::path(::testing::TempDir()) / "does_not_exist_args.txt")
          .string();
  ScopedCommandLineArguments scoped;
  const char* argv[] = {path.c_str()};
  EXPECT_FALSE(ExUtilInitCommandLineArguments(1, argv, &scoped.args));
}

TEST(ExampleUtilTest, WhitespaceSeparated) {
  ExpectParsedArgs("ws.txt", " \t -frame\r\n  a.webp\v+100+0+0+0\f-o out.webp ",
                   {"-frame", "a.webp", "+100+0+0+0", "-o", "out.webp"});
}

TEST(ExampleUtilTest, WhitespaceOnly) {
  ExpectParsedArgs("ws_only.txt", "  \t\r\n\f\v  ", {});
}

TEST(ExampleUtilTest, QuotedPathsWithSpaces) {
  ExpectParsedArgs(
      "quoted.txt",
      "-frame \"my dir/frame 1.webp\" -frame 'my dir/frame 2.webp' "
      "-o \"out dir/anim.webp\"",
      {"-frame", "my dir/frame 1.webp", "-frame", "my dir/frame 2.webp", "-o",
       "out dir/anim.webp"});
}

TEST(ExampleUtilTest, NestedOppositeQuotesAndBackslashes) {
  ExpectParsedArgs(
      "nested.txt",
      "\"it's a file.png\" 'say \"hi\".png' \"C:\\my dir\\file.png\" "
      "\"C:\\trailing\\\"",
      {"it's a file.png", "say \"hi\".png", "C:\\my dir\\file.png",
       "C:\\trailing\\"});
}

TEST(ExampleUtilTest, MidTokenQuotesPreserved) {
  ExpectParsedArgs(
      "mid_quote.txt",
      "it's_a_file_with_apostrophes'.png don't_split.png a\"b\"c.png",
      {"it's_a_file_with_apostrophes'.png", "don't_split.png", "a\"b\"c.png"});
}

TEST(ExampleUtilTest, EmptyAndWhitespaceQuotedArgs) {
  ExpectParsedArgs("empty_quoted.txt", "\"\" '' \"   \" '\t'",
                   {"", "", "   ", "\t"});
}

TEST(ExampleUtilTest, QuotedAtEofAndTrailingWhitespace) {
  ExpectParsedArgs("eof_quoted.txt", "\"a b\"", {"a b"});
  ExpectParsedArgs("eof_quoted_single.txt", "'a b'", {"a b"});
  ExpectParsedArgs("eof_quoted_ws.txt", "\"a b\"  \n", {"a b"});
}

TEST(ExampleUtilTest, UnterminatedQuotesFail) {
  for (const char* bad :
       {"\"unterminated", "'unterminated", "-o \"a b", "\""}) {
    const std::string path = WriteTempArgsFile("unterminated.txt", bad);
    ScopedCommandLineArguments scoped;
    const char* argv[] = {path.c_str()};
    EXPECT_FALSE(ExUtilInitCommandLineArguments(1, argv, &scoped.args))
        << "input: [" << bad << "]";
    EXPECT_EQ(scoped.args.argc, 0);
    EXPECT_EQ(scoped.args.argv, nullptr);
  }
}

TEST(ExampleUtilTest, MissingWhitespaceAfterClosingQuoteFails) {
  for (const char* bad : {"\"foo\"bar", "'foo'bar", "\"a\"\"b\"", "''x"}) {
    const std::string path = WriteTempArgsFile("no_ws_after_quote.txt", bad);
    ScopedCommandLineArguments scoped;
    const char* argv[] = {path.c_str()};
    EXPECT_FALSE(ExUtilInitCommandLineArguments(1, argv, &scoped.args))
        << "input: [" << bad << "]";
    EXPECT_EQ(scoped.args.argc, 0);
    EXPECT_EQ(scoped.args.argv, nullptr);
  }
}

TEST(ExampleUtilTest, MaxArgcBoundary) {
  std::string prefix;
  prefix.reserve(static_cast<size_t>(kMaxArgc) * 2);
  for (int i = 0; i < kMaxArgc - 1; ++i) {
    prefix += "a ";
  }

  // Exact limit ending with an unquoted or quoted argument succeeds.
  for (const char* last : {"last", "\"last arg\"", "\"last arg\"\n"}) {
    const std::string path = WriteTempArgsFile("max_ok.txt", prefix + last);
    ScopedCommandLineArguments scoped;
    const char* argv[] = {path.c_str()};
    ASSERT_TRUE(ExUtilInitCommandLineArguments(1, argv, &scoped.args));
    EXPECT_EQ(scoped.args.argc, kMaxArgc);
  }

  // One past the limit fails for both unquoted and quoted trailing arguments.
  for (const char* extra : {"a extra", "a \"extra arg\""}) {
    const std::string path = WriteTempArgsFile("max_fail.txt", prefix + extra);
    ScopedCommandLineArguments scoped;
    const char* argv[] = {path.c_str()};
    EXPECT_FALSE(ExUtilInitCommandLineArguments(1, argv, &scoped.args));
    EXPECT_EQ(scoped.args.argc, 0);
    EXPECT_EQ(scoped.args.argv, nullptr);
  }
}
#endif  // defined(_WIN32) && defined(_UNICODE)

}  // namespace
