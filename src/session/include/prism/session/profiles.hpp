// SPDX-License-Identifier: MIT
// Prism session — resolve configured shell profiles into launchable
// pty::Profile + appearance overrides (PLAN.md T4.2).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"

namespace prism::session {

/// A profile resolved against the global config (defaults applied).
struct ResolvedProfile {
  std::string name;
  pty::Profile pty;
  /// Appearance overrides (per-profile values or the global config values).
  std::string theme;
  std::string font_family;
  double font_size = 0.0;
  double line_height = 1.0;
  bool ligatures = true;
};

/// Resolve `name` (empty = config.shell.default_profile) from `config`.
/// Resolves bare shell names (e.g. "zsh") to an executable listed in
/// /etc/shells, verifies `cwd` exists when set, and applies appearance
/// fallbacks. Returns nullopt and sets *error when the profile or shell/cwd is
/// invalid.
std::optional<ResolvedProfile> resolve_profile(const config::Config& config,
                                               const std::string& name = {},
                                               std::string* error = nullptr);

/// Names of all configured profiles in config order.
std::vector<std::string> profile_names(const config::Config& config);

}  // namespace prism::session
