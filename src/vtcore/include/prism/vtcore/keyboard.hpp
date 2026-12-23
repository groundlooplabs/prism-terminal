// SPDX-License-Identifier: MIT
// Prism vtcore — keyboard input encoding (PLAN.md T1.4).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "prism/vtcore/modes.hpp"

namespace prism::vtcore {

/// Logical key identifiers for encode_key().
enum class Key : std::uint16_t {
  None = 0,
  Char,  ///< Printable character in KeyInput::codepoint
  Enter,
  Tab,
  Backspace,
  Escape,
  Up,
  Down,
  Right,
  Left,
  Home,
  End,
  PageUp,
  PageDown,
  Insert,
  Delete,
  F1,
  F2,
  F3,
  F4,
  F5,
  F6,
  F7,
  F8,
  F9,
  F10,
  F11,
  F12,
  Keypad0,
  Keypad1,
  Keypad2,
  Keypad3,
  Keypad4,
  Keypad5,
  Keypad6,
  Keypad7,
  Keypad8,
  Keypad9,
  KeypadMultiply,
  KeypadPlus,
  KeypadComma,
  KeypadMinus,
  KeypadPeriod,
  KeypadDivide,
  KeypadEnter,
  KeypadEqual,
};

/// One key press from the GUI layer.
struct KeyInput {
  Key key = Key::None;
  /// Unicode code point when key == Key::Char.
  char32_t codepoint = 0;
  bool ctrl = false;
  bool alt = false;
  bool shift = false;
};

/// Encode a key press into bytes to send to the pty.
///
/// Honors modes.application_cursor_keys (DECCKM), modes.application_keypad
/// (DECKPAM) and modes.modify_other_keys (xterm modifyOtherKeys levels 1/2).
/// Unmapped combinations return an empty string.
std::string encode_key(const KeyInput& input, const Modes& modes);

/// Wrap pasted text in bracketed-paste markers (CSI 200~ / CSI 201~) when
/// enabled; otherwise returns the text unchanged.
/// Remove control characters from pasted text (ESC, other C0 except TAB/LF/CR,
/// DEL, C1). Prevents a clipboard payload from ending the bracketed paste early.
std::string sanitize_paste(std::string_view text);

std::string wrap_bracketed_paste(std::string_view text, bool enabled);

}  // namespace prism::vtcore
