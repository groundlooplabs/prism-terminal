// SPDX-License-Identifier: MIT
// Prism theme — theme model, bundled themes, exporters and importers
// (PLAN.md §3, M5/T5.2-T5.3). Pure C++20, no Qt.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "prism/vtcore/color.hpp"

namespace prism::theme {

enum class Shell : std::uint8_t { Bash = 0, Zsh = 1, Fish = 2, Sh = 3, Other = 4 };

/// Complete theme: terminal palette, UI tokens, and optional `[shell]`
/// environment overrides.
struct Theme {
  std::string name = "default";
  bool light = false;

  /// ANSI palette 0..15 (bright colors 8..15).
  std::array<vtcore::Rgb, 16> palette{};

  // Terminal colors.
  vtcore::Rgb fg{};
  vtcore::Rgb bg{};
  vtcore::Rgb cursor{};
  vtcore::Rgb selection_fg{};
  vtcore::Rgb selection_bg{};

  // UI tokens.
  vtcore::Rgb ui_bg{};
  vtcore::Rgb ui_fg{};
  vtcore::Rgb ui_muted{};
  vtcore::Rgb ui_border{};
  vtcore::Rgb ui_accent{};
  vtcore::Rgb ui_error{};
  vtcore::Rgb ui_warning{};
  vtcore::Rgb ui_success{};

  /// Optional `[shell]` overrides from the theme TOML (env var name -> value).
  std::map<std::string, std::string> shell_overrides;

  /// Built-in dark theme ("Prism Dark").
  static Theme default_dark();
  /// Built-in light theme ("Prism Light").
  static Theme prism_light();
  /// The 16 bundled themes (prism-dark first, prism-high-contrast last).
  static std::vector<Theme> bundled();
  /// Look up a bundled theme by name.
  static std::optional<Theme> bundled_by_name(std::string_view name);

  /// Parse a theme TOML (`name`, `light`, colors, `[palette]`, `[ui]`,
  /// `[shell]`). Missing fields fall back to Prism Dark; invalid values fail.
  static std::optional<Theme> from_toml(std::string_view toml, std::string* error = nullptr);
  /// Serialize to canonical TOML understood by from_toml().
  std::string to_toml() const;

  /// OSC 4 (palette 0..15) + OSC 10/11/12 sequences (ST-terminated) that
  /// apply the terminal colors to a running terminal.
  std::string export_osc() const;

  /// Environment variables (LS_COLORS, EZA_COLORS, BAT_THEME,
  /// FZF_DEFAULT_OPTS, GCC_COLORS, then `[shell]` overrides).
  std::vector<std::pair<std::string, std::string>> export_env() const;

  /// Shell snippet defining shell-side colors and variables plus
  /// `PRISM_THEME_SERIAL=<serial>`. With `respect_user_env`, values pinned by
  /// the user (before or after the theme was applied) are preserved while
  /// theme updates propagate when we still own the variable.
  std::string export_shell(Shell shell, std::uint64_t serial = 0,
                           bool respect_user_env = true) const;
};

/// Theme importers (T5.3).
namespace import {
std::optional<Theme> alacritty(std::string_view toml, std::string* error = nullptr);
std::optional<Theme> kitty(std::string_view conf, std::string* error = nullptr);
std::optional<Theme> itermcolors(std::string_view xml, std::string* error = nullptr);
std::optional<Theme> base16_yaml(std::string_view yaml, std::string* error = nullptr);
/// Omarchy theme colors.toml (T7.1): maps background/foreground, ANSI and
/// bright colors, selection, accent and muted tokens; name defaults to
/// "omarchy".
std::optional<Theme> omarchy(std::string_view colors_toml, std::string* error = nullptr);
}  // namespace import

/// Resolve a theme by name: custom theme files in
/// $XDG_CONFIG_HOME/prism/themes/<name>.toml (~/.config/prism/themes) take
/// precedence over bundled themes of the same name.
std::optional<Theme> find_theme(std::string_view name);
/// Load all valid custom themes from the user's themes directory.
std::vector<Theme> custom_themes();
/// Directory containing custom theme TOML files.
std::string custom_themes_dir();

/// WCAG helpers and theme validation (T5.3).
double relative_luminance(vtcore::Rgb color);
double contrast_ratio(vtcore::Rgb a, vtcore::Rgb b);

struct ContrastIssue {
  std::string field;   ///< e.g. "foreground/background", "palette[1]/background"
  double ratio = 0.0;
  double minimum = 0.0;
};

/// WCAG warnings: foreground/background must reach 4.5:1 (AA normal text);
/// ANSI colors 1..6 and bright 9..14 on the background must reach 3:1.
std::vector<ContrastIssue> contrast_issues(const Theme& theme);

/// Nudge `ui_muted`/`ui_border` toward `fg` until they meet minimum contrast
/// against `bg` (muted text 4.2:1, borders 2:1). Imported themes are the
/// motivating case: Omarchy's `muted`/`lighter_background` tokens are
/// background shades (~1.2–2:1), which made settings text washed out and
/// field borders indistinguishable from the panel surface. Already-legible
/// values are left untouched; nudging stops at `fg`.
void ensure_ui_contrast(Theme& theme);

/// "#rrggbb" lowercase (also used by config/settings).
std::string color_hex(vtcore::Rgb color);
/// Parse "#rgb", "#rrggbb", "#rrrrggggbbbb" or "rgb:r/g/b".
std::optional<vtcore::Rgb> parse_color(std::string_view text);

}  // namespace prism::theme
