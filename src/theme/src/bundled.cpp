// SPDX-License-Identifier: MIT
// Prism theme — built-in and bundled themes (T5.3).
#include "prism/theme/theme.hpp"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace prism::theme {

namespace {

constexpr vtcore::Rgb hex(std::uint32_t v) {
  return vtcore::Rgb{static_cast<std::uint8_t>((v >> 16) & 0xFF),
                     static_cast<std::uint8_t>((v >> 8) & 0xFF),
                     static_cast<std::uint8_t>(v & 0xFF)};
}

vtcore::Rgb blend(vtcore::Rgb a, vtcore::Rgb b, double t) {
  auto mix = [t](std::uint8_t x, std::uint8_t y) {
    const double v = static_cast<double>(x) * t + static_cast<double>(y) * (1.0 - t);
    return static_cast<std::uint8_t>(v + 0.5);
  };
  return vtcore::Rgb{mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}

Theme make_theme(const char* name, bool light, std::uint32_t fg, std::uint32_t bg,
                 std::uint32_t cursor, std::uint32_t sel_fg, std::uint32_t sel_bg,
                 const std::array<std::uint32_t, 16>& palette, std::uint32_t accent = 0) {
  Theme t;
  t.name = name;
  t.light = light;
  t.fg = hex(fg);
  t.bg = hex(bg);
  t.cursor = hex(cursor);
  t.selection_fg = hex(sel_fg);
  t.selection_bg = hex(sel_bg);
  for (std::size_t i = 0; i < 16; ++i) t.palette[i] = hex(palette[i]);

  // Derive UI tokens from the terminal colors.
  t.ui_bg = t.bg;
  t.ui_fg = t.fg;
  t.ui_muted = blend(t.fg, t.bg, 0.52);
  t.ui_border = blend(t.fg, t.bg, 0.80);
  t.ui_accent = accent != 0 ? hex(accent) : t.palette[4];
  t.ui_error = t.palette[1];
  t.ui_warning = t.palette[3];
  t.ui_success = t.palette[2];
  ensure_ui_contrast(t);
  return t;
}

}  // namespace

Theme Theme::default_dark() {
  return make_theme(
      "prism-dark", false, 0xe5e5e5, 0x121216, 0xffffff, 0xffffff, 0x3a4a6a,
      {0x1c1c1c, 0xe05b5b, 0x5cb85c, 0xd8b44a, 0x5f87d8, 0xb46fd8, 0x4fb4c0, 0xd0d0d0, 0x707070,
       0xff7a7a, 0x7cd87c, 0xf0d06a, 0x7aa2f0, 0xd08cf0, 0x6cd0dc, 0xffffff},
      0x7aa2f0);
}

Theme Theme::prism_light() {
  return make_theme(
      "prism-light", true, 0x1c1c22, 0xf5f5f0, 0x1c1c22, 0xffffff, 0x4a6a9a,
      {0x2a2a33, 0xc03a3a, 0x2f8a46, 0x9a6a00, 0x2f62c4, 0x8a3fb8, 0x1a7f8a, 0xc8c8c8, 0x6a6a75,
       0xd84a4a, 0x3fa85a, 0xb07a00, 0x4a7fe0, 0xa85fd0, 0x2a9aa8, 0xffffff},
      0x2f62c4);
}

std::vector<Theme> Theme::bundled() {
  using A = std::array<std::uint32_t, 16>;
  std::vector<Theme> out;
  out.push_back(default_dark());
  out.push_back(prism_light());
  out.push_back(
      make_theme("catppuccin-mocha", false, 0xcdd6f4, 0x1e1e2e, 0xf5e0dc, 0x1e1e2e, 0x585b70,
                 A{0x45475a, 0xf38ba8, 0xa6e3a1, 0xf9e2af, 0x89b4fa, 0xf5c2e7, 0x94e2d5, 0xbac2de,
                   0x585b70, 0xf38ba8, 0xa6e3a1, 0xf9e2af, 0x89b4fa, 0xf5c2e7, 0x94e2d5, 0xa6adc8},
                 0x89b4fa));
  out.push_back(
      make_theme("catppuccin-latte", true, 0x4c4f69, 0xeff1f5, 0xdc8a78, 0xeff1f5, 0xacb0be,
                 A{0x5c5f77, 0xd20f39, 0x40a02b, 0xdf8e1d, 0x1e66f5, 0xea76cb, 0x179299, 0xacb0be,
                   0x6c6f85, 0xd20f39, 0x40a02b, 0xdf8e1d, 0x1e66f5, 0xea76cb, 0x179299, 0x9ca0b0},
                 0x1e66f5));
  out.push_back(
      make_theme("gruvbox-dark", false, 0xebdbb2, 0x282828, 0xfe8019, 0x282828, 0x504945,
                 A{0x282828, 0xcc241d, 0x98971a, 0xd79921, 0x458588, 0xb16286, 0x689d6a, 0xa89984,
                   0x928374, 0xfb4934, 0xb8bb26, 0xfabd2f, 0x83a598, 0xd3869b, 0x8ec07c, 0xebdbb2},
                 0x83a598));
  out.push_back(
      make_theme("gruvbox-light", true, 0x3c3836, 0xfbf1c7, 0xaf3a03, 0xfbf1c7, 0xd5c4a1,
                 A{0x3c3836, 0xcc241d, 0x98971a, 0xd79921, 0x458588, 0xb16286, 0x689d6a, 0x7c6f64,
                   0x928374, 0x9d0006, 0x79740e, 0xb57614, 0x076678, 0x8f3f71, 0x427b58, 0x3c3836},
                 0x076678));
  out.push_back(
      make_theme("tokyo-night", false, 0xc0caf5, 0x1a1b26, 0xc0caf5, 0x1a1b26, 0x33467c,
                 A{0x15161e, 0xf7768e, 0x9ece6a, 0xe0af68, 0x7aa2f7, 0xbb9af7, 0x7dcfff, 0xa9b1d6,
                   0x414868, 0xf7768e, 0x9ece6a, 0xe0af68, 0x7aa2f7, 0xbb9af7, 0x7dcfff, 0xc0caf5},
                 0x7aa2f7));
  out.push_back(
      make_theme("nord", false, 0xd8dee9, 0x2e3440, 0xd8dee9, 0x2e3440, 0x434c5e,
                 A{0x3b4252, 0xbf616a, 0xa3be8c, 0xebcb8b, 0x81a1c1, 0xb48ead, 0x88c0d0, 0xe5e9f0,
                   0x4c566a, 0xbf616a, 0xa3be8c, 0xebcb8b, 0x81a1c1, 0xb48ead, 0x8fbcbb, 0xeceff4},
                 0x88c0d0));
  out.push_back(
      make_theme("dracula", false, 0xf8f8f2, 0x282a36, 0xf8f8f2, 0x282a36, 0x44475a,
                 A{0x21222c, 0xff5555, 0x50fa7b, 0xf1fa8c, 0xbd93f9, 0xff79c6, 0x8be9fd, 0xf8f8f2,
                   0x6272a4, 0xff6e6e, 0x69ff94, 0xffffa5, 0xd6acff, 0xff92df, 0xa4ffff, 0xffffff},
                 0xbd93f9));
  out.push_back(
      make_theme("solarized-dark", false, 0x93a1a1, 0x002b36, 0x93a1a1, 0x002b36, 0x073642,
                 A{0x073642, 0xdc322f, 0x859900, 0xb58900, 0x268bd2, 0xd33682, 0x2aa198, 0xeee8d5,
                   0x002b36, 0xcb4b16, 0x586e75, 0x657b83, 0x839496, 0x6c71c4, 0x93a1a1, 0xfdf6e3},
                 0x268bd2));
  out.push_back(
      make_theme("solarized-light", true, 0x586e75, 0xfdf6e3, 0x586e75, 0xfdf6e3, 0xeee8d5,
                 A{0x073642, 0xdc322f, 0x859900, 0xb58900, 0x268bd2, 0xd33682, 0x2aa198, 0xeee8d5,
                   0x93a1a1, 0xcb4b16, 0x586e75, 0x657b83, 0x839496, 0x6c71c4, 0x93a1a1, 0xfdf6e3},
                 0x268bd2));
  out.push_back(
      make_theme("one-dark", false, 0xabb2bf, 0x282c34, 0x528bff, 0x282c34, 0x3e4451,
                 A{0x282c34, 0xe06c75, 0x98c379, 0xe5c07b, 0x61afef, 0xc678dd, 0x56b6c2, 0xabb2bf,
                   0x5c6370, 0xe06c75, 0x98c379, 0xe5c07b, 0x61afef, 0xc678dd, 0x56b6c2, 0xffffff},
                 0x61afef));
  out.push_back(
      make_theme("one-light", true, 0x383a42, 0xfafafa, 0x526fff, 0xfafafa, 0xd0d0d0,
                 A{0x383a42, 0xe45649, 0x50a14f, 0xc18401, 0x4078f2, 0xa626a4, 0x0184bc, 0xa0a1a7,
                   0x696c77, 0xe45649, 0x50a14f, 0xc18401, 0x4078f2, 0xa626a4, 0x0184bc, 0xfafafa},
                 0x4078f2));
  out.push_back(
      make_theme("everforest-dark", false, 0xd3c6aa, 0x2d353b, 0xe69875, 0x2d353b, 0x475258,
                 A{0x3d484d, 0xe67e80, 0xa7c080, 0xdbbc7f, 0x7fbbb3, 0xd699b6, 0x83c092, 0xd3c6aa,
                   0x7a8478, 0xe67e80, 0xa7c080, 0xdbbc7f, 0x7fbbb3, 0xd699b6, 0x83c092, 0xe8e4d0},
                 0x7fbbb3));
  out.push_back(
      make_theme("everforest-light", true, 0x5c6a72, 0xfdf6e3, 0xf57d26, 0xfdf6e3, 0xe6e2cc,
                 A{0x5c6a72, 0xf85552, 0x8da101, 0xdfa000, 0x3a94c5, 0xdf69ba, 0x35a77c, 0x5c6a72,
                   0xa6b0a0, 0xf85552, 0x8da101, 0xdfa000, 0x3a94c5, 0xdf69ba, 0x35a77c, 0xfdf6e3},
                 0x3a94c5));
  // Accessibility (T6.4): maximum-contrast dark theme. Foreground/background
  // is 21:1 and every chromatic ANSI color clears WCAG AA large text (>= 3:1)
  // on pure black, with a high-contrast yellow selection.
  out.push_back(
      make_theme("prism-high-contrast", false, 0xffffff, 0x000000, 0xffffff, 0x000000, 0xffff00,
                 A{0x404040, 0xff5555, 0x55ff55, 0xffff55, 0x5599ff, 0xff55ff, 0x55ffff, 0xdddddd,
                   0x808080, 0xff8080, 0x80ff80, 0xffff80, 0x80b3ff, 0xff80ff, 0x80ffff, 0xffffff},
                 0xffff00));
  return out;
}

std::optional<Theme> Theme::bundled_by_name(std::string_view name) {
  for (auto& theme : bundled()) {
    if (theme.name == name) return theme;
  }
  return std::nullopt;
}

}  // namespace prism::theme
