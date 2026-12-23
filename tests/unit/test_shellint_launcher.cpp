// SPDX-License-Identifier: MIT
// Shell integration launcher tests (T4.1): injection, wrappers, runtime files,
// theme updates and cleanup.
#include <catch2/catch.hpp>

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "prism/shellint/launcher.hpp"

using namespace prism::shellint;
namespace pty = prism::pty;
namespace fs = std::filesystem;

namespace {

std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

struct TempDir {
  fs::path path;
  TempDir() {
    std::string tmpl = (fs::temp_directory_path() / "prism-shellint-XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char* made = ::mkdtemp(buf.data());
    REQUIRE(made != nullptr);
    path = made;
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::string env_of(const pty::Profile& p, const std::string& key) {
  for (const auto& [k, v] : p.env) {
    if (k == key) return v;
  }
  return {};
}

bool has_env(const pty::Profile& p, const std::string& key) {
  for (const auto& [k, v] : p.env) {
    (void)v;
    if (k == key) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("ShellKind detection", "[shellint]") {
  REQUIRE(detect_shell("/bin/bash") == ShellKind::Bash);
  REQUIRE(detect_shell("/usr/bin/bash") == ShellKind::Bash);
  REQUIRE(detect_shell("bash") == ShellKind::Bash);
  REQUIRE(detect_shell("/bin/zsh") == ShellKind::Zsh);
  REQUIRE(detect_shell("/usr/bin/fish") == ShellKind::Fish);
  REQUIRE(detect_shell("/bin/sh") == ShellKind::Other);
  REQUIRE(detect_shell("/bin/dash") == ShellKind::Other);
  REQUIRE(detect_shell("") == ShellKind::Other);
  REQUIRE_FALSE(script_source(ShellKind::Bash).empty());
  REQUIRE_FALSE(script_source(ShellKind::Zsh).empty());
  REQUIRE_FALSE(script_source(ShellKind::Fish).empty());
  REQUIRE(script_source(ShellKind::Other).empty());
  REQUIRE(script_source(ShellKind::Bash).find("PRISM_SESSION") != std::string_view::npos);
  REQUIRE(script_source(ShellKind::Zsh).find("133;A") != std::string_view::npos);
  REQUIRE(script_source(ShellKind::Fish).find("fish_prompt") != std::string_view::npos);
}

TEST_CASE("Launcher: bash injection writes wrappers and theme", "[shellint][bash]") {
  TempDir tmp;
  const auto theme = prism::theme::Theme::default_dark();
  pty::Profile p;
  p.shell = "/bin/bash";
  LaunchOptions opt;
  opt.runtime_base = tmp.path.string();
  opt.session_key = "test/bash";  // sanitized to test_bash
  opt.theme_serial = 7;
  const auto launch = prepare_launch(p, &theme, opt);
  REQUIRE(launch.integrated);
  REQUIRE(launch.shell_kind == ShellKind::Bash);
  REQUIRE(fs::exists(launch.runtime_dir));
  REQUIRE(fs::path(launch.runtime_dir).filename() == "test_bash");
  REQUIRE(fs::exists(fs::path(launch.script_dir) / "prism.bash"));
  REQUIRE(fs::exists(fs::path(launch.script_dir) / "prism-bashrc"));
  REQUIRE(fs::exists(launch.theme_file));
  REQUIRE(fs::path(launch.theme_file).filename() == "theme.sh");
  REQUIRE(read_file(launch.theme_file).find("LS_COLORS") != std::string::npos);
  REQUIRE(read_file(launch.theme_file).find("PRISM_THEME_SERIAL=7") != std::string::npos);
  // User's ~/.bashrc is only referenced, never modified.
  const std::string rc = read_file(fs::path(launch.script_dir) / "prism-bashrc");
  REQUIRE(rc.find(". \"$HOME/.bashrc\"") != std::string::npos);
  REQUIRE(rc.find("$PRISM_SHELL_INTEGRATION_DIR/prism.bash") != std::string::npos);

  REQUIRE(launch.profile.args.size() == 2);
  REQUIRE(launch.profile.args[0] == "--rcfile");
  REQUIRE(launch.profile.args[1] == (fs::path(launch.script_dir) / "prism-bashrc").string());
  REQUIRE(env_of(launch.profile, "PRISM_SESSION") == "1");
  REQUIRE(env_of(launch.profile, "PRISM_SHELL_INTEGRATION_DIR") == launch.script_dir);
  REQUIRE(env_of(launch.profile, "PRISM_THEME_FILE") == launch.theme_file);
  REQUIRE(env_of(launch.profile, "PRISM_THEME_SERIAL") == "7");
  REQUIRE(env_of(launch.profile, "PRISM_THEME_STAMP") ==
          (fs::path(launch.runtime_dir) / "theme.stamp").string());

  cleanup(launch.runtime_dir);
  REQUIRE_FALSE(fs::exists(launch.runtime_dir));
}

TEST_CASE("Launcher: bash existing args and custom rcfile", "[shellint][bash]") {
  TempDir tmp;
  pty::Profile p;
  p.shell = "/bin/bash";
  p.args = {"-c", "echo hi"};
  LaunchOptions opt;
  opt.runtime_base = tmp.path.string();
  const auto launch = prepare_launch(p, nullptr, opt);
  REQUIRE(launch.integrated);
  REQUIRE(launch.profile.args.size() == 4);
  REQUIRE(launch.profile.args[0] == "--rcfile");
  REQUIRE(launch.profile.args[2] == "-c");
  REQUIRE(launch.profile.args[3] == "echo hi");
  REQUIRE_FALSE(fs::exists(launch.theme_file));
  REQUIRE_FALSE(has_env(launch.profile, "PRISM_THEME_FILE"));
  cleanup(launch.runtime_dir);

  pty::Profile p2;
  p2.shell = "/bin/bash";
  p2.args = {"--rcfile", "/my/rc"};
  const auto launch2 = prepare_launch(p2, nullptr, opt);
  REQUIRE(launch2.profile.args == std::vector<std::string>{"--rcfile", "/my/rc"});
  cleanup(launch2.runtime_dir);
}

TEST_CASE("Launcher: zsh ZDOTDIR wrappers preserve the user's ZDOTDIR", "[shellint][zsh]") {
  TempDir tmp;
  pty::Profile p;
  p.shell = "/bin/zsh";
  p.env = {{"HOME", "/home/tester"}, {"ZDOTDIR", "/home/tester/.config/zsh"}};
  LaunchOptions opt;
  opt.runtime_base = tmp.path.string();
  const auto theme = prism::theme::Theme::prism_light();
  const auto launch = prepare_launch(p, &theme, opt);
  REQUIRE(launch.integrated);
  REQUIRE(launch.shell_kind == ShellKind::Zsh);
  const fs::path zdot = fs::path(launch.script_dir) / "zsh";
  REQUIRE(env_of(launch.profile, "ZDOTDIR") == zdot.string());
  REQUIRE(env_of(launch.profile, "PRISM_USER_ZDOTDIR") == "/home/tester/.config/zsh");
  for (const char* f : {".zshenv", ".zprofile", ".zshrc", ".zlogin", ".zlogout"}) {
    REQUIRE(fs::exists(zdot / f));
    REQUIRE(read_file(zdot / f).find("${PRISM_USER_ZDOTDIR:-$HOME}") != std::string::npos);
  }
  const std::string rc = read_file(zdot / ".zshrc");
  REQUIRE(rc.find("PRISM_USER_ZDOTDIR:-$HOME}/.zshrc") != std::string::npos);
  REQUIRE(rc.find("$PRISM_SHELL_INTEGRATION_DIR/prism.zsh") != std::string::npos);
  // zsh theme file includes zsh-specific styles.
  const std::string theme_text = read_file(launch.theme_file);
  REQUIRE(theme_text.find("ZSH_HIGHLIGHT_STYLES") != std::string::npos);
  REQUIRE(theme_text.find("PRISM_THEME_SERIAL=0") != std::string::npos);
  // No --rcfile args for zsh.
  REQUIRE(launch.profile.args.empty());
  cleanup(launch.runtime_dir);

  // Without ZDOTDIR, PRISM_USER_ZDOTDIR falls back to HOME.
  pty::Profile p2;
  p2.shell = "/usr/bin/zsh";
  p2.env = {{"HOME", "/home/other"}};
  const auto launch2 = prepare_launch(p2, nullptr, opt);
  REQUIRE(env_of(launch2.profile, "PRISM_USER_ZDOTDIR") == "/home/other");
  REQUIRE(env_of(launch2.profile, "ZDOTDIR") == (fs::path(launch2.script_dir) / "zsh").string());
  cleanup(launch2.runtime_dir);
}

TEST_CASE("Launcher: fish vendor_conf injection", "[shellint][fish]") {
  TempDir tmp;
  pty::Profile p;
  p.shell = "/usr/bin/fish";
  p.env = {{"XDG_DATA_DIRS", "/custom/share"}};
  LaunchOptions opt;
  opt.runtime_base = tmp.path.string();
  const auto launch = prepare_launch(p, nullptr, opt);
  REQUIRE(launch.integrated);
  REQUIRE(launch.shell_kind == ShellKind::Fish);
  const fs::path vendor =
      fs::path(launch.runtime_dir) / "fish-data" / "fish" / "vendor_conf.d" / "prism.fish";
  REQUIRE(fs::exists(vendor));
  REQUIRE(read_file(vendor).find("fish_prompt") != std::string::npos);
  REQUIRE(env_of(launch.profile, "XDG_DATA_DIRS") ==
          (fs::path(launch.runtime_dir) / "fish-data").string() + ":/custom/share");
  REQUIRE(launch.profile.args.empty());
  cleanup(launch.runtime_dir);
}

TEST_CASE("Launcher: disabled integration and unsupported shells", "[shellint]") {
  TempDir tmp;
  const auto theme = prism::theme::Theme::default_dark();
  LaunchOptions opt;
  opt.runtime_base = tmp.path.string();

  // Kill switch in profile env leaves the profile untouched.
  pty::Profile p;
  p.shell = "/bin/bash";
  p.env = {{"PRISM_SHELL_INTEGRATION", "0"}};
  const auto off = prepare_launch(p, &theme, opt);
  REQUIRE_FALSE(off.integrated);
  REQUIRE(off.runtime_dir.empty());
  REQUIRE(off.profile.args.empty());
  REQUIRE(env_of(off.profile, "PRISM_THEME_FILE").empty());

  // options.enabled = false.
  opt.enabled = false;
  pty::Profile p2;
  p2.shell = "/bin/zsh";
  const auto off2 = prepare_launch(p2, &theme, opt);
  REQUIRE_FALSE(off2.integrated);
  REQUIRE(env_of(off2.profile, "ZDOTDIR").empty());
  opt.enabled = true;

  // Unsupported shell: no scripts injected; theme env applied statically.
  pty::Profile sh;
  sh.shell = "/bin/sh";
  const auto other = prepare_launch(sh, &theme, opt);
  REQUIRE_FALSE(other.integrated);
  REQUIRE(other.shell_kind == ShellKind::Other);
  REQUIRE(other.runtime_dir.empty());
  REQUIRE(env_of(other.profile, "LS_COLORS").find("di=01;38;2;95;135;216") != std::string::npos);
  REQUIRE(env_of(other.profile, "BAT_THEME") == "prism-dark");
  REQUIRE_FALSE(has_env(other.profile, "PRISM_THEME_FILE"));

  // Existing/pinned env values are preserved with respect_user_env.
  pty::Profile pinned;
  pinned.shell = "/bin/sh";
  pinned.env = {{"LS_COLORS", "mine"}, {"BAT_THEME", "mybat"}};
  const auto kept = prepare_launch(pinned, &theme, opt);
  REQUIRE(env_of(kept.profile, "LS_COLORS") == "mine");
  REQUIRE(env_of(kept.profile, "BAT_THEME") == "mybat");
  // Other vars still applied.
  REQUIRE(env_of(kept.profile, "FZF_DEFAULT_OPTS").find("--color=") == 0);

  // respect_user_env = false overrides profile pins.
  opt.respect_user_env = false;
  const auto overridden = prepare_launch(pinned, &theme, opt);
  REQUIRE(env_of(overridden.profile, "LS_COLORS").find("di=01;") != std::string::npos);
  REQUIRE(env_of(overridden.profile, "BAT_THEME") == "prism-dark");
}

TEST_CASE("Launcher: live theme update rewrites theme file and removes stamp", "[shellint]") {
  TempDir tmp;
  auto theme = prism::theme::Theme::default_dark();
  pty::Profile p;
  p.shell = "/bin/bash";
  LaunchOptions opt;
  opt.runtime_base = tmp.path.string();
  opt.theme_serial = 1;
  const auto launch = prepare_launch(p, &theme, opt);
  REQUIRE(launch.integrated);
  const std::string before = read_file(launch.theme_file);
  REQUIRE(before.find("PRISM_THEME_SERIAL=1") != std::string::npos);
  REQUIRE(before.find("38;2;224;91;91") != std::string::npos);  // palette 1 red in LS_COLORS

  // Fake the shell having sourced the theme.
  const fs::path stamp = fs::path(launch.runtime_dir) / "theme.stamp";
  {
    std::ofstream(stamp) << "x";
  }
  REQUIRE(fs::exists(stamp));

  theme.palette[1] = {0x11, 0x22, 0x33};
  REQUIRE(update_theme(launch.runtime_dir, launch.shell_kind, theme, 2, true));
  const std::string after = read_file(launch.theme_file);
  REQUIRE(after.find("PRISM_THEME_SERIAL=2") != std::string::npos);
  REQUIRE(after.find("38;2;17;34;51") != std::string::npos);
  REQUIRE_FALSE(fs::exists(stamp));  // forces re-source on next prompt

  REQUIRE(update_theme(launch.runtime_dir, ShellKind::Zsh, theme, 3, false));
  const fs::path zsh_theme = fs::path(launch.runtime_dir) / "theme.sh";
  REQUIRE(read_file(zsh_theme).find("ZSH_HIGHLIGHT_STYLES") != std::string::npos);
  REQUIRE_FALSE(update_theme(launch.runtime_dir, ShellKind::Other, theme, 3, true));

  cleanup(launch.runtime_dir);
  REQUIRE_FALSE(update_theme(launch.runtime_dir, ShellKind::Bash, theme, 4, true));
}
