// SPDX-License-Identifier: MIT
// Prism shell integration — launcher injection, runtime files and live theme
// updates (PLAN.md §2, T4.1). Pure C++20, no Qt.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "prism/pty/process.hpp"
#include "prism/theme/theme.hpp"

namespace prism::shellint {

enum class ShellKind : std::uint8_t { Bash = 0, Zsh = 1, Fish = 2, Other = 3 };

/// Map a shell executable path/name to an integration backend.
ShellKind detect_shell(std::string_view shell_path);

struct LaunchOptions {
  bool enabled = true;
  /// Preserve environment variables the user already pinned (theme scripts
  /// also enforce this per-session).
  bool respect_user_env = true;
  std::uint64_t theme_serial = 0;
  /// Unique key for the runtime directory (sanitized; collisions overwrite).
  std::string session_key = "session";
  /// Override the base runtime directory (defaults to default_runtime_base()).
  std::string runtime_base;
};

struct PreparedLaunch {
  /// Profile to hand to pty::Process::spawn (wrapped args/env).
  pty::Profile profile;
  ShellKind shell_kind = ShellKind::Other;
  bool integrated = false;
  std::string runtime_dir;
  std::string script_dir;
  std::string theme_file;
};

/// Prepare the per-session runtime directory, wrapper rc files, embedded
/// integration scripts and live theme file, and inject them into `profile`.
///
/// Never throws; if files cannot be written the original profile is returned
/// unmodified (integration disabled). For unsupported shells no scripts are
/// injected; with a theme, static theme environment variables are added
/// instead (palette theming still works).
PreparedLaunch prepare_launch(const pty::Profile& profile, const theme::Theme* theme,
                              const LaunchOptions& options);

/// Atomically rewrite the live theme file of a prepared session (bumps mtime
/// and removes the stamp file so the shell re-sources on its next prompt).
bool update_theme(const std::string& runtime_dir, ShellKind kind, const theme::Theme& theme,
                  std::uint64_t serial, bool respect_user_env);

/// Remove a session runtime directory.
void cleanup(const std::string& runtime_dir);

/// Default runtime base: $XDG_RUNTIME_DIR/prism, or /tmp/prism-<uid>.
std::string default_runtime_base();

/// Embedded integration script text for `kind` (empty for Other).
std::string_view script_source(ShellKind kind);

}  // namespace prism::shellint
