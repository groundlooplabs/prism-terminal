// SPDX-License-Identifier: MIT
// Conformance corpus B: screen state, SGR, cursor, erase, regions, wrapping,
// alt screen, wide chars, resize reflow lives in test_resize.cpp.
#include <catch2/catch.hpp>

#include "test_helpers.hpp"

using namespace prism::vtcore;
using testutil::feed;
using testutil::line;
using testutil::lines;
using testutil::RecordingObserver;

TEST_CASE("SGR: basic attributes and colors", "[screen][sgr]") {
  Terminal t({.rows = 3, .cols = 20});
  t.feed("\x1b[1;3;4;31;42mA");
  {
    const Attributes& a = t.grid().cell(0, 0).attrs;
    REQUIRE(a.bold());
    REQUIRE(a.italic());
    REQUIRE(a.underline == UnderlineStyle::Single);
    REQUIRE(a.fg == Color::indexed(1));
    REQUIRE(a.bg == Color::indexed(2));
  }
  t.feed("\x1b[0mB");
  REQUIRE(t.grid().cell(0, 1).attrs == Attributes{});
  t.feed("\x1b[38;5;196mC\x1b[38;2;10;20;30mD");
  REQUIRE(t.grid().cell(0, 2).attrs.fg == Color::indexed(196));
  REQUIRE(t.grid().cell(0, 3).attrs.fg == Color::rgb(10, 20, 30));
  t.feed("\x1b[48;2;1;2;3mE");
  REQUIRE(t.grid().cell(0, 4).attrs.bg == Color::rgb(1, 2, 3));
  t.feed("\x1b[38:5:200mF");
  REQUIRE(t.grid().cell(0, 5).attrs.fg == Color::indexed(200));
  t.feed("\x1b[38:2::4:5:6mG");
  REQUIRE(t.grid().cell(0, 6).attrs.fg == Color::rgb(4, 5, 6));
  t.feed("\x1b[38:2:4:5:6mH");
  REQUIRE(t.grid().cell(0, 7).attrs.fg == Color::rgb(4, 5, 6));
  t.feed("\x1b[39;49mI");
  REQUIRE(t.grid().cell(0, 8).attrs.fg.is_default());
  REQUIRE(t.grid().cell(0, 8).attrs.bg.is_default());
}

TEST_CASE("SGR: underline styles, flags, bright colors", "[screen][sgr]") {
  Terminal t({.rows = 3, .cols = 24});
  t.feed(
      "\x1b[4m"
      "A");
  t.feed(
      "\x1b[4:2m"
      "B");
  t.feed(
      "\x1b[4:3m"
      "C");
  t.feed(
      "\x1b[4:4m"
      "D");
  t.feed(
      "\x1b[4:5m"
      "E");
  t.feed(
      "\x1b[4:0m"
      "F");
  t.feed(
      "\x1b[21m"
      "G");
  REQUIRE(t.grid().cell(0, 0).attrs.underline == UnderlineStyle::Single);
  REQUIRE(t.grid().cell(0, 1).attrs.underline == UnderlineStyle::Double);
  REQUIRE(t.grid().cell(0, 2).attrs.underline == UnderlineStyle::Curly);
  REQUIRE(t.grid().cell(0, 3).attrs.underline == UnderlineStyle::Dotted);
  REQUIRE(t.grid().cell(0, 4).attrs.underline == UnderlineStyle::Dashed);
  REQUIRE(t.grid().cell(0, 5).attrs.underline == UnderlineStyle::None);
  REQUIRE(t.grid().cell(0, 6).attrs.underline == UnderlineStyle::Double);

  t.feed(
      "\x1b[0;1;2m"
      "H");
  REQUIRE(t.grid().cell(0, 7).attrs.bold());
  REQUIRE(t.grid().cell(0, 7).attrs.dim());
  t.feed(
      "\x1b[22;2m"
      "I");
  REQUIRE(!t.grid().cell(0, 8).attrs.bold());
  REQUIRE(t.grid().cell(0, 8).attrs.dim());
  t.feed(
      "\x1b[0;3;23;4;24;5;25;7;27;8;28;9;29;53;55m"
      "J");
  {
    const Attributes& a = t.grid().cell(0, 9).attrs;
    REQUIRE(!a.italic());
    REQUIRE(a.underline == UnderlineStyle::None);
    REQUIRE(!a.blink());
    REQUIRE(!a.reverse());
    REQUIRE(!a.hidden());
    REQUIRE(!a.strikethrough());
    REQUIRE(!a.overline());
  }
  t.feed(
      "\x1b[0;5;6m"
      "K");
  REQUIRE(t.grid().cell(0, 10).attrs.blink());
  REQUIRE(t.grid().cell(0, 10).attrs.rapid_blink());
  t.feed(
      "\x1b[0;7;8;9;53m"
      "L");
  REQUIRE(t.grid().cell(0, 11).attrs.reverse());
  REQUIRE(t.grid().cell(0, 11).attrs.hidden());
  REQUIRE(t.grid().cell(0, 11).attrs.strikethrough());
  REQUIRE(t.grid().cell(0, 11).attrs.overline());
  t.feed(
      "\x1b[0;91;104m"
      "M");
  REQUIRE(t.grid().cell(0, 12).attrs.fg == Color::indexed(9));
  REQUIRE(t.grid().cell(0, 12).attrs.bg == Color::indexed(12));
  t.feed(
      "\x1b[0;58;5;9;4m"
      "N\x1b[59mO");
  REQUIRE(t.grid().cell(0, 13).attrs.underline_color == Color::indexed(9));
  REQUIRE(t.grid().cell(0, 14).attrs.underline_color.is_default());
}

TEST_CASE("Cursor movement and clamping", "[screen][cursor]") {
  Terminal t({.rows = 10, .cols = 20});
  t.feed("abc");
  REQUIRE(t.cursor().col == 3);
  t.feed("\x1b[2;5H");
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 4);
  t.feed("\x1b[A");
  REQUIRE(t.cursor().row == 0);
  t.feed("\x1b[2B");
  REQUIRE(t.cursor().row == 2);
  t.feed("\x1b[3C");
  REQUIRE(t.cursor().col == 7);
  t.feed("\x1b[4D");
  REQUIRE(t.cursor().col == 3);
  t.feed("\x1b[10G");
  REQUIRE(t.cursor().col == 9);
  t.feed("\x1b[1`");
  REQUIRE(t.cursor().col == 0);
  t.feed("\x1b[5d");
  REQUIRE(t.cursor().row == 4);
  t.feed("\x1b[2E");
  REQUIRE(t.cursor().row == 6);
  REQUIRE(t.cursor().col == 0);
  t.feed("\x1b[F");
  REQUIRE(t.cursor().row == 5);
  REQUIRE(t.cursor().col == 0);
  t.feed("\x1b[3a");
  REQUIRE(t.cursor().col == 3);
  t.feed("\x1b[2e");
  REQUIRE(t.cursor().row == 7);
  t.feed("\x1b[100;100H");
  REQUIRE(t.cursor().row == 9);
  REQUIRE(t.cursor().col == 19);
  t.feed("\x1b[999D\x1b[999C");
  REQUIRE(t.cursor().col == 19);
  t.feed("\x1b[999A");
  REQUIRE(t.cursor().row == 0);
  t.feed("\x1b[999B");
  REQUIRE(t.cursor().row == 9);
  t.feed("\x1b[H");
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 0);
}

TEST_CASE("Insert mode and pending-wrap interaction", "[screen][wrap]") {
  Terminal t({.rows = 3, .cols = 5});
  t.feed("abcde");
  REQUIRE(t.cursor().col == 4);
  REQUIRE(t.cursor().pending_wrap);
  REQUIRE(!t.grid().row(0).wrapped);
  t.feed("\x1b[D");
  REQUIRE(t.cursor().col == 3);
  REQUIRE(!t.cursor().pending_wrap);
  t.feed(
      "\x1b[H"
      "abcde\x08");
  REQUIRE(!t.cursor().pending_wrap);
  REQUIRE(t.cursor().col == 4);
}

TEST_CASE("Autowrap and hard/soft line breaks", "[screen][wrap]") {
  Terminal t({.rows = 4, .cols = 5});
  t.feed("abcdefg");
  REQUIRE(line(t, 0) == "abcde");
  REQUIRE(line(t, 1) == "fg");
  REQUIRE(t.grid().row(0).wrapped);
  REQUIRE(!t.grid().row(1).wrapped);
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 2);

  // Autowrap disabled: extra chars overwrite the last column.
  Terminal t2({.rows = 2, .cols = 5});
  t2.feed(
      "\x1b[?7l"
      "abcdefg");
  REQUIRE(line(t2, 0) == "abcdg");
  REQUIRE(t2.cursor().row == 0);
  REQUIRE(t2.cursor().col == 4);
  REQUIRE(!t2.grid().row(0).wrapped);
  t2.feed("\x1b[?7h");

  // CR / LF and newline mode (LNM).
  Terminal t3({.rows = 3, .cols = 10});
  t3.feed("ab\r\ncd");
  REQUIRE(t3.cursor().row == 1);
  REQUIRE(t3.cursor().col == 2);
  t3.feed(
      "\x1b[20h"
      "\n");
  REQUIRE(t3.cursor().row == 2);
  REQUIRE(t3.cursor().col == 0);
  REQUIRE(t3.modes().newline_mode);
  t3.feed("\x1b[20l");
}

TEST_CASE("Erase in display and line, including BCE", "[screen][erase]") {
  auto fill = [](Terminal& t) {
    t.feed(
        "\x1b[H"
        "abcdefghij\x1b[2;1Hklmnopqrst\x1b[3;1Huvwxyz0123\x1b[4;1H456789ABCD");
  };
  Terminal t({.rows = 4, .cols = 10});
  fill(t);
  t.feed("\x1b[1;3H\x1b[0J");
  REQUIRE(line(t, 0) == "ab");
  REQUIRE(line(t, 1).empty());
  REQUIRE(line(t, 3).empty());

  fill(t);
  t.feed("\x1b[3;5H\x1b[1J");
  REQUIRE(line(t, 0).empty());
  REQUIRE(line(t, 1).empty());
  REQUIRE(line(t, 2) == "     z0123");
  REQUIRE(line(t, 3) == "456789ABCD");

  fill(t);
  t.feed("\x1b[3;5H\x1b[2J");
  REQUIRE(t.grid().text().find_first_not_of('\n') == std::string::npos);
  REQUIRE(t.cursor().row == 2);
  REQUIRE(t.cursor().col == 4);

  fill(t);
  t.feed("\x1b[1;6H\x1b[0K");
  REQUIRE(line(t, 0) == "abcde");
  fill(t);
  t.feed("\x1b[1;6H\x1b[1K");
  REQUIRE(line(t, 0) == "      ghij");
  fill(t);
  t.feed("\x1b[1;6H\x1b[2K");
  REQUIRE(line(t, 0).empty());

  // Erase uses current background color (BCE).
  t.feed("\x1b[0;41m\x1b[2K");
  REQUIRE(t.grid().cell(0, 3).attrs.bg == Color::indexed(1));
  REQUIRE(t.grid().cell(0, 3).codepoint == ' ');
  t.feed("\x1b[0m");
}

TEST_CASE("Insert/delete chars and erase chars", "[screen][edit]") {
  Terminal t({.rows = 2, .cols = 12});
  t.feed("abcdefghij");
  t.feed("\x1b[1;3H\x1b[2@");
  REQUIRE(line(t, 0) == "ab  cdefghij");
  REQUIRE(t.cursor().col == 2);
  t.feed("\x1b[2P");
  REQUIRE(line(t, 0) == "abcdefghij");
  t.feed("\x1b[1;5H\x1b[3X");
  REQUIRE(line(t, 0) == "abcd   hij");
  // Insert mode (IRM 4): printing shifts right.
  t.feed(
      "\x1b[1;1H\x1b[4h"
      "XY");
  REQUIRE(line(t, 0) == "XYabcd   hij");
  REQUIRE(t.modes().insert_mode);
  t.feed("\x1b[4l");
  REQUIRE(!t.modes().insert_mode);
  // ICH beyond the right edge truncates.
  Terminal t2({.rows = 1, .cols = 5});
  t2.feed("abcde\x1b[1;2H\x1b[3@");
  REQUIRE(line(t2, 0) == "a   b");
}

TEST_CASE("Scroll regions, margins, LF/RI/SU/SD, IL/DL", "[screen][scroll]") {
  Terminal t({.rows = 5, .cols = 10});
  auto fill = [&]() {
    t.feed(
        "\x1b[r\x1b[H"
        "line0\r\nline1\r\nline2\r\nline3\r\nline4");
  };
  fill();
  t.feed("\x1b[2;4r");
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 0);
  t.feed("\x1b[4;1H\n");
  REQUIRE(line(t, 0) == "line0");
  REQUIRE(line(t, 1) == "line2");
  REQUIRE(line(t, 2) == "line3");
  REQUIRE(line(t, 3).empty());
  REQUIRE(line(t, 4) == "line4");
  REQUIRE(t.scrollback().empty());

  // Reverse index at the top margin scrolls the region down.
  t.feed("\x1b[2;1H\x1bM");
  REQUIRE(line(t, 0) == "line0");
  REQUIRE(line(t, 1).empty());
  REQUIRE(line(t, 2) == "line2");
  REQUIRE(line(t, 3) == "line3");
  REQUIRE(line(t, 4) == "line4");

  // SU / SD inside the region.
  t.feed("\x1b[1S");
  REQUIRE(line(t, 1) == "line2");
  REQUIRE(line(t, 2) == "line3");
  REQUIRE(line(t, 3).empty());
  t.feed("\x1b[1T");
  REQUIRE(line(t, 1).empty());
  REQUIRE(line(t, 2) == "line2");
  REQUIRE(line(t, 3) == "line3");

  // Insert/delete lines at the cursor row within the region.
  t.feed("\x1b[2;1H\x1b[1L");
  REQUIRE(line(t, 1).empty());
  REQUIRE(line(t, 2).empty());
  REQUIRE(line(t, 3) == "line2");
  t.feed("\x1b[2M");
  REQUIRE(line(t, 1) == "line2");
  REQUIRE(line(t, 2).empty());
  REQUIRE(line(t, 3).empty());
  REQUIRE(line(t, 4) == "line4");

  // Invalid DECSTBM is ignored.
  t.feed("\x1b[4;2r");
  t.feed("\x1b[5;1H\x1b[1L");
  REQUIRE(line(t, 4) == "line4");  // region unchanged, still bottom margin
  t.feed("\x1b[4;1H\n");
  REQUIRE(line(t, 3).empty());
  REQUIRE(line(t, 4) == "line4");

  // Origin mode homes inside the region and clamps CUP to the margins.
  t.feed("\x1b[r\x1b[2;4r\x1b[?6h");
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 0);
  t.feed("\x1b[2;1H");
  REQUIRE(t.cursor().row == 2);
  t.feed("\x1b[99;1H");
  REQUIRE(t.cursor().row == 3);
  t.feed("\x1b[?6l");
  REQUIRE(t.cursor().row == 0);
}

TEST_CASE("Full-screen scroll pushes rows into scrollback", "[screen][scroll]") {
  Terminal t({.rows = 3, .cols = 10});
  t.feed("one\r\ntwo\r\nthree\r\nfour\r\nfive");
  REQUIRE(t.scrollback().size() == 2);
  REQUIRE(t.scrollback().at(0).cells[0].codepoint == 'o');
  REQUIRE(t.scrollback().at(1).cells[0].codepoint == 't');
  REQUIRE(lines(t) == std::vector<std::string>{"three", "four", "five"});
  // Cursor wraps at bottom: further lines push more.
  t.feed("\r\nsix");
  REQUIRE(t.scrollback().size() == 3);
  REQUIRE(lines(t) == std::vector<std::string>{"four", "five", "six"});
}

TEST_CASE("Tabs: HT, HTS, TBC, CHT, CBT", "[screen][tabs]") {
  Terminal t({.rows = 2, .cols = 20});
  t.feed("a\tb");
  REQUIRE(line(t, 0) == "a       b");
  REQUIRE(t.cursor().col == 9);

  t.feed("\x1b[1;4H\x1bH");  // set tab stop at column index 3
  t.feed("\x1b[1;1H\t");
  REQUIRE(t.cursor().col == 3);
  t.feed("\x1b[0g");  // clear tab at col 3
  t.feed("\x1b[1;1H\t");
  REQUIRE(t.cursor().col == 8);

  // Back tab and CHT.
  t.feed("\x1b[1;19H\x1b[Z");
  REQUIRE(t.cursor().col == 16);
  t.feed("\x1b[Z");
  REQUIRE(t.cursor().col == 8);
  t.feed("\x1b[1;1H\x1b[2I");
  REQUIRE(t.cursor().col == 16);

  // Clear all stops: tab goes to the last column.
  t.feed("\x1b[3g\x1b[1;2H\t");
  REQUIRE(t.cursor().col == 19);
}

TEST_CASE("Alternate screen modes 47, 1047, 1049", "[screen][altscreen]") {
  RecordingObserver obs;
  Terminal t({.rows = 4, .cols = 10});
  t.set_observer(&obs);
  t.feed("primary");
  t.feed("\x1b[2;2H");  // cursor at (1,1)

  // 1049: saves cursor, clears alt, restores on exit.
  t.feed("\x1b[?1049h");
  REQUIRE(t.modes().alt_screen);
  REQUIRE(line(t, 0).empty());
  REQUIRE(t.cursor().row == 0);
  REQUIRE(t.cursor().col == 0);
  t.feed("alt");
  REQUIRE(line(t, 0) == "alt");
  REQUIRE(t.primary_grid().row_text(0) == "primary");
  t.feed("\x1b[?1049l");
  REQUIRE(!t.modes().alt_screen);
  REQUIRE(line(t, 0) == "primary");
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 1);
  REQUIRE(t.alt_grid().row_text(0).empty());  // cleared on exit
  REQUIRE(obs.mode_changes.size() >= 2);
  REQUIRE(obs.mode_changes[0].mode == 1049);
  REQUIRE(obs.mode_changes[0].private_mode);
  REQUIRE(obs.mode_changes[0].enabled);
  REQUIRE(!obs.mode_changes[1].enabled);

  // 47: alt content and cursor persist between switches.
  Terminal t2({.rows = 3, .cols = 10});
  t2.feed("main");
  t2.feed(
      "\x1b[?47h"
      "side");
  REQUIRE(line(t2, 0) == "side");
  t2.feed("\x1b[?47l");
  REQUIRE(line(t2, 0) == "main");
  REQUIRE(t2.alt_grid().row_text(0) == "side");
  t2.feed("\x1b[?47h");
  REQUIRE(line(t2, 0) == "side");
  REQUIRE(t2.cursor().col == 4);
  t2.feed("\x1b[?47l");

  // 1047: clears alt on leave (and does not save/restore cursor).
  Terminal t3({.rows = 3, .cols = 10});
  t3.feed(
      "main\x1b[?1047h"
      "alt");
  REQUIRE(line(t3, 0) == "alt");
  t3.feed("\x1b[?1047l");
  REQUIRE(line(t3, 0) == "main");
  REQUIRE(t3.alt_grid().row_text(0).empty());

  // No scrollback from alt-screen scrolling.
  t3.feed("a\r\nb\r\nc\r\nd\r\ne");
  const std::size_t sb_before = t3.scrollback().size();
  t3.feed("\x1b[?1049h");
  t3.feed("1\r\n2\r\n3\r\n4\r\n5\r\n6");
  REQUIRE(t3.scrollback().size() == sb_before);
  t3.feed("\x1b[?1049l");
}

TEST_CASE("DECSC/DECRC and save/restore via CSI s / CSI u", "[screen][cursor]") {
  Terminal t({.rows = 3, .cols = 10});
  t.feed(
      "\x1b[1;31m\x1b[2;3H\x1b"
      "7");
  t.feed(
      "\x1b[0m\x1b[H"
      "zz");
  t.feed(
      "\x1b"
      "8"
      "A");
  // Restored position (1,2) and red fg; cursor advances to col 3.
  REQUIRE(t.grid().cell(1, 2).codepoint == 'A');
  REQUIRE(t.grid().cell(1, 2).attrs.fg == Color::indexed(1));
  REQUIRE(t.cursor().row == 1);
  REQUIRE(t.cursor().col == 3);

  t.feed(
      "\x1b[0m\x1b[3;4H\x1b[s\x1b[H"
      "q\x1b[u"
      "B");
  REQUIRE(t.grid().cell(2, 3).codepoint == 'B');
}

TEST_CASE("Wide characters and combining marks", "[screen][wide]") {
  Terminal t({.rows = 3, .cols = 10});
  t.feed("中A");
  REQUIRE(t.grid().cell(0, 0).codepoint == U'中');
  REQUIRE(t.grid().cell(0, 0).width == 2);
  REQUIRE(t.grid().cell(0, 1).width == 0);
  REQUIRE(t.grid().cell(0, 1).is_continuation());
  REQUIRE(t.grid().cell(0, 2).codepoint == 'A');
  REQUIRE(t.cursor().col == 3);

  // Overwriting the lead cell clears the continuation.
  t.feed("\x1b[1;1Hx");
  REQUIRE(line(t, 0) == "x A");
  REQUIRE(t.grid().cell(0, 1).width == 1);
  REQUIRE(t.grid().cell(0, 1).codepoint == ' ');

  // Overwriting the continuation clears the lead.
  t.feed("\x1b[2;1H中A\x1b[2;2HX");
  REQUIRE(line(t, 1) == " XA");
  REQUIRE(t.grid().cell(1, 0).width == 1);
  REQUIRE(t.grid().cell(1, 0).codepoint == ' ');

  // Wide char at the last column wraps to the next line.
  Terminal t2({.rows = 3, .cols = 5});
  t2.feed("abcd中");
  REQUIRE(line(t2, 0) == "abcd");
  REQUIRE(t2.grid().row(0).wrapped);
  REQUIRE(t2.grid().cell(1, 0).codepoint == U'中');
  REQUIRE(t2.grid().cell(1, 1).is_continuation());
  REQUIRE(t2.cursor().row == 1);
  REQUIRE(t2.cursor().col == 2);

  // Combining mark attaches to the preceding cell.
  Terminal t3({.rows = 2, .cols = 10});
  t3.feed("e\xcc\x81x");
  REQUIRE(t3.grid().cell(0, 0).codepoint == 'e');
  REQUIRE(t3.grid().cell(0, 0).combining == 0x0301);
  REQUIRE(t3.grid().cell(0, 1).codepoint == 'x');
  REQUIRE(t3.cursor().col == 2);
  REQUIRE(t3.grid().row_text(0) == "e\xcc\x81x");

  // Wide heavy char in 1-column terminal degrades to width 1.
  Terminal t4({.rows = 2, .cols = 1});
  t4.feed("中");
  REQUIRE(t4.grid().cell(0, 0).codepoint == U'中');
  REQUIRE(t4.grid().cell(0, 0).width == 1);
}

TEST_CASE("DEC special graphics charset, DECALN, REP, RIS", "[screen][esc]") {
  Terminal t({.rows = 2, .cols = 10});
  t.feed(
      "\x1b(0lqk\x1b(B"
      "l");
  REQUIRE(line(t, 0) == "┌─┐l");

  // SO/SI switch G1.
  t.feed(
      "\x1b)0\x0e"
      "x\x0f"
      "x");
  REQUIRE(t.grid().cell(0, 4).codepoint == U'│');
  REQUIRE(t.grid().cell(0, 5).codepoint == 'x');

  // REP repeats the last printed graphic character.
  Terminal t2({.rows = 2, .cols = 20});
  t2.feed("ab\x1b[3b");
  REQUIRE(line(t2, 0) == "abbbb");
  REQUIRE(t2.cursor().col == 5);

  // DECALN fills the screen with E and homes the cursor.
  Terminal t3({.rows = 2, .cols = 4});
  t3.feed("zz\x1b#8");
  REQUIRE(line(t3, 0) == "EEEE");
  REQUIRE(line(t3, 1) == "EEEE");
  REQUIRE(t3.cursor().row == 0);
  REQUIRE(t3.cursor().col == 0);

  // RIS resets grid, attributes, modes and scrollback.
  RecordingObserver obs;
  Terminal t4({.rows = 2, .cols = 6});
  t4.set_observer(&obs);
  t4.feed(
      "\x1b[1;31;4m\x1b[?25l\x1b[2Jhello\r\nworld\r\n!!\x1b"
      "c");
  REQUIRE(t4.grid().text().find("hello") == std::string::npos);
  REQUIRE(t4.attributes() == Attributes{});
  REQUIRE(t4.modes().cursor_visible);
  REQUIRE(t4.scrollback().empty());
  REQUIRE(t4.title().empty());
}

TEST_CASE("Dirty tracking", "[screen][dirty]") {
  Terminal t({.rows = 4, .cols = 10});
  (void)t.take_dirty_rows();
  t.clear_cursor_dirty();
  REQUIRE(!t.has_dirty());
  REQUIRE(!t.cursor_dirty());

  t.feed(
      "\x1b[2;3H"
      "hi");
  const auto dirty = t.take_dirty_rows();
  REQUIRE(dirty == std::vector<int>{1});
  REQUIRE(t.cursor_dirty());
  REQUIRE(t.has_dirty());
  REQUIRE(t.take_dirty_rows().empty());
  t.clear_cursor_dirty();
  REQUIRE(!t.has_dirty());

  t.mark_all_dirty();
  REQUIRE(t.take_dirty_rows() == std::vector<int>({0, 1, 2, 3}));
  // Erase on row 3 only marks row 3.
  t.feed("\x1b[4;1H\x1b[2K");
  REQUIRE(t.take_dirty_rows() == std::vector<int>{3});
}
