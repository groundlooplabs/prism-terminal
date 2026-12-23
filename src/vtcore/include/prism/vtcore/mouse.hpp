// SPDX-License-Identifier: MIT
// Prism vtcore — mouse report encoding (X10, SGR 1006, UTF-8 1005).
#pragma once

#include <cstdint>
#include <string>

#include "prism/vtcore/modes.hpp"

namespace prism::vtcore {

enum class MouseButton : std::uint8_t {
  None = 0,
  Left,
  Middle,
  Right,
  WheelUp,
  WheelDown,
  WheelLeft,
  WheelRight,
  Button8,
  Button9,
  Button10,
  Button11,
};

enum class MouseEventType : std::uint8_t {
  Press = 0,
  Release = 1,
  Motion = 2,
  Wheel = 3,
};

/// One mouse event in 1-based terminal cell coordinates (col, row).
struct MouseInput {
  MouseButton button = MouseButton::None;
  MouseEventType type = MouseEventType::Press;
  int col = 1;
  int row = 1;
  bool shift = false;
  bool alt = false;
  bool ctrl = false;
};

/// Encode a mouse event according to the active reporting mode (DECSET
/// 9/1000/1002/1003) and encoding (default X10 bytes, 1005 UTF-8, 1006 SGR).
/// Returns an empty string when the event should not be reported.
std::string encode_mouse(const Modes& modes, const MouseInput& input);

}  // namespace prism::vtcore
