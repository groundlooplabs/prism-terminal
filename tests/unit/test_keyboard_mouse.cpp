// SPDX-License-Identifier: MIT
// End-to-end checks: Terminal modes drive encode_key()/encode_mouse().
#include <catch2/catch.hpp>

#include "prism/vtcore/keyboard.hpp"
#include "prism/vtcore/mouse.hpp"
#include "test_helpers.hpp"

using namespace prism::vtcore;

TEST_CASE("Terminal modes feed keyboard encoder", "[keyboard][modes]") {
  Terminal t;
  KeyInput up;
  up.key = Key::Up;
  REQUIRE(encode_key(up, t.modes()) == "\x1b[A");
  t.feed("\x1b[?1h");
  REQUIRE(encode_key(up, t.modes()) == "\x1bOA");

  KeyInput kp;
  kp.key = Key::Keypad5;
  REQUIRE(encode_key(kp, t.modes()) == "5");
  t.feed("\x1b=");
  REQUIRE(encode_key(kp, t.modes()) == "\x1bOu");
  t.feed("\x1b>");
  REQUIRE(encode_key(kp, t.modes()) == "5");

  KeyInput ch;
  ch.key = Key::Char;
  ch.codepoint = 'x';
  ch.alt = true;
  REQUIRE(encode_key(ch, t.modes()) == "\x1bx");
  t.feed("\x1b[>4;1m");
  REQUIRE(encode_key(ch, t.modes()) == "\x1b[27;3;120~");
}

TEST_CASE("Terminal modes feed mouse encoder and paste wrapping", "[mouse][modes]") {
  Terminal t;
  MouseInput in;
  in.button = MouseButton::Left;
  in.type = MouseEventType::Press;
  in.col = 3;
  in.row = 4;
  REQUIRE(encode_mouse(t.modes(), in).empty());  // reporting off

  t.feed("\x1b[?1000h");
  REQUIRE(encode_mouse(t.modes(), in) == "\x1b[M\x20\x23\x24");
  t.feed("\x1b[?1006h");
  REQUIRE(encode_mouse(t.modes(), in) == "\x1b[<0;3;4M");

  REQUIRE(wrap_bracketed_paste("ls\n", t.modes().bracketed_paste) == "ls\n");
  t.feed("\x1b[?2004h");
  REQUIRE(wrap_bracketed_paste("ls\n", t.modes().bracketed_paste) == "\x1b[200~ls\n\x1b[201~");
}

TEST_CASE("paste strips escape sequences so bracketed paste cannot be escaped", "[security]") {
  using namespace prism::vtcore;
  REQUIRE(wrap_bracketed_paste("a\x1b[201~rm -rf ~\n", true) ==
          "\x1b[200~a[201~rm -rf ~\n\x1b[201~");
  REQUIRE(wrap_bracketed_paste("a\x03\x07"
                               "b\tc\r\n",
                               false) == "ab\tc\r\n");
  REQUIRE(sanitize_paste("x\xc2\x9b"
                         "31m") == "x31m");
  REQUIRE(sanitize_paste("caf\xc3\xa9") == "caf\xc3\xa9");
}
