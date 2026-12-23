// SPDX-License-Identifier: MIT
// Prism vtcore — terminal modes (DECSET/DECRST + standard ANSI modes).
#pragma once

#include <cstdint>

namespace prism::vtcore {

enum class MouseReporting : std::uint8_t {
  None = 0,
  X10 = 1,          ///< DECSET 9: press only, legacy encoding.
  Normal = 2,       ///< DECSET 1000
  ButtonEvent = 3,  ///< DECSET 1002: drag while a button is held
  AnyEvent = 4,     ///< DECSET 1003: all motion
};

enum class MouseEncoding : std::uint8_t {
  Default = 0,  ///< X10 bytes: ESC [ M Cb Cx Cy
  Utf8 = 1,     ///< DECSET 1005: X10 with UTF-8 coordinates
  Sgr = 2,      ///< DECSET 1006: ESC [ < b ; x ; y M/m
};

/// Snapshot of all terminal modes controlled by SM/RM/DECSET/DECRST.
struct Modes {
  bool application_cursor_keys = false;  ///< DECCKM (?1)
  bool origin_mode = false;              ///< DECOM (?6)
  bool auto_wrap = true;                 ///< DECAWM (?7)
  bool cursor_visible = true;            ///< DECTCEM (?25)
  bool alt_screen = false;               ///< ?47 / ?1047 / ?1049
  bool bracketed_paste = false;          ///< ?2004
  bool focus_events = false;             ///< ?1004
  bool application_keypad = false;       ///< DECKPAM / DECKPNM (ESC = / >)
  bool insert_mode = false;              ///< IRM (4)
  bool newline_mode = false;             ///< LNM (20)
  bool reverse_video = false;            ///< DECSCNM (?5)
  bool synchronized_output = false;      ///< ?2026 (renderer batches frames)
  /// xterm modifyOtherKeys resource (0=off, 1, 2), set via CSI > 4 ; n m.
  int modify_other_keys = 0;
  MouseReporting mouse_reporting = MouseReporting::None;
  MouseEncoding mouse_encoding = MouseEncoding::Default;
};

}  // namespace prism::vtcore
