// SPDX-License-Identifier: MIT
// Prism vtcore — cell attributes (SGR state).
#pragma once

#include <cstdint>

#include "prism/vtcore/color.hpp"

namespace prism::vtcore {

/// Underline styles supported by SGR 4:x / 21.
enum class UnderlineStyle : std::uint8_t {
  None = 0,
  Single = 1,
  Double = 2,
  Curly = 3,
  Dotted = 4,
  Dashed = 5,
};

/// Visual attributes attached to every cell (and the active pen).
struct Attributes {
  Color fg;               ///< Default means "use theme foreground".
  Color bg;               ///< Default means "use theme background".
  Color underline_color;  ///< Default means "use foreground color" (SGR 58/59).
  std::uint32_t flags = 0;
  UnderlineStyle underline = UnderlineStyle::None;

  enum Flag : std::uint32_t {
    kBold = 1u << 0,
    kDim = 1u << 1,
    kItalic = 1u << 2,
    kBlink = 1u << 3,       ///< Slow blink (SGR 5)
    kRapidBlink = 1u << 4,  ///< Rapid blink (SGR 6)
    kReverse = 1u << 5,     ///< SGR 7
    kHidden = 1u << 6,      ///< SGR 8 (invisible)
    kStrikethrough = 1u << 7,
    kOverline = 1u << 8,
  };

  constexpr bool has(Flag f) const noexcept { return (flags & f) != 0; }
  constexpr void set(Flag f, bool on = true) noexcept {
    flags = on ? (flags | f) : (flags & ~static_cast<std::uint32_t>(f));
  }
  constexpr bool bold() const noexcept { return has(kBold); }
  constexpr bool dim() const noexcept { return has(kDim); }
  constexpr bool italic() const noexcept { return has(kItalic); }
  constexpr bool blink() const noexcept { return has(kBlink) || has(kRapidBlink); }
  constexpr bool rapid_blink() const noexcept { return has(kRapidBlink); }
  constexpr bool reverse() const noexcept { return has(kReverse); }
  constexpr bool hidden() const noexcept { return has(kHidden); }
  constexpr bool strikethrough() const noexcept { return has(kStrikethrough); }
  constexpr bool overline() const noexcept { return has(kOverline); }

  friend constexpr bool operator==(const Attributes&, const Attributes&) = default;
};

}  // namespace prism::vtcore
