// SPDX-License-Identifier: MIT
// Tests for vtcore internal helpers (base64, color specs, widths, URI).
#include <catch2/catch.hpp>

#include "util.hpp"

using namespace prism::vtcore;
using namespace prism::vtcore::detail;

TEST_CASE("base64 encode/decode", "[util]") {
  REQUIRE(base64_encode("hello") == "aGVsbG8=");
  REQUIRE(base64_encode("ab") == "YWI=");
  REQUIRE(base64_encode("a") == "YQ==");
  REQUIRE(base64_encode("") == "");
  REQUIRE(*base64_decode("aGVsbG8=") == "hello");
  REQUIRE(*base64_decode("aGVs\nbG8=") == "hello");  // whitespace tolerated
  REQUIRE(base64_decode("!!!").has_value() == false);
  REQUIRE(base64_decode("a").has_value() == true);  // tolerant partial group
  std::string all;
  for (int i = 0; i < 256; ++i) all.push_back(static_cast<char>(i));
  REQUIRE(*base64_decode(base64_encode(all)) == all);
}

TEST_CASE("Color spec parsing and formatting", "[util]") {
  REQUIRE(parse_color_spec("#f00") == Rgb{0xff, 0x00, 0x00});
  REQUIRE(parse_color_spec("#0f0") == Rgb{0x00, 0xff, 0x00});
  REQUIRE(parse_color_spec("#123456") == Rgb{0x12, 0x34, 0x56});
  REQUIRE(parse_color_spec("#123456789abc") == Rgb{0x12, 0x56, 0x9a});
  REQUIRE(parse_color_spec("rgb:f/0/8") == Rgb{0xff, 0x00, 0x88});
  REQUIRE(parse_color_spec("rgb:ff/80/00") == Rgb{0xff, 0x80, 0x00});
  REQUIRE(parse_color_spec("rgb:ffff/0000/8080") == Rgb{0xff, 0x00, 0x80});
  REQUIRE(parse_color_spec("rgb:fff/000/fff") == Rgb{0xff, 0x00, 0xff});
  REQUIRE(parse_color_spec("rgb:zz/00/00").has_value() == false);
  REQUIRE(parse_color_spec("#12").has_value() == false);
  REQUIRE(parse_color_spec("red").has_value() == false);
  REQUIRE(parse_color_spec("").has_value() == false);

  REQUIRE(format_osc_rgb({0xff, 0x00, 0x80}) == "rgb:ffff/0000/8080");
  REQUIRE(format_hex({0x12, 0x34, 0xab}) == "#1234ab");
}

TEST_CASE("Percent decoding", "[util]") {
  REQUIRE(percent_decode("/home/user/My%20Docs") == "/home/user/My Docs");
  REQUIRE(percent_decode("a%2Fb%2fc") == "a/b/c");
  REQUIRE(percent_decode("100%") == "100%");
  REQUIRE(percent_decode("%zz") == "%zz");
  REQUIRE(percent_decode("") == "");
}

TEST_CASE("Code point display widths", "[util]") {
  REQUIRE(codepoint_width('a') == 1);
  REQUIRE(codepoint_width(0x00E9) == 1);
  REQUIRE(codepoint_width(0x4E2D) == 2);      // 中
  REQUIRE(codepoint_width(0x1F600) == 2);     // 😀
  REQUIRE(codepoint_width(0x0301) == 0);      // combining acute
  REQUIRE(codepoint_width(0x200B) == 0);      // zero width space
  REQUIRE(codepoint_width(0xFE0F) == 0);      // variation selector
  REQUIRE(codepoint_width(0x00) == -1);
  REQUIRE(codepoint_width(0x1B) == -1);
  REQUIRE(codepoint_width(0x7F) == -1);
}
