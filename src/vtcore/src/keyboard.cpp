// SPDX-License-Identifier: MIT
#include "prism/vtcore/keyboard.hpp"

#include <string>

#include "prism/vtcore/cell.hpp"

namespace prism::vtcore {

namespace {

std::string csi_mod(int mod, char final) {
  std::string out = "\x1b[1;";
  out += std::to_string(mod);
  out.push_back(final);
  return out;
}

std::string csi_tilde(int code, int mod) {
  std::string out = "\x1b[";
  out += std::to_string(code);
  if (mod > 1) {
    out.push_back(';');
    out += std::to_string(mod);
  }
  out.push_back('~');
  return out;
}

}  // namespace

std::string encode_key(const KeyInput& in, const Modes& modes) {
  const int mod = 1 + (in.shift ? 1 : 0) + (in.alt ? 2 : 0) + (in.ctrl ? 4 : 0);

  auto cursor_key = [&](char final) -> std::string {
    if (mod > 1) return csi_mod(mod, final);
    std::string out = modes.application_cursor_keys ? "\x1bO" : "\x1b[";
    out.push_back(final);
    return out;
  };

  switch (in.key) {
    case Key::None:
      return {};

    case Key::Char: {
      if (in.codepoint == 0) return {};
      if (in.ctrl) {
        // Legacy C0 mapping: Ctrl+A..Z -> 0x01..0x1A, and friends.
        int mapped = -1;
        if (in.codepoint >= 'a' && in.codepoint <= 'z') mapped = static_cast<int>(in.codepoint - 'a') + 1;
        else if (in.codepoint >= 'A' && in.codepoint <= 'Z') mapped = static_cast<int>(in.codepoint - 'A') + 1;
        else if (in.codepoint == '@' || in.codepoint == ' ') mapped = 0;
        else if (in.codepoint >= '[' && in.codepoint <= '_') mapped = static_cast<int>(in.codepoint - '[') + 27;
        else if (in.codepoint == '?') mapped = 127;
        if (mapped >= 0) {
          std::string out;
          if (in.alt) out.push_back('\x1b');
          out.push_back(static_cast<char>(mapped));
          return out;
        }
      }
      if (modes.modify_other_keys >= 1 &&
          (in.alt || in.ctrl || (modes.modify_other_keys >= 2 && in.shift))) {
        return "\x1b[27;" + std::to_string(mod) + ";" + std::to_string(in.codepoint) + "~";
      }
      std::string out;
      if (in.alt) out.push_back('\x1b');
      append_utf8(out, in.codepoint);
      return out;
    }

    case Key::Enter:
      return in.alt ? std::string("\x1b\r") : std::string("\r");

    case Key::Tab:
      if (in.shift) return "\x1b[Z";
      return in.alt ? std::string("\x1b\t") : std::string("\t");

    case Key::Backspace:
      // Ctrl+Backspace erases a word in every shell's line editor: ^W is
      // unix-word-rubout (bash) / backward-kill-word (zsh, fish). ^H would
      // only delete one character (backward-delete-char).
      if (in.ctrl) return "\x17";
      return in.alt ? std::string("\x1b\x7f") : std::string("\x7f");

    case Key::Escape:
      return "\x1b";

    case Key::Up:
      return cursor_key('A');
    case Key::Down:
      return cursor_key('B');
    case Key::Right:
      return cursor_key('C');
    case Key::Left:
      return cursor_key('D');
    case Key::Home:
      if (mod > 1) return csi_mod(mod, 'H');
      return modes.application_cursor_keys ? "\x1bOH" : "\x1b[H";
    case Key::End:
      if (mod > 1) return csi_mod(mod, 'F');
      return modes.application_cursor_keys ? "\x1bOF" : "\x1b[F";

    case Key::F1:
    case Key::F2:
    case Key::F3:
    case Key::F4: {
      const char final = static_cast<char>('P' + (static_cast<int>(in.key) - static_cast<int>(Key::F1)));
      if (mod > 1) return csi_mod(mod, final);
      std::string out = "\x1bO";
      out.push_back(final);
      return out;
    }
    case Key::F5: return csi_tilde(15, mod);
    case Key::F6: return csi_tilde(17, mod);
    case Key::F7: return csi_tilde(18, mod);
    case Key::F8: return csi_tilde(19, mod);
    case Key::F9: return csi_tilde(20, mod);
    case Key::F10: return csi_tilde(21, mod);
    case Key::F11: return csi_tilde(23, mod);
    case Key::F12: return csi_tilde(24, mod);
    case Key::Insert: return csi_tilde(2, mod);
    case Key::Delete: return csi_tilde(3, mod);
    case Key::PageUp: return csi_tilde(5, mod);
    case Key::PageDown: return csi_tilde(6, mod);

    case Key::Keypad0:
    case Key::Keypad1:
    case Key::Keypad2:
    case Key::Keypad3:
    case Key::Keypad4:
    case Key::Keypad5:
    case Key::Keypad6:
    case Key::Keypad7:
    case Key::Keypad8:
    case Key::Keypad9: {
      const int digit = static_cast<int>(in.key) - static_cast<int>(Key::Keypad0);
      if (modes.application_keypad) {
        std::string out = "\x1bO";
        out.push_back(static_cast<char>('p' + digit));
        return out;
      }
      return std::string(1, static_cast<char>('0' + digit));
    }
    case Key::KeypadMultiply:
      return modes.application_keypad ? std::string("\x1bOj") : std::string("*");
    case Key::KeypadPlus:
      return modes.application_keypad ? std::string("\x1bOk") : std::string("+");
    case Key::KeypadComma:
      return modes.application_keypad ? std::string("\x1bOl") : std::string(",");
    case Key::KeypadMinus:
      return modes.application_keypad ? std::string("\x1bOm") : std::string("-");
    case Key::KeypadPeriod:
      return modes.application_keypad ? std::string("\x1bOn") : std::string(".");
    case Key::KeypadDivide:
      return modes.application_keypad ? std::string("\x1bOo") : std::string("/");
    case Key::KeypadEnter:
      return modes.application_keypad ? std::string("\x1bOM") : std::string("\r");
    case Key::KeypadEqual:
      return modes.application_keypad ? std::string("\x1bOX") : std::string("=");
  }
  return {};
}

std::string sanitize_paste(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    // Keep tab, LF and CR; drop ESC (which would terminate a bracketed paste
    // and smuggle in commands) and every other C0 control plus DEL.
    if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0x7f) continue;
    // C1 controls (U+0080..U+009F) as UTF-8: 0xC2 0x80..0x9F. CSI (U+009B)
    // is interpreted as an escape introducer by some terminals/apps.
    if (c == 0xC2 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) >= 0x80 &&
        static_cast<unsigned char>(text[i + 1]) <= 0x9F) {
      ++i;
      continue;
    }
    out.push_back(static_cast<char>(c));
  }
  return out;
}

std::string wrap_bracketed_paste(std::string_view text, bool enabled) {
  const std::string clean = sanitize_paste(text);
  if (!enabled) return clean;
  std::string out;
  out.reserve(clean.size() + 12);
  out += "\x1b[200~";
  out += clean;
  out += "\x1b[201~";
  return out;
}

}  // namespace prism::vtcore
