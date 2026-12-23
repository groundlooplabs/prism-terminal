// SPDX-License-Identifier: MIT
// Modes, replies, mouse/keyboard encoder tests (T1.4).
#include <catch2/catch.hpp>

#include "prism/vtcore/keyboard.hpp"
#include "prism/vtcore/mouse.hpp"
#include "test_helpers.hpp"

using namespace prism::vtcore;
using testutil::RecordingObserver;

TEST_CASE("DECSET/DECRST private modes toggle and notify observer", "[modes]") {
  RecordingObserver obs;
  Terminal t({.rows = 4, .cols = 10});
  t.set_observer(&obs);

  t.feed("\x1b[?1h");
  REQUIRE(t.modes().application_cursor_keys);
  t.feed("\x1b[?1l");
  REQUIRE(!t.modes().application_cursor_keys);

  t.feed("\x1b[?25l");
  REQUIRE(!t.modes().cursor_visible);
  t.feed("\x1b[?25h");
  REQUIRE(t.modes().cursor_visible);

  t.feed("\x1b[?7l");
  REQUIRE(!t.modes().auto_wrap);
  t.feed("\x1b[?7h");

  t.feed("\x1b[?5h");
  REQUIRE(t.modes().reverse_video);
  t.feed("\x1b[?5l");

  t.feed("\x1b[?2004h");
  REQUIRE(t.modes().bracketed_paste);
  t.feed("\x1b[?2004l");

  t.feed("\x1b[?1004h");
  REQUIRE(t.modes().focus_events);
  t.feed("\x1b[?1004l");

  t.feed("\x1b[?2026h");
  REQUIRE(t.modes().synchronized_output);
  t.feed("\x1b[?2026l");

  t.feed("\x1b[?1049h");
  REQUIRE(t.modes().alt_screen);
  t.feed("\x1b[?1049l");
  REQUIRE(!t.modes().alt_screen);

  // Multiple modes in one sequence.
  t.feed("\x1b[?1;25l");
  REQUIRE(!t.modes().application_cursor_keys);
  REQUIRE(!t.modes().cursor_visible);

  REQUIRE(!obs.mode_changes.empty());
  for (const auto& mc : obs.mode_changes) REQUIRE(mc.private_mode);
  REQUIRE(obs.mode_changes.front().mode == 1);
  REQUIRE(obs.mode_changes.front().enabled);
  REQUIRE(!obs.mode_changes.back().enabled);
}

TEST_CASE("Mouse mode tracking and mutual exclusion", "[modes][mouse]") {
  Terminal t;
  t.feed("\x1b[?1000h");
  REQUIRE(t.modes().mouse_reporting == MouseReporting::Normal);
  t.feed("\x1b[?1002h");
  REQUIRE(t.modes().mouse_reporting == MouseReporting::ButtonEvent);
  t.feed("\x1b[?1002l");
  // Turning off 1002 does not disable 1000's state? We model one active
  // reporting mode; disabling the active one yields None.
  REQUIRE(t.modes().mouse_reporting == MouseReporting::None);
  t.feed("\x1b[?1000h\x1b[?1003h");
  REQUIRE(t.modes().mouse_reporting == MouseReporting::AnyEvent);
  t.feed("\x1b[?1003l");
  REQUIRE(t.modes().mouse_reporting == MouseReporting::None);
  t.feed("\x1b[?9h");
  REQUIRE(t.modes().mouse_reporting == MouseReporting::X10);
  t.feed("\x1b[?9l");
  REQUIRE(t.modes().mouse_reporting == MouseReporting::None);

  REQUIRE(t.modes().mouse_encoding == MouseEncoding::Default);
  t.feed("\x1b[?1006h");
  REQUIRE(t.modes().mouse_encoding == MouseEncoding::Sgr);
  t.feed("\x1b[?1006l");
  REQUIRE(t.modes().mouse_encoding == MouseEncoding::Default);
  t.feed("\x1b[?1005h");
  REQUIRE(t.modes().mouse_encoding == MouseEncoding::Utf8);
  t.feed("\x1b[?1005l");
  REQUIRE(t.modes().mouse_encoding == MouseEncoding::Default);
}

TEST_CASE("Standard modes: IRM 4, LNM 20, keypad ESC = / >", "[modes]") {
  Terminal t;
  t.feed("\x1b[4h");
  REQUIRE(t.modes().insert_mode);
  t.feed("\x1b[4l");
  REQUIRE(!t.modes().insert_mode);
  t.feed("\x1b[20h");
  REQUIRE(t.modes().newline_mode);
  t.feed("\x1b[20l");
  t.feed("\x1b=");
  REQUIRE(t.modes().application_keypad);
  t.feed("\x1b>");
  REQUIRE(!t.modes().application_keypad);
}

TEST_CASE("Mode 1048 saves and restores the cursor", "[modes][cursor]") {
  Terminal t({.rows = 4, .cols = 10});
  t.feed("\x1b[3;5H\x1b[31m\x1b[?1048h\x1b[0m\x1b[H");
  t.feed(
      "\x1b[?1048l"
      "Z");
  REQUIRE(t.grid().cell(2, 4).codepoint == 'Z');
  REQUIRE(t.grid().cell(2, 4).attrs.fg == Color::indexed(1));
  REQUIRE(t.cursor().row == 2);
  REQUIRE(t.cursor().col == 5);
}

TEST_CASE("Replies: DA1, DA2, XTVERSION, DSR, DECXCPR", "[modes][replies]") {
  RecordingObserver obs;
  Terminal t({.rows = 4, .cols = 12});
  t.set_observer(&obs);

  t.feed("\x1b[c");
  REQUIRE(obs.last_reply() == "\x1b[?62;1;22c");
  t.feed("\x1b[0c");
  REQUIRE(obs.last_reply() == "\x1b[?62;1;22c");
  t.feed("\x1b[>c");
  REQUIRE(obs.last_reply() == "\x1b[>0;1;0c");
  t.feed("\x1b[>q");
  REQUIRE(obs.last_reply() == "\x1bP>|Prism(0.1.0)\x1b\\");

  obs.clear();
  t.feed("\x1b[5n");
  REQUIRE(obs.last_reply() == "\x1b[0n");
  t.feed("\x1b[3;4H\x1b[6n");
  REQUIRE(obs.last_reply() == "\x1b[3;4R");
  t.feed("\x1b[?6n");
  REQUIRE(obs.last_reply() == "\x1b[?3;4R");
  t.feed("\x1b[?5n");
  REQUIRE(obs.last_reply() == "\x1b[?0n");

  t.feed("\x1b[18t");
  REQUIRE(obs.last_reply() == "\x1b[8;4;12t");
  // Title reporting is refused (title -> command injection vector).
  const auto replies_before = obs.last_reply();
  t.feed("\x1b]2;my title\x07\x1b[21t");
  REQUIRE(obs.last_reply() == replies_before);

  t.feed("\x1b[x");
  REQUIRE(obs.last_reply() == "\x1b[2;1;1;1;1;1;1x");
  t.feed("\x1b[1x");
  REQUIRE(obs.last_reply() == "\x1b[3;1;1;1;1;1;1x");
}

TEST_CASE("modifyOtherKeys resource via CSI > 4 ; n m", "[modes][keyboard]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  REQUIRE(t.modes().modify_other_keys == 0);
  t.feed("\x1b[?4m");
  REQUIRE(obs.last_reply() == "\x1b[>4;0m");
  t.feed("\x1b[>4;2m");
  REQUIRE(t.modes().modify_other_keys == 2);
  t.feed("\x1b[?4m");
  REQUIRE(obs.last_reply() == "\x1b[>4;2m");
  t.feed("\x1b[>4;0m");
  REQUIRE(t.modes().modify_other_keys == 0);
}

TEST_CASE("DECSCUSR cursor styles", "[modes][cursor]") {
  Terminal t;
  REQUIRE(t.cursor_shape() == CursorShape::Block);
  REQUIRE(t.cursor_blink());
  t.feed("\x1b[2 q");
  REQUIRE(t.cursor_shape() == CursorShape::Block);
  REQUIRE(!t.cursor_blink());
  t.feed("\x1b[3 q");
  REQUIRE(t.cursor_shape() == CursorShape::Underline);
  REQUIRE(t.cursor_blink());
  t.feed("\x1b[4 q");
  REQUIRE(t.cursor_shape() == CursorShape::Underline);
  REQUIRE(!t.cursor_blink());
  t.feed("\x1b[6 q");
  REQUIRE(t.cursor_shape() == CursorShape::Bar);
  REQUIRE(!t.cursor_blink());
  t.feed("\x1b[1 q");
  REQUIRE(t.cursor_shape() == CursorShape::Block);
  REQUIRE(t.cursor_blink());
}

TEST_CASE("Programmatic cursor style and scrollback limit setters", "[modes][cursor][scrollback]") {
  Terminal t({.rows = 2, .cols = 5, .scrollback_limit = 10});
  t.set_cursor_shape(CursorShape::Bar);
  t.set_cursor_blink(false);
  REQUIRE(t.cursor_shape() == CursorShape::Bar);
  REQUIRE(!t.cursor_blink());
  REQUIRE(t.cursor_dirty());
  // Applications still win via DECSCUSR afterwards.
  t.feed("\x1b[3 q");
  REQUIRE(t.cursor_shape() == CursorShape::Underline);
  REQUIRE(t.cursor_blink());

  t.feed("a\nb\nc\nd\ne\nf\n");
  REQUIRE(t.scrollback().size() > 2);
  t.set_scrollback_limit(2);
  REQUIRE(t.scrollback_limit() == 2);
  REQUIRE(t.scrollback().size() <= 2);
  t.set_scrollback_limit(100);
  REQUIRE(t.scrollback_limit() == 100);
  REQUIRE(t.scrollback().size() <= 2);  // growing does not resurrect lines
}

TEST_CASE("DECSTR soft reset", "[modes]") {
  Terminal t({.rows = 4, .cols = 10});
  t.feed(
      "\x1b[1;31;4m\x1b[2;3r\x1b[?25l\x1b[?1h\x1b[4h\x1b[2 q\x1b"
      "=");
  t.feed("\x1b[!p");
  REQUIRE(t.attributes() == Attributes{});
  REQUIRE(t.modes().cursor_visible);
  REQUIRE(!t.modes().application_cursor_keys);
  REQUIRE(!t.modes().insert_mode);
  REQUIRE(t.modes().auto_wrap);
  REQUIRE(!t.modes().application_keypad);
  REQUIRE(t.cursor_shape() == CursorShape::Block);
  REQUIRE(t.cursor_blink());
  // Scroll region reset to full screen.
  t.feed("\x1b[4;1H\n");
  REQUIRE(t.cursor().row == 3);
}

TEST_CASE("Keyboard encoder: characters, ctrl/alt, modifyOtherKeys", "[keyboard]") {
  Modes m;
  KeyInput ch;
  ch.key = Key::Char;
  ch.codepoint = 'a';
  REQUIRE(encode_key(ch, m) == "a");
  ch.shift = true;
  ch.codepoint = 'A';
  REQUIRE(encode_key(ch, m) == "A");
  ch.shift = false;
  ch.alt = true;
  ch.codepoint = 'a';
  REQUIRE(encode_key(ch, m) ==
          "\x1b"
          "a");
  ch.alt = false;
  ch.ctrl = true;
  REQUIRE(encode_key(ch, m) == "\x01");
  ch.codepoint = 'c';
  REQUIRE(encode_key(ch, m) == "\x03");
  ch.codepoint = ' ';
  REQUIRE(encode_key(ch, m) == std::string(1, '\0'));
  ch.codepoint = '?';
  REQUIRE(encode_key(ch, m) == std::string(1, '\x7f'));
  ch.codepoint = '1';
  REQUIRE(encode_key(ch, m) == "1");  // no legacy mapping
  ch.alt = true;
  REQUIRE(encode_key(ch, m) ==
          "\x1b"
          "1");

  // modifyOtherKeys level 1 reports alt+char as CSI 27;3;code~
  m.modify_other_keys = 1;
  ch.ctrl = false;
  ch.alt = true;
  ch.codepoint = 'x';
  REQUIRE(encode_key(ch, m) == "\x1b[27;3;120~");
  // Level 1 still uses legacy ctrl letter encoding.
  ch.alt = false;
  ch.ctrl = true;
  ch.codepoint = 'c';
  REQUIRE(encode_key(ch, m) == "\x03");
  // Level 2 reports shifted chars too.
  m.modify_other_keys = 2;
  KeyInput shifted;
  shifted.key = Key::Char;
  shifted.codepoint = 'A';
  shifted.shift = true;
  REQUIRE(encode_key(shifted, m) == "\x1b[27;2;65~");
}

TEST_CASE("Keyboard encoder: special keys and cursor key mode", "[keyboard]") {
  Modes m;
  auto key = [](Key k) {
    KeyInput in;
    in.key = k;
    return in;
  };
  REQUIRE(encode_key(key(Key::Up), m) == "\x1b[A");
  REQUIRE(encode_key(key(Key::Down), m) == "\x1b[B");
  REQUIRE(encode_key(key(Key::Right), m) == "\x1b[C");
  REQUIRE(encode_key(key(Key::Left), m) == "\x1b[D");
  m.application_cursor_keys = true;
  REQUIRE(encode_key(key(Key::Up), m) == "\x1bOA");
  REQUIRE(encode_key(key(Key::Left), m) == "\x1bOD");
  REQUIRE(encode_key(key(Key::Home), m) == "\x1bOH");
  REQUIRE(encode_key(key(Key::End), m) == "\x1bOF");
  m.application_cursor_keys = false;
  REQUIRE(encode_key(key(Key::Home), m) == "\x1b[H");
  REQUIRE(encode_key(key(Key::End), m) == "\x1b[F");

  KeyInput ctrl_up;
  ctrl_up.key = Key::Up;
  ctrl_up.ctrl = true;
  REQUIRE(encode_key(ctrl_up, m) == "\x1b[1;5A");
  KeyInput shift_f3;
  shift_f3.key = Key::F3;
  shift_f3.shift = true;
  REQUIRE(encode_key(shift_f3, m) == "\x1b[1;2R");

  REQUIRE(encode_key(key(Key::F1), m) == "\x1bOP");
  REQUIRE(encode_key(key(Key::F4), m) == "\x1bOS");
  REQUIRE(encode_key(key(Key::F5), m) == "\x1b[15~");
  REQUIRE(encode_key(key(Key::F6), m) == "\x1b[17~");
  REQUIRE(encode_key(key(Key::F7), m) == "\x1b[18~");
  REQUIRE(encode_key(key(Key::F8), m) == "\x1b[19~");
  REQUIRE(encode_key(key(Key::F9), m) == "\x1b[20~");
  REQUIRE(encode_key(key(Key::F10), m) == "\x1b[21~");
  REQUIRE(encode_key(key(Key::F11), m) == "\x1b[23~");
  REQUIRE(encode_key(key(Key::F12), m) == "\x1b[24~");
  REQUIRE(encode_key(key(Key::Insert), m) == "\x1b[2~");
  REQUIRE(encode_key(key(Key::Delete), m) == "\x1b[3~");
  REQUIRE(encode_key(key(Key::PageUp), m) == "\x1b[5~");
  REQUIRE(encode_key(key(Key::PageDown), m) == "\x1b[6~");
  REQUIRE(encode_key(key(Key::Enter), m) == "\r");
  REQUIRE(encode_key(key(Key::Tab), m) == "\t");
  REQUIRE(encode_key(key(Key::Backspace), m) == "\x7f");
  REQUIRE(encode_key(key(Key::Escape), m) == "\x1b");

  KeyInput shift_tab;
  shift_tab.key = Key::Tab;
  shift_tab.shift = true;
  REQUIRE(encode_key(shift_tab, m) == "\x1b[Z");
  KeyInput ctrl_bs;
  ctrl_bs.key = Key::Backspace;
  ctrl_bs.ctrl = true;
  // Ctrl+Backspace is word-erase (^W), not single-char delete (^H).
  REQUIRE(encode_key(ctrl_bs, m) == "\x17");
}

TEST_CASE("Keyboard encoder: keypad normal and application mode", "[keyboard]") {
  Modes m;
  auto key = [](Key k) {
    KeyInput in;
    in.key = k;
    return in;
  };
  REQUIRE(encode_key(key(Key::Keypad7), m) == "7");
  REQUIRE(encode_key(key(Key::KeypadEnter), m) == "\r");
  REQUIRE(encode_key(key(Key::KeypadPlus), m) == "+");
  REQUIRE(encode_key(key(Key::KeypadDivide), m) == "/");
  m.application_keypad = true;
  REQUIRE(encode_key(key(Key::Keypad0), m) == "\x1bOp");
  REQUIRE(encode_key(key(Key::Keypad7), m) == "\x1bOw");
  REQUIRE(encode_key(key(Key::Keypad9), m) == "\x1bOy");
  REQUIRE(encode_key(key(Key::KeypadMultiply), m) == "\x1bOj");
  REQUIRE(encode_key(key(Key::KeypadPlus), m) == "\x1bOk");
  REQUIRE(encode_key(key(Key::KeypadComma), m) == "\x1bOl");
  REQUIRE(encode_key(key(Key::KeypadMinus), m) == "\x1bOm");
  REQUIRE(encode_key(key(Key::KeypadPeriod), m) == "\x1bOn");
  REQUIRE(encode_key(key(Key::KeypadDivide), m) == "\x1bOo");
  REQUIRE(encode_key(key(Key::KeypadEnter), m) == "\x1bOM");
  REQUIRE(encode_key(key(Key::KeypadEqual), m) == "\x1bOX");
}

TEST_CASE("Bracketed paste wrapping", "[keyboard][paste]") {
  REQUIRE(wrap_bracketed_paste("hi\nthere", false) == "hi\nthere");
  REQUIRE(wrap_bracketed_paste("hi", true) == "\x1b[200~hi\x1b[201~");
  REQUIRE(wrap_bracketed_paste("", true) == "\x1b[200~\x1b[201~");
}

TEST_CASE("Mouse encoder: SGR (1006) press, release, motion, wheel, modifiers", "[mouse]") {
  Modes m;
  m.mouse_reporting = MouseReporting::Normal;
  m.mouse_encoding = MouseEncoding::Sgr;

  MouseInput in;
  in.button = MouseButton::Left;
  in.type = MouseEventType::Press;
  in.col = 5;
  in.row = 7;
  REQUIRE(encode_mouse(m, in) == "\x1b[<0;5;7M");

  in.type = MouseEventType::Release;
  REQUIRE(encode_mouse(m, in) == "\x1b[<0;5;7m");
  in.button = MouseButton::Middle;
  REQUIRE(encode_mouse(m, in) == "\x1b[<1;5;7m");

  in.type = MouseEventType::Press;
  in.button = MouseButton::Right;
  in.shift = true;
  in.alt = true;
  in.ctrl = true;
  REQUIRE(encode_mouse(m, in) == "\x1b[<30;5;7M");  // 2 + 4 + 8 + 16 = 30
  in.shift = false;
  in.alt = false;
  in.ctrl = false;

  in.type = MouseEventType::Wheel;
  in.button = MouseButton::WheelUp;
  REQUIRE(encode_mouse(m, in) == "\x1b[<64;5;7M");
  in.button = MouseButton::WheelDown;
  REQUIRE(encode_mouse(m, in) == "\x1b[<65;5;7M");

  // Normal mode ignores motion; button-event reports drags; any-event all.
  in.type = MouseEventType::Motion;
  in.button = MouseButton::Left;
  REQUIRE(encode_mouse(m, in).empty());
  m.mouse_reporting = MouseReporting::ButtonEvent;
  REQUIRE(encode_mouse(m, in) == "\x1b[<32;5;7M");
  in.button = MouseButton::None;
  REQUIRE(encode_mouse(m, in).empty());
  m.mouse_reporting = MouseReporting::AnyEvent;
  REQUIRE(encode_mouse(m, in) == "\x1b[<35;5;7M");
}

TEST_CASE("Mouse encoder: legacy X10 bytes and UTF-8", "[mouse]") {
  Modes m;
  m.mouse_reporting = MouseReporting::Normal;
  MouseInput in;
  in.button = MouseButton::Left;
  in.type = MouseEventType::Press;
  in.col = 1;
  in.row = 2;
  REQUIRE(encode_mouse(m, in) == "\x1b[M\x20\x21\x22");
  in.type = MouseEventType::Release;
  REQUIRE(encode_mouse(m, in) == "\x1b[M\x23\x21\x22");
  in.type = MouseEventType::Press;
  in.button = MouseButton::WheelUp;
  REQUIRE(encode_mouse(m, in) == "\x1b[M\x60\x21\x22");  // 32 + 64 = 0x60
  in.button = MouseButton::Left;
  in.ctrl = true;
  REQUIRE(encode_mouse(m, in) == "\x1b[M\x30\x21\x22");  // 32 + 16 = 0x30

  m.mouse_reporting = MouseReporting::X10;
  in.ctrl = false;
  REQUIRE(encode_mouse(m, in) == "\x1b[M\x20\x21\x22");
  in.type = MouseEventType::Release;
  REQUIRE(encode_mouse(m, in).empty());
  in.type = MouseEventType::Press;
  in.button = MouseButton::WheelUp;
  REQUIRE(encode_mouse(m, in).empty());

  m.mouse_reporting = MouseReporting::Normal;
  m.mouse_encoding = MouseEncoding::Default;
  in.button = MouseButton::Left;
  in.type = MouseEventType::Press;
  in.col = 300;
  in.row = 10;
  REQUIRE(encode_mouse(m, in).empty());  // legacy coords max 223

  m.mouse_encoding = MouseEncoding::Utf8;
  REQUIRE(encode_mouse(m, in) == "\x1b[M\x20\xc5\x8c\x2a");  // 32+300=332 -> U+014C
  m.mouse_reporting = MouseReporting::None;
  REQUIRE(encode_mouse(m, in).empty());
}
