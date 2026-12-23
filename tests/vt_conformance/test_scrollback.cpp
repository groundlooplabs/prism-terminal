// SPDX-License-Identifier: MIT
// Scrollback ring buffer + dirty tracking tests (T1.3).
#include <catch2/catch.hpp>

#include <string>

#include "test_helpers.hpp"

using namespace prism::vtcore;
using testutil::line;
using testutil::lines;

namespace {

Row make_row(char first) {
  Row r = Row::blank(4);
  r.cells[0].codepoint = static_cast<char32_t>(first);
  return r;
}

char first_of(const Row& r) { return static_cast<char>(r.cells[0].codepoint); }

}  // namespace

TEST_CASE("Scrollback: ring buffer basics", "[scrollback]") {
  Scrollback sb(3);
  REQUIRE(sb.empty());
  REQUIRE(sb.capacity() == 3);
  sb.push(make_row('0'));
  sb.push(make_row('1'));
  sb.push(make_row('2'));
  REQUIRE(sb.size() == 3);
  REQUIRE(sb.first_line() == 0);
  REQUIRE(sb.last_line() == 2);
  REQUIRE(first_of(sb.at(0)) == '0');
  REQUIRE(first_of(sb.at(2)) == '2');
  REQUIRE(first_of(sb.newest()) == '2');
  REQUIRE(first_of(sb.from_end(2)) == '0');
  REQUIRE_THROWS_AS(sb.at(3), std::out_of_range);
  REQUIRE_THROWS_AS(sb.from_end(3), std::out_of_range);

  // Overwrite oldest.
  sb.push(make_row('3'));
  sb.push(make_row('4'));
  REQUIRE(sb.size() == 3);
  REQUIRE(sb.first_line() == 2);
  REQUIRE(sb.last_line() == 4);
  REQUIRE(first_of(sb.at(0)) == '2');
  REQUIRE(first_of(sb.at(2)) == '4');

  // Rows are marked dirty when (re)inserted.
  REQUIRE(sb.at(2).dirty);
}

TEST_CASE("Scrollback: pop_back, clear, zero capacity", "[scrollback]") {
  Scrollback sb(3);
  for (char c : std::string("abcde")) sb.push(make_row(c));
  Row popped = sb.pop_back();
  REQUIRE(first_of(popped) == 'e');
  REQUIRE(sb.size() == 2);
  REQUIRE(sb.first_line() == 2);
  REQUIRE(sb.last_line() == 3);
  REQUIRE(first_of(sb.at(0)) == 'c');
  REQUIRE(first_of(sb.at(1)) == 'd');

  sb.clear();
  REQUIRE(sb.empty());
  REQUIRE(sb.first_line() == 4);
  Row empty = sb.pop_back();
  REQUIRE(empty.cells.empty());
  REQUIRE(sb.empty());
}

TEST_CASE("Scrollback: capacity changes preserve newest rows", "[scrollback]") {
  Scrollback sb(2);
  for (char c : std::string("01234")) sb.push(make_row(c));
  REQUIRE(sb.size() == 2);
  REQUIRE(sb.first_line() == 3);
  REQUIRE(first_of(sb.at(0)) == '3');
  REQUIRE(first_of(sb.at(1)) == '4');

  sb.set_capacity(5);
  REQUIRE(sb.capacity() == 5);
  REQUIRE(sb.size() == 2);
  REQUIRE(sb.first_line() == 3);
  sb.push(make_row('5'));
  sb.push(make_row('6'));
  REQUIRE(sb.size() == 4);
  REQUIRE(first_of(sb.at(0)) == '3');
  REQUIRE(first_of(sb.at(3)) == '6');

  sb.set_capacity(2);
  REQUIRE(sb.size() == 2);
  REQUIRE(sb.first_line() == 5);
  REQUIRE(first_of(sb.at(0)) == '5');
  REQUIRE(first_of(sb.at(1)) == '6');

  sb.set_capacity(0);
  REQUIRE(sb.empty());
  REQUIRE(sb.first_line() == 7);
  sb.push(make_row('7'));
  REQUIRE(sb.empty());
  REQUIRE(sb.first_line() == 8);
}

TEST_CASE("Scrollback: large history stays bounded", "[scrollback]") {
  Scrollback sb(100);
  for (int i = 0; i < 10000; ++i) {
    Row r = Row::blank(4);
    r.cells[0].codepoint = static_cast<char32_t>('A' + (i % 26));
    sb.push(std::move(r));
  }
  REQUIRE(sb.size() == 100);
  REQUIRE(sb.first_line() == 9900);
  REQUIRE(sb.last_line() == 9999);
}

TEST_CASE("Terminal: scrollback limit trims oldest lines", "[scrollback][terminal]") {
  Terminal t({.rows = 3, .cols = 10, .scrollback_limit = 5});
  for (int i = 0; i < 20; ++i) {
    t.feed("line" + std::to_string(i));
    if (i != 19) t.feed("\r\n");
  }
  REQUIRE(t.scrollback().size() == 5);
  REQUIRE(t.scrollback().first_line() == 12);
  REQUIRE(t.scrollback().last_line() == 16);
  REQUIRE(t.scrollback().at(0).cells[0].codepoint == 'l');
  REQUIRE(lines(t) == std::vector<std::string>{"line17", "line18", "line19"});
  // Newest scrollback row is "line16".
  const Row& newest = t.scrollback().newest();
  std::string txt;
  for (const auto& c : newest.cells) {
    if (!c.is_continuation()) append_utf8(txt, c.codepoint);
  }
  while (!txt.empty() && txt.back() == ' ') txt.pop_back();
  REQUIRE(txt == "line16");
}

TEST_CASE("Terminal: erase display mode 3 clears scrollback", "[scrollback][terminal]") {
  Terminal t({.rows = 2, .cols = 10});
  for (int i = 0; i < 10; ++i) t.feed("x\r\n");
  REQUIRE(t.scrollback().size() > 0);
  t.feed("\x1b[3J");
  REQUIRE(t.scrollback().empty());
  t.feed("y");
  REQUIRE(t.scrollback().empty());
}

TEST_CASE("Terminal: dirty rows on scroll", "[scrollback][dirty]") {
  Terminal t({.rows = 3, .cols = 5});
  t.feed("a\r\nb\r\nc");
  (void)t.take_dirty_rows();
  t.clear_cursor_dirty();
  REQUIRE(!t.has_dirty());
  t.feed("\r\n");
  REQUIRE(t.take_dirty_rows() == std::vector<int>({0, 1, 2}));
  t.clear_cursor_dirty();
  REQUIRE(!t.has_dirty());
  t.clear_cursor_dirty();
  t.feed("x");
  REQUIRE(t.take_dirty_rows() == std::vector<int>{2});
  REQUIRE(t.cursor_dirty());
  REQUIRE(t.has_dirty());
  t.clear_cursor_dirty();
  REQUIRE(!t.has_dirty());
}

TEST_CASE("Terminal: wrapped flags survive into scrollback", "[scrollback][wrap]") {
  Terminal t({.rows = 2, .cols = 5});
  t.feed("abcdefgh");
  REQUIRE(t.grid().row(0).wrapped);
  REQUIRE(line(t, 1) == "fgh");
  t.feed("\r\n\r\n");  // push the wrapped row pair off
  REQUIRE(t.scrollback().size() >= 1);
  REQUIRE(t.scrollback().at(0).wrapped);
}
