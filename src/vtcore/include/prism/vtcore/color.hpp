// SPDX-License-Identifier: MIT
// Prism vtcore — terminal colors (pure C++20, no Qt).
#pragma once

#include <cstdint>

namespace prism::vtcore {

/// 24-bit RGB color.
struct Rgb {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  friend constexpr bool operator==(const Rgb&, const Rgb&) = default;
};

/// A terminal color: either the default palette slot, an ANSI 256-color index,
/// or a direct 24-bit RGB value. Four bytes, trivially copyable.
class Color {
 public:
  enum class Kind : std::uint8_t { Default = 0, Indexed = 1, Rgb = 2 };

  constexpr Color() noexcept = default;

  /// Palette index 0..255 (0..15 are the theme's ANSI colors).
  static constexpr Color indexed(std::uint8_t index) noexcept {
    Color c;
    c.kind_ = Kind::Indexed;
    c.r_ = index;
    return c;
  }

  /// Direct 24-bit color.
  static constexpr Color rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept {
    Color c;
    c.kind_ = Kind::Rgb;
    c.r_ = r;
    c.g_ = g;
    c.b_ = b;
    return c;
  }

  static constexpr Color rgb(Rgb v) noexcept { return rgb(v.r, v.g, v.b); }

  constexpr Kind kind() const noexcept { return kind_; }
  constexpr bool is_default() const noexcept { return kind_ == Kind::Default; }
  constexpr bool is_indexed() const noexcept { return kind_ == Kind::Indexed; }
  constexpr bool is_rgb() const noexcept { return kind_ == Kind::Rgb; }

  /// Valid when kind() == Kind::Indexed.
  constexpr std::uint8_t index() const noexcept { return r_; }

  /// For Kind::Rgb returns the stored components; for Kind::Indexed the
  /// components are undefined (returns r_ in all fields) — resolve through the
  /// palette first.
  constexpr Rgb rgb_value() const noexcept {
    return kind_ == Kind::Rgb ? Rgb{r_, g_, b_} : Rgb{r_, r_, r_};
  }

  friend constexpr bool operator==(const Color&, const Color&) = default;

 private:
  Kind kind_ = Kind::Default;
  std::uint8_t r_ = 0;
  std::uint8_t g_ = 0;
  std::uint8_t b_ = 0;
};

static_assert(sizeof(Color) == 4, "Color must stay 4 bytes");

}  // namespace prism::vtcore
