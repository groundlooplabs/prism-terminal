// SPDX-License-Identifier: MIT
// Resize and reflow tests (T1.2).
#include <catch2/catch.hpp>

#include "test_helpers.hpp"

using namespace prism::vtcore;
using testutil::line;
using testutil::lines;

TEST_CASE("Resize: growing rows appends blank rows", "[resize]") {
  Terminal t({.rows = 3, .cols = 5});
  t.feed("a\r\nb");
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 1);
  t.resize(5, 5);
  REQUIRE(t.rows() == 5);
  REQUIRE(t.cols() == 5);
  REQUIRE(lines(t) == std::vector<std::string>{"a", "b", "", "", ""});
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 1);
}

TEST_CASE("Resize: shrinking rows pushes top lines into scrollback", "[resize]") {
  Terminal t({.rows = 5, .cols = 5});
  t.feed("0\r\n1\r\n2\r\n3\r\n4");
  REQUIRE(t.cursor().row == 4);
  t.resize(3, 5);
  REQUIRE(t.scrollback().size() == 2);
  REQUIRE(lines(t) == std::vector<std::string>{"2", "3", "4"});
  REQUIRE(t.cursor().row == 2);
  REQUIRE(t.cursor().col == 1);
  REQUIRE(t.scrollback().at(0).cells[0].codepoint == '0');
  REQUIRE(t.scrollback().at(1).cells[0].codepoint == '1');
}

TEST_CASE("Resize: shrinking rows keeps a top-row cursor visible", "[resize]") {
  Terminal t({.rows = 5, .cols = 5});
  t.feed("\x1b[H" "top");
  t.resize(2, 5);
  REQUIRE(t.scrollback().empty());
  REQUIRE(lines(t) == std::vector<std::string>{"top", ""});
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 3);
}

TEST_CASE("Resize: narrowing columns reflows a wrapped line", "[resize]") {
  Terminal t({.rows = 3, .cols = 10});
  t.feed("abcdefghij");
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 9);
  REQUIRE(t.cursor().pending_wrap);
  t.resize(3, 5);
  // The line wraps into two rows; the blank padding row is not treated as
  // logical content, so nothing scrolls off the top.
  REQUIRE(t.scrollback().size() == 0);
  REQUIRE(lines(t) == std::vector<std::string>{"abcde", "fghij", ""});
  REQUIRE(t.grid().row(0).wrapped);
  REQUIRE(!t.grid().row(1).wrapped);
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 4);
  REQUIRE(t.cursor().pending_wrap);
}

TEST_CASE("Resize: reflow round trip preserves text and cursor", "[resize]") {
  Terminal t({.rows = 2, .cols = 20});
  t.feed("abcdefghijklmnopqrstuvwxy");
  REQUIRE(lines(t) == std::vector<std::string>{"abcdefghijklmnopqrst", "uvwxy"});
  REQUIRE(t.grid().row(0).wrapped);
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 5);
  REQUIRE(t.cursor().pending_wrap == false);

  t.resize(2, 10);
  REQUIRE(t.scrollback().size() == 1);
  REQUIRE(t.scrollback().at(0).wrapped);
  REQUIRE(lines(t) == std::vector<std::string>{"klmnopqrst", "uvwxy"});
  REQUIRE(t.grid().row(0).wrapped);
  REQUIRE(!t.grid().row(1).wrapped);
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 5);

  t.resize(2, 20);
  REQUIRE(t.scrollback().empty());
  REQUIRE(lines(t) == std::vector<std::string>{"abcdefghijklmnopqrst", "uvwxy"});
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 5);
  REQUIRE(t.grid().row(0).wrapped);
}

TEST_CASE("Resize: widening columns joins soft-wrapped lines", "[resize]") {
  Terminal t({.rows = 4, .cols = 5});
  t.feed("abcdefghij\r\nsec");
  REQUIRE(lines(t) == std::vector<std::string>{"abcde", "fghij", "sec", ""});
  t.resize(3, 10);
  REQUIRE(lines(t) == std::vector<std::string>{"abcdefghij", "sec", ""});
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 3);
  REQUIRE(!t.grid().row(0).wrapped);
}

TEST_CASE("Resize: hard line breaks stay hard", "[resize]") {
  Terminal t({.rows = 4, .cols = 10});
  t.feed("hello\r\nworld!\r\nthird line here and more");
  t.resize(4, 6);
  // "hello" / "world!" / "third " + "line h" + "ere an" + "d more"
  REQUIRE(t.scrollback().size() >= 1);
  const std::string all = t.scrollback().at(t.scrollback().size() - 1).cells[0].codepoint == 'd'
                              ? "d more"
                              : "";
  (void)all;
  REQUIRE(line(t, 0) == "third");
  REQUIRE(line(t, 1) == "line h");
  REQUIRE(line(t, 2) == "ere an");
  REQUIRE(line(t, 3) == "d more");
  REQUIRE(t.grid().row(0).wrapped);
  REQUIRE(t.grid().row(1).wrapped);
  REQUIRE(t.grid().row(2).wrapped);
  REQUIRE(!t.grid().row(3).wrapped);
  REQUIRE(t.scrollback().size() == 2);
  REQUIRE(t.cursor().row == 3);
  REQUIRE(t.cursor().col == 5);
  REQUIRE(t.cursor().pending_wrap);
}

TEST_CASE("Resize: cursor in the middle of a wrapped line", "[resize]") {
  Terminal t({.rows = 3, .cols = 10});
  t.feed("abcdefghijklmno");  // rows: "abcdefghij" (wrapped), "klmno"
  REQUIRE(t.grid().row(0).wrapped);
  // Move cursor into the first row (in the middle of the logical line).
  t.feed("\x1b[1;4H");
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 3);
  t.resize(4, 6);
  // Logical line is 15 chars -> 3 rows of 6: "abcdef", "ghijkl", "mno".
  REQUIRE(lines(t) == std::vector<std::string>{"abcdef", "ghijkl", "mno", ""});
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 3);
  REQUIRE(t.cursor().pending_wrap == false);
}

TEST_CASE("Resize: scrollback lines participate in reflow", "[resize]") {
  Terminal t({.rows = 2, .cols = 10});
  t.feed("0123456789abcdefghij\r\nnext\r\nlast");
  // scrollback has the first logical line (20 chars wrapped across 2 rows).
  REQUIRE(t.scrollback().size() == 2);
  REQUIRE(t.scrollback().at(0).wrapped);
  t.resize(3, 5);
  // 20-char line reflows to 4 rows of 5; scrollback keeps the oldest rows.
  std::string joined;
  for (std::size_t i = 0; i < t.scrollback().size(); ++i) {
    for (const auto& c : t.scrollback().at(i).cells) {
      if (!c.is_continuation()) append_utf8(joined, c.codepoint);
    }
  }
  REQUIRE(joined == "0123456789abcde");
  REQUIRE(lines(t) == std::vector<std::string>{"fghij", "next", "last"});
  REQUIRE(t.cursor().row == 2);
  REQUIRE(t.cursor().col == 4);
}

TEST_CASE("Resize: alternate screen resizes without reflow", "[resize][altscreen]") {
  Terminal t({.rows = 3, .cols = 10});
  t.feed("primary line long enough to wrap");
  t.feed("\x1b[?1049h" "0123456789");
  REQUIRE(t.modes().alt_screen);
  t.resize(3, 5);
  REQUIRE(t.modes().alt_screen);
  REQUIRE(lines(t) == std::vector<std::string>{"01234", "", ""});
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 4);
  // Leaving alt shows resized (reflowed) primary.
  t.feed("\x1b[?1049l");
  REQUIRE(!t.modes().alt_screen);
  // Primary text preserved (reflowed through the resize).
  std::string all;
  for (std::size_t i = 0; i < t.scrollback().size(); ++i) {
    for (const auto& c : t.scrollback().at(i).cells) {
      if (!c.is_continuation()) append_utf8(all, c.codepoint);
    }
  }
  for (int r = 0; r < t.rows(); ++r) {
    for (const auto& c : t.grid().row(r).cells) {
      if (!c.is_continuation()) append_utf8(all, c.codepoint);
    }
  }
  while (!all.empty() && all.back() == ' ') all.pop_back();
  REQUIRE(all == "primary line long enough to wrap");
}

TEST_CASE("Resize: empty line cursor position survives narrowing", "[resize]") {
  Terminal t({.rows = 2, .cols = 10});
  t.feed("\x1b[1;5H");
  REQUIRE(t.cursor().col == 4);
  t.resize(2, 5);
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 4);
  t.resize(2, 2);
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 1);
}

TEST_CASE("Resize: no-op when dimensions unchanged", "[resize]") {
  Terminal t({.rows = 2, .cols = 10});
  t.feed("abc");
  (void)t.take_dirty_rows();
  t.clear_cursor_dirty();
  t.resize(2, 10);
  REQUIRE(!t.cursor_dirty());
  REQUIRE(line(t, 0) == "abc");
}
