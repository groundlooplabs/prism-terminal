// SPDX-License-Identifier: MIT
#include "prism/shellint/launcher.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "embedded_scripts.hpp"

namespace prism::shellint {

namespace fs = std::filesystem;

namespace {

std::optional<std::string> env_value(const pty::Profile& profile, const std::string& name) {
  for (auto it = profile.env.rbegin(); it != profile.env.rend(); ++it) {
    if (it->first == name) return it->second;
  }
  if (const char* v = std::getenv(name.c_str()); v != nullptr) return std::string(v);
  return std::nullopt;
}

bool env_in_profile(const pty::Profile& profile, const std::string& name) {
  return std::any_of(profile.env.begin(), profile.env.end(),
                     [&](const auto& kv) { return kv.first == name; });
}

void set_env(pty::Profile& profile, const std::string& name, const std::string& value) {
  for (auto& kv : profile.env) {
    if (kv.first == name) {
      kv.second = value;
      return;
    }
  }
  profile.env.emplace_back(name, value);
}

std::string sanitize_key(std::string_view key) {
  std::string out;
  out.reserve(key.size());
  for (char c : key) {
    if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_' || c == '.') {
      out.push_back(c);
    } else {
      out.push_back('_');
    }
  }
  if (out.empty()) out = "session";
  return out;
}

bool write_file(const fs::path& path, std::string_view content) {
  std::error_code ec;
  if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  return out.good();
}

bool write_file_atomic(const fs::path& path, std::string_view content) {
  std::error_code ec;
  if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
  fs::path tmp = path;
  tmp += ".tmp";
  if (!write_file(tmp, content)) return false;
  fs::rename(tmp, path, ec);
  if (ec) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

theme::Shell export_shell_kind(ShellKind kind) {
  switch (kind) {
    case ShellKind::Zsh: return theme::Shell::Zsh;
    case ShellKind::Fish: return theme::Shell::Fish;
    case ShellKind::Bash: return theme::Shell::Bash;
    default: return theme::Shell::Sh;
  }
}

std::string theme_file_name(ShellKind kind) {
  return kind == ShellKind::Fish ? "theme.fish" : "theme.sh";
}

void apply_static_theme_env(pty::Profile& profile, const theme::Theme& theme,
                            bool respect_user_env) {
  for (const auto& [key, value] : theme.export_env()) {
    if (respect_user_env && (env_in_profile(profile, key) || std::getenv(key.c_str()) != nullptr)) {
      continue;
    }
    set_env(profile, key, value);
  }
}

}  // namespace

ShellKind detect_shell(std::string_view shell_path) {
  const auto slash = shell_path.find_last_of('/');
  const std::string_view base =
      slash == std::string_view::npos ? shell_path : shell_path.substr(slash + 1);
  if (base == "bash") return ShellKind::Bash;
  if (base == "zsh") return ShellKind::Zsh;
  if (base == "fish") return ShellKind::Fish;
  return ShellKind::Other;
}

std::string_view script_source(ShellKind kind) {
  switch (kind) {
    case ShellKind::Bash: return embedded::kPrism_bash;
    case ShellKind::Zsh: return embedded::kPrism_zsh;
    case ShellKind::Fish: return embedded::kPrism_fish;
    default: return {};
  }
}

std::string default_runtime_base() {
  const char* xdg = std::getenv("XDG_RUNTIME_DIR");
  if (xdg != nullptr && xdg[0] != '\0') return std::string(xdg) + "/prism";
  return "/tmp/prism-" + std::to_string(static_cast<long long>(::getuid()));
}

PreparedLaunch prepare_launch(const pty::Profile& profile, const theme::Theme* theme,
                              const LaunchOptions& options) {
  PreparedLaunch out;
  const std::string shell = profile.shell.empty() ? pty::default_shell() : profile.shell;
  out.shell_kind = detect_shell(shell);
  out.profile = profile;
  if (out.profile.shell.empty()) out.profile.shell = shell;

  const auto integration_env = env_value(profile, "PRISM_SHELL_INTEGRATION");
  const bool disabled = !options.enabled || (integration_env && *integration_env == "0");
  if (disabled) return out;

  if (out.shell_kind == ShellKind::Other) {
    if (theme != nullptr) apply_static_theme_env(out.profile, *theme, options.respect_user_env);
    return out;
  }

  const std::string base =
      options.runtime_base.empty() ? default_runtime_base() : options.runtime_base;
  const fs::path runtime_dir = fs::path(base) / sanitize_key(options.session_key);
  std::error_code ec;
  // The base may live in world-writable /tmp (no XDG_RUNTIME_DIR): create it
  // private and refuse one that belongs to somebody else.
  fs::create_directories(base, ec);
  if (ec) return out;
  {
    struct stat st {};
    if (::lstat(base.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) {
      return out;
    }
    fs::permissions(base, fs::perms::owner_all, fs::perm_options::replace, ec);
  }
  fs::remove_all(runtime_dir, ec);
  fs::create_directories(runtime_dir, ec);
  if (ec) return out;
  fs::permissions(runtime_dir,
                  fs::perms::owner_all, fs::perm_options::replace, ec);

  const fs::path script_dir = runtime_dir / "scripts";
  const fs::path theme_path = runtime_dir / theme_file_name(out.shell_kind);
  bool ok = true;
  ok = ok && write_file(script_dir / "prism.bash", embedded::kPrism_bash);
  ok = ok && write_file(script_dir / "prism.zsh", embedded::kPrism_zsh);
  ok = ok && write_file(script_dir / "prism.fish", embedded::kPrism_fish);
  if (theme != nullptr) {
    const std::string snippet =
        theme->export_shell(export_shell_kind(out.shell_kind), options.theme_serial,
                            options.respect_user_env);
    ok = ok && write_file_atomic(theme_path, snippet);
  }

  if (ok) {
    if (out.shell_kind == ShellKind::Bash) {
      const std::string rc_path = (script_dir / "prism-bashrc").string();
      const std::string bashrc =
          "# Prism bash wrapper rcfile (generated; user dotfiles are untouched).\n"
          "if [ -n \"${PRISM_SESSION:-}\" ] && [ \"${PRISM_SHELL_INTEGRATION:-1}\" != \"0\" ]; then\n"
          "  if [ -f \"$HOME/.bashrc\" ]; then . \"$HOME/.bashrc\"; fi\n"
          "  if [ -r \"${PRISM_SHELL_INTEGRATION_DIR:-}/prism.bash\" ]; then\n"
          "    . \"$PRISM_SHELL_INTEGRATION_DIR/prism.bash\"\n"
          "  fi\n"
          "else\n"
          "  if [ -f \"$HOME/.bashrc\" ]; then . \"$HOME/.bashrc\"; fi\n"
          "fi\n";
      ok = ok && write_file(script_dir / "prism-bashrc", bashrc);
      const bool has_rcfile = std::any_of(
          out.profile.args.begin(), out.profile.args.end(), [](const std::string& a) {
            return a == "--rcfile" || a.rfind("--rcfile=", 0) == 0;
          });
      if (ok && !has_rcfile) {
        out.profile.args.insert(out.profile.args.begin(), {"--rcfile", rc_path});
      }
    } else if (out.shell_kind == ShellKind::Zsh) {
      const fs::path zdotdir = script_dir / "zsh";
      const std::string user_source = "\"${PRISM_USER_ZDOTDIR:-$HOME}/";
      auto source_user = [&](const char* file) {
        return std::string("if [ -r ") + user_source + file + "\" ]; then source " + user_source +
               file + "\"; fi\n";
      };
      std::string zshrc = source_user(".zshrc");
      zshrc +=
          "if [ -n \"${PRISM_SESSION:-}\" ] && [ \"${PRISM_SHELL_INTEGRATION:-1}\" != \"0\" ] && "
          "[ -r \"${PRISM_SHELL_INTEGRATION_DIR:-}/prism.zsh\" ]; then\n"
          "  source \"$PRISM_SHELL_INTEGRATION_DIR/prism.zsh\"\n"
          "fi\n";
      ok = ok && write_file(zdotdir / ".zshenv", source_user(".zshenv"));
      ok = ok && write_file(zdotdir / ".zprofile", source_user(".zprofile"));
      ok = ok && write_file(zdotdir / ".zshrc", zshrc);
      ok = ok && write_file(zdotdir / ".zlogin", source_user(".zlogin"));
      ok = ok && write_file(zdotdir / ".zlogout", source_user(".zlogout"));
      const std::string user_zdotdir =
          env_value(profile, "ZDOTDIR").value_or(env_value(profile, "HOME").value_or(""));
      set_env(out.profile, "PRISM_USER_ZDOTDIR", user_zdotdir);
      set_env(out.profile, "ZDOTDIR", zdotdir.string());
    } else if (out.shell_kind == ShellKind::Fish) {
      // Fish looks for <XDG_DATA_DIRS entry>/fish/vendor_conf.d/*.fish.
      const fs::path vendor = runtime_dir / "fish-data" / "fish" / "vendor_conf.d";
      ok = ok && write_file(vendor / "prism.fish", embedded::kPrism_fish);
      const std::string current = env_value(out.profile, "XDG_DATA_DIRS")
                                      .value_or("/usr/local/share:/usr/share");
      const std::string data_dir = (runtime_dir / "fish-data").string();
      set_env(out.profile, "XDG_DATA_DIRS", data_dir + ":" + current);
    }
  }

  if (!ok) {
    fs::remove_all(runtime_dir, ec);
    return out;
  }

  set_env(out.profile, "PRISM_SESSION", "1");
  set_env(out.profile, "PRISM_SHELL_INTEGRATION_DIR", script_dir.string());
  set_env(out.profile, "PRISM_THEME_STAMP", (runtime_dir / "theme.stamp").string());
  if (theme != nullptr) {
    set_env(out.profile, "PRISM_THEME_FILE", theme_path.string());
    set_env(out.profile, "PRISM_THEME_SERIAL", std::to_string(options.theme_serial));
  }
  out.integrated = true;
  out.runtime_dir = runtime_dir.string();
  out.script_dir = script_dir.string();
  if (theme != nullptr) out.theme_file = theme_path.string();
  return out;
}

bool update_theme(const std::string& runtime_dir, ShellKind kind, const theme::Theme& theme,
                  std::uint64_t serial, bool respect_user_env) {
  if (runtime_dir.empty() || kind == ShellKind::Other) return false;
  const fs::path dir(runtime_dir);
  std::error_code dir_ec;
  if (!fs::is_directory(dir, dir_ec)) return false;
  const fs::path file = dir / theme_file_name(kind);
  const std::string snippet = theme.export_shell(export_shell_kind(kind), serial, respect_user_env);
  if (!write_file_atomic(file, snippet)) return false;
  std::error_code ec;
  fs::remove(dir / "theme.stamp", ec);  // force the next prompt to re-source
  return true;
}

void cleanup(const std::string& runtime_dir) {
  if (runtime_dir.empty()) return;
  std::error_code ec;
  fs::remove_all(fs::path(runtime_dir), ec);
}

}  // namespace prism::shellint
