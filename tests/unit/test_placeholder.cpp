// SPDX-License-Identifier: MIT
#include <catch2/catch.hpp>

#include "prism/vtcore/terminal.hpp"

TEST_CASE("M0 scaffold placeholder") {
  prism::vtcore::Terminal term;
  REQUIRE(term.rows() == 24);
  REQUIRE(term.cols() == 80);
  term.feed(std::string_view("hello"));
  REQUIRE(term.grid().row_text(0) == "hello");
}
