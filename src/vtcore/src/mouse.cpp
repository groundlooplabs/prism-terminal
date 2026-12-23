// SPDX-License-Identifier: MIT
#include "prism/vtcore/mouse.hpp"

#include <string>

#include "prism/vtcore/cell.hpp"

namespace prism::vtcore {

namespace {

int base_code(MouseButton b) {
  switch (b) {
    case MouseButton::Left: return 0;
    case MouseButton::Middle: return 1;
    case MouseButton::Right: return 2;
    case MouseButton::None: return 3;
    case MouseButton::WheelUp: return 64;
    case MouseButton::WheelDown: return 65;
    case MouseButton::WheelLeft: return 66;
    case MouseButton::WheelRight: return 67;
    case MouseButton::Button8: return 128;
    case MouseButton::Button9: return 129;
    case MouseButton::Button10: return 130;
    case MouseButton::Button11: return 131;
  }
  return 3;
}

bool is_wheel(MouseButton b) {
  return b == MouseButton::WheelUp || b == MouseButton::WheelDown || b == MouseButton::WheelLeft ||
         b == MouseButton::WheelRight;
}

}  // namespace

std::string encode_mouse(const Modes& modes, const MouseInput& in) {
  const MouseReporting reporting = modes.mouse_reporting;
  if (reporting == MouseReporting::None) return "";

  MouseEventType type = in.type;
  if (in.button != MouseButton::None && is_wheel(in.button)) type = MouseEventType::Wheel;

  // X10 only reports button presses (not wheel/release/motion).
  if (reporting == MouseReporting::X10) {
    if (type != MouseEventType::Press) return "";
    if (in.button != MouseButton::Left && in.button != MouseButton::Middle &&
        in.button != MouseButton::Right) {
      return "";
    }
  } else if (type == MouseEventType::Motion) {
    if (reporting == MouseReporting::Normal) return "";
    if (reporting == MouseReporting::ButtonEvent && in.button == MouseButton::None) return "";
  }

  const int col = in.col < 1 ? 1 : in.col;
  const int row = in.row < 1 ? 1 : in.row;
  int modifiers = (in.shift ? 4 : 0) + (in.alt ? 8 : 0) + (in.ctrl ? 16 : 0);
  int code = base_code(in.button);

  if (type == MouseEventType::Motion) {
    code += 32;
  } else if (type == MouseEventType::Release && reporting != MouseReporting::X10) {
    // Legacy encodings report a generic release (3); SGR reports the button.
    if (modes.mouse_encoding != MouseEncoding::Sgr) code = 3;
  }
  if (reporting == MouseReporting::AnyEvent && type == MouseEventType::Motion &&
      in.button == MouseButton::None) {
    code = 3 + 32;
  }

  if (modes.mouse_encoding == MouseEncoding::Sgr) {
    std::string out = "\x1b[<";
    out += std::to_string(code + modifiers);
    out.push_back(';');
    out += std::to_string(col);
    out.push_back(';');
    out += std::to_string(row);
    out.push_back(type == MouseEventType::Release ? 'm' : 'M');
    return out;
  }

  // Legacy X10 byte encoding (Default) or UTF-8 (1005).
  int cb = 32 + code + modifiers;
  int cx = 32 + col;
  int cy = 32 + row;
  if (modes.mouse_encoding == MouseEncoding::Default) {
    if (cb > 255 || cx > 255 || cy > 255) return "";
    std::string out = "\x1b[M";
    out.push_back(static_cast<char>(cb));
    out.push_back(static_cast<char>(cx));
    out.push_back(static_cast<char>(cy));
    return out;
  }
  std::string out = "\x1b[M";
  append_utf8(out, static_cast<char32_t>(cb));
  append_utf8(out, static_cast<char32_t>(cx));
  append_utf8(out, static_cast<char32_t>(cy));
  return out;
}

}  // namespace prism::vtcore
