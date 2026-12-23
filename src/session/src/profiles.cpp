// SPDX-License-Identifier: MIT
#include "prism/session/profiles.hpp"

#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <string>

namespace prism::session {

namespace {

std::string resolve_shell(const std::string& configured, std::string* error) {
  if (configured.empty()) return pty::default_shell();
  if (configured.find('/') != std::string::npos) {
    if (::access(configured.c_str(), X_OK) != 0) {
      if (error != nullptr) *error = "shell is not executable: " + configured;
      return {};
    }
    return configured;
  }
  // Bare name: look for a matching shell in /etc/shells.
  for (const auto& shell : pty::available_shells()) {
    const auto slash = shell.find_last_of('/');
    const std::string base = slash == std::string::npos ? shell : shell.substr(slash + 1);
    if (base == configured) return shell;
  }
  if (error != nullptr) *error = "shell not found in /etc/shells: " + configured;
  return {};
}

}  // namespace

std::vector<std::string> profile_names(const config::Config& config) {
  std::vector<std::string> out;
  out.reserve(config.profiles.size());
  for (const auto& p : config.profiles) out.push_back(p.name);
  return out;
}

std::optional<ResolvedProfile> resolve_profile(const config::Config& config,
                                               const std::string& name, std::string* error) {
  const std::string wanted = name.empty() ? config.shell.default_profile : name;
  const config::ProfileConfig* found = nullptr;
  for (const auto& p : config.profiles) {
    if (p.name == wanted) {
      found = &p;
      break;
    }
  }
  if (found == nullptr) {
    if (error != nullptr) *error = "unknown profile: " + wanted;
    return std::nullopt;
  }

  ResolvedProfile out;
  out.name = found->name;
  std::string shell_error;
  out.pty.shell = resolve_shell(found->shell, &shell_error);
  if (out.pty.shell.empty()) {
    if (error != nullptr) *error = shell_error;
    return std::nullopt;
  }
  out.pty.args = found->args;
  out.pty.env = found->env;
  out.pty.cwd = found->cwd;
  out.pty.login_shell = found->login_shell;
  out.pty.term = "xterm-256color";
  if (!out.pty.cwd.empty()) {
    std::error_code ec;
    if (!std::filesystem::is_directory(out.pty.cwd, ec)) {
      if (error != nullptr) *error = "profile cwd does not exist: " + out.pty.cwd;
      return std::nullopt;
    }
  }

  out.theme = found->theme.empty() ? config.appearance.theme : found->theme;
  out.font_family =
      found->font_family.empty() ? config.appearance.font_family : found->font_family;
  out.font_size = found->font_size > 0.0 ? found->font_size : config.appearance.font_size;
  out.line_height = config.appearance.line_height;
  out.ligatures = config.appearance.ligatures;
  if (error != nullptr) error->clear();
  return out;
}

}  // namespace prism::session
