// SPDX-License-Identifier: MIT
// Theme model, TOML, exporters, importers, contrast and shell-script
// execution tests (T5.2/T5.3).
#include <catch2/catch.hpp>

#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "prism/theme/theme.hpp"

using namespace prism::theme;
namespace vtcore = prism::vtcore;

namespace {

bool is_live_bash(const std::string& cmd) {
  const int rc = std::system("command -v bash >/dev/null 2>&1");
  (void)cmd;
  return rc == 0;
}

std::string shell_escape(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') out += "'\\''";
    else out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

void write_file(const std::string& path, const std::string& content) {
  std::ofstream out(path, std::ios::binary);
  out << content;
}

std::string env_value(const Theme& t, const std::string& key) {
  for (const auto& [k, v] : t.export_env()) {
    if (k == key) return v;
  }
  return {};
}

void check_golden(const std::string& name, const std::string& actual) {
  const std::string dir = PRISM_THEME_GOLDEN_DIR;
  const std::string path = dir + "/" + name;
  const char* update = std::getenv("PRISM_UPDATE_GOLDEN");
  if (update != nullptr && std::string(update) == "1") {
    write_file(path, actual);
    return;
  }
  const std::string expected = read_file(path);
  if (expected.empty()) FAIL("Missing golden file " << path << " (run with PRISM_UPDATE_GOLDEN=1)");
  if (actual != expected) {
    const std::string out = std::string(PRISM_THEME_GOLDEN_DIR) + "/../actual_" + name;
    write_file(out, actual);
    FAIL("Golden mismatch for " << name << "; actual written to " << out);
  }
}

}  // namespace

TEST_CASE("Theme: bundled themes and default dark", "[theme]") {
  const Theme dark = Theme::default_dark();
  REQUIRE(dark.name == "prism-dark");
  REQUIRE_FALSE(dark.light);
  REQUIRE(color_hex(dark.bg) == "#121216");
  REQUIRE(color_hex(dark.fg) == "#e5e5e5");
  REQUIRE(color_hex(dark.palette[1]) == "#e05b5b");
  REQUIRE(color_hex(dark.ui_accent) == "#7aa2f0");

  const Theme light = Theme::prism_light();
  REQUIRE(light.name == "prism-light");
  REQUIRE(light.light);

  const auto all = Theme::bundled();
  REQUIRE(all.size() == 16);
  std::vector<std::string> names;
  bool has_light = false;
  bool has_dark = false;
  for (const auto& t : all) {
    names.push_back(t.name);
    REQUIRE(!t.name.empty());
    if (t.light) has_light = true;
    else has_dark = true;
    // Foreground on background must meet WCAG AA for normal text.
    const double r = contrast_ratio(t.fg, t.bg);
    INFO("theme " << t.name << " fg/bg contrast=" << r);
    REQUIRE(r >= 4.5);
  }
  std::sort(names.begin(), names.end());
  REQUIRE(std::adjacent_find(names.begin(), names.end()) == names.end());
  REQUIRE(has_light);
  REQUIRE(has_dark);
  REQUIRE(all[0].name == "prism-dark");
  REQUIRE(all[1].name == "prism-light");
  REQUIRE(all.back().name == "prism-high-contrast");

  // High-contrast theme: 21:1 text, no WCAG issues, yellow/black selection.
  const auto hc = Theme::bundled_by_name("prism-high-contrast");
  REQUIRE(hc.has_value());
  REQUIRE(color_hex(hc->bg) == "#000000");
  REQUIRE(color_hex(hc->fg) == "#ffffff");
  REQUIRE(contrast_ratio(hc->fg, hc->bg) == Approx(21.0));
  REQUIRE(contrast_issues(*hc).empty());
  REQUIRE(color_hex(hc->selection_bg) == "#ffff00");
  REQUIRE(color_hex(hc->selection_fg) == "#000000");
  REQUIRE(contrast_ratio(hc->selection_fg, hc->selection_bg) >= 7.0);
  REQUIRE(contrast_ratio(hc->ui_fg, hc->ui_bg) >= 7.0);
}

TEST_CASE("Theme: colors, hex and contrast helpers", "[theme]") {
  REQUIRE(color_hex({0x12, 0x34, 0xab}) == "#1234ab");
  REQUIRE(parse_color("#f00") == vtcore::Rgb{0xff, 0x00, 0x00});
  REQUIRE(parse_color("#123456") == vtcore::Rgb{0x12, 0x34, 0x56});
  REQUIRE(parse_color("  #ABCDEF ") == vtcore::Rgb{0xab, 0xcd, 0xef});
  REQUIRE(parse_color("#ffff00008080") == vtcore::Rgb{0xff, 0x00, 0x80});
  REQUIRE(parse_color("rgb:f/0/8") == vtcore::Rgb{0xff, 0x00, 0x88});
  REQUIRE(parse_color("rgb:1234/5678/9abc") == vtcore::Rgb{0x12, 0x56, 0x9a});
  REQUIRE_FALSE(parse_color("#12").has_value());
  REQUIRE_FALSE(parse_color("rgb:zz/00/00").has_value());
  REQUIRE_FALSE(parse_color("").has_value());
  REQUIRE_FALSE(parse_color("red").has_value());

  REQUIRE(contrast_ratio({0, 0, 0}, {255, 255, 255}) == Approx(21.0).margin(0.01));
  REQUIRE(contrast_ratio({255, 255, 255}, {255, 255, 255}) == Approx(1.0));
  REQUIRE(relative_luminance({255, 255, 255}) == Approx(1.0).margin(0.001));
  REQUIRE(relative_luminance({0, 0, 0}) == Approx(0.0));
}

TEST_CASE("Theme: WCAG contrast warnings", "[theme]") {
  Theme bad = Theme::default_dark();
  bad.fg = vtcore::Rgb{0x77, 0x77, 0x77};
  bad.bg = vtcore::Rgb{0x70, 0x70, 0x70};
  for (auto& c : bad.palette) c = vtcore::Rgb{0x72, 0x72, 0x72};
  const auto issues = contrast_issues(bad);
  REQUIRE(issues.size() >= 2);
  bool has_fg_bg = false;
  bool has_palette = false;
  for (const auto& i : issues) {
    if (i.field == "foreground/background") {
      has_fg_bg = true;
      REQUIRE(i.minimum == Approx(4.5));
      REQUIRE(i.ratio < 4.5);
    }
    if (i.field.find("palette[") == 0) {
      has_palette = true;
      REQUIRE(i.minimum == Approx(3.0));
    }
  }
  REQUIRE(has_fg_bg);
  REQUIRE(has_palette);

  // The default dark theme is clean.
  const auto dark_issues = contrast_issues(Theme::default_dark());
  for (const auto& i : dark_issues) {
    INFO("unexpected issue " << i.field << " ratio=" << i.ratio);
  }
  REQUIRE(dark_issues.empty());
}

TEST_CASE("Theme: ui contrast enforcement lifts washed-out muted/border", "[theme]") {
  // Tokyo-Night-style background shades as muted/border (1.9:1 / 1.2:1).
  Theme t = Theme::default_dark();
  t.fg = vtcore::Rgb{0xa9, 0xb1, 0xd6};
  t.bg = vtcore::Rgb{0x1a, 0x1b, 0x26};
  t.ui_muted = vtcore::Rgb{0x41, 0x48, 0x68};
  t.ui_border = vtcore::Rgb{0x24, 0x28, 0x3b};
  REQUIRE(contrast_ratio(t.ui_muted, t.bg) < 2.5);
  REQUIRE(contrast_ratio(t.ui_border, t.bg) < 1.5);
  ensure_ui_contrast(t);
  REQUIRE(contrast_ratio(t.ui_muted, t.bg) >= 4.2);
  REQUIRE(contrast_ratio(t.ui_border, t.bg) >= 2.0);
  // Idempotent once legible.
  const Theme once = t;
  ensure_ui_contrast(t);
  REQUIRE(color_hex(t.ui_muted) == color_hex(once.ui_muted));
  REQUIRE(color_hex(t.ui_border) == color_hex(once.ui_border));

  // Every bundled theme ships legible muted text and borders.
  for (const auto& b : Theme::bundled()) {
    INFO("theme " << b.name);
    REQUIRE(contrast_ratio(b.ui_muted, b.bg) >= 4.2);
    REQUIRE(contrast_ratio(b.ui_border, b.bg) >= 2.0);
  }
}

TEST_CASE("Theme: TOML round-trip and parsing errors", "[theme][toml]") {
  for (const auto& original : Theme::bundled()) {
    const std::string toml = original.to_toml();
    std::string err;
    const auto parsed = Theme::from_toml(toml, &err);
    INFO("theme " << original.name << " err=" << err);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->name == original.name);
    REQUIRE(parsed->light == original.light);
    REQUIRE(parsed->fg == original.fg);
    REQUIRE(parsed->bg == original.bg);
    REQUIRE(parsed->cursor == original.cursor);
    REQUIRE(parsed->selection_fg == original.selection_fg);
    REQUIRE(parsed->selection_bg == original.selection_bg);
    REQUIRE(parsed->palette == original.palette);
    REQUIRE(parsed->ui_bg == original.ui_bg);
    REQUIRE(parsed->ui_accent == original.ui_accent);
    REQUIRE(parsed->shell_overrides == original.shell_overrides);
    REQUIRE(parsed->to_toml() == toml);
  }

  // Partial theme: missing fields fall back to Prism Dark.
  const auto partial = Theme::from_toml(
      "name = \"partial\"\n"
      "foreground = \"#ffffff\"\n"
      "[palette]\n"
      "color1 = \"#aa0000\"\n"
      "[shell]\n"
      "BAT_THEME = \"custom-bat\"\n"
      "MY_VAR = \"with spaces\"\n");
  REQUIRE(partial.has_value());
  REQUIRE(partial->name == "partial");
  REQUIRE(color_hex(partial->fg) == "#ffffff");
  REQUIRE(color_hex(partial->palette[1]) == "#aa0000");
  REQUIRE(partial->palette[2] == Theme::default_dark().palette[2]);
  REQUIRE(partial->shell_overrides.at("BAT_THEME") == "custom-bat");
  REQUIRE(partial->shell_overrides.at("MY_VAR") == "with spaces");

  // Palette array form + light.
  std::string arr_toml = "name = \"arr\"\nlight = true\npalette = [\n";
  for (int i = 0; i < 16; ++i) {
    arr_toml += "\"#" + std::string(2, "0123456789abcdef"[0]) + "\"";  // placeholder
    (void)i;
  }
  arr_toml += "]\n";
  // Build a real array of distinct colors.
  arr_toml = "name = \"arr\"\nlight = true\npalette = [";
  for (int i = 0; i < 16; ++i) {
    if (i != 0) arr_toml += ", ";
    arr_toml +=
        "\"#" +
        color_hex(vtcore::Rgb{static_cast<std::uint8_t>(i * 16), static_cast<std::uint8_t>(i * 8),
                              static_cast<std::uint8_t>(0xff - i * 8)})
            .substr(1) +
        "\"";
  }
  arr_toml += "]\n";
  const auto arr = Theme::from_toml(arr_toml);
  REQUIRE(arr.has_value());
  REQUIRE(arr->light);
  for (std::size_t i = 0; i < 16; ++i) {
    REQUIRE(
        color_hex(arr->palette[i]) ==
        color_hex(vtcore::Rgb{static_cast<std::uint8_t>(i * 16), static_cast<std::uint8_t>(i * 8),
                              static_cast<std::uint8_t>(0xff - i * 8)}));
  }

  // Unknown keys are ignored.
  const auto unknown =
      Theme::from_toml("name = \"u\"\nfuture_key = 42\n[future_table]\nx = true\n");
  REQUIRE(unknown.has_value());

  auto fails = [](const std::string& bad) {
    std::string e;
    REQUIRE_FALSE(Theme::from_toml(bad, &e).has_value());
    REQUIRE_FALSE(e.empty());
  };
  fails("this is = [not toml");
  fails("foreground = \"not-a-color\"");
  fails("foreground = 123");
  fails("light = \"yes\"");
  fails("name = 5");
  fails("[palette]\ncolor3 = \"#zzzzzz\"");
  fails("palette = [\"#ffffff\"]");
  fails("[ui]\naccent = 7");
  fails("[shell]\nBAT_THEME = 5");
}

TEST_CASE("Theme: OSC export", "[theme][export]") {
  const Theme t = Theme::default_dark();
  const std::string osc = t.export_osc();
  // 16 palette entries + 10/11/12 defaults.
  std::size_t count = 0;
  for (std::size_t pos = 0; (pos = osc.find("\x1b]", pos)) != std::string::npos; ++pos) ++count;
  REQUIRE(count == 19);
  REQUIRE(osc.find("\x1b]4;1;rgb:cdcd/0000/0000\x1b\\") == std::string::npos);
  REQUIRE(osc.find("\x1b]4;1;rgb:e0e0/5b5b/5b5b\x1b\\") != std::string::npos);
  REQUIRE(osc.find("\x1b]4;15;rgb:ffff/ffff/ffff\x1b\\") != std::string::npos);
  REQUIRE(osc.find("\x1b]10;rgb:e5e5/e5e5/e5e5\x1b\\") != std::string::npos);
  REQUIRE(osc.find("\x1b]11;rgb:1212/1212/1616\x1b\\") != std::string::npos);
  REQUIRE(osc.find("\x1b]12;rgb:ffff/ffff/ffff\x1b\\") != std::string::npos);
  REQUIRE(osc.rfind("\x1b]12;") > osc.rfind("\x1b]11;"));
  check_golden("osc_prism_dark.txt", osc);
}

TEST_CASE("Theme: environment exports and overrides", "[theme][export]") {
  Theme t = Theme::default_dark();
  const auto env = t.export_env();
  std::map<std::string, std::string> map;
  for (const auto& [k, v] : env) {
    REQUIRE(map.count(k) == 0);
    map[k] = v;
  }
  for (const char* key :
       {"LS_COLORS", "EZA_COLORS", "BAT_THEME", "FZF_DEFAULT_OPTS", "GCC_COLORS"}) {
    REQUIRE(map.count(key) == 1);
    REQUIRE_FALSE(map[key].empty());
  }
  REQUIRE(map["BAT_THEME"] == "prism-dark");
  REQUIRE(map["LS_COLORS"].find("di=01;38;2;95;135;216") != std::string::npos);
  REQUIRE(map["LS_COLORS"].find("ex=01;38;2;92;184;92") != std::string::npos);
  REQUIRE(map["LS_COLORS"].find("ln=38;2;79;180;192") != std::string::npos);
  REQUIRE(map["FZF_DEFAULT_OPTS"].find("--color=fg:#e5e5e5,bg:#121216") != std::string::npos);
  REQUIRE(map["FZF_DEFAULT_OPTS"].find("hl:#7aa2f0") != std::string::npos);
  REQUIRE(map["GCC_COLORS"].find("error=01;38;2;224;91;91") != std::string::npos);

  // Shell overrides replace or append entries.
  t.shell_overrides["BAT_THEME"] = "my-bat";
  t.shell_overrides["PRISM_EXTRA"] = "extra value";
  const auto env2 = t.export_env();
  bool found_bat = false;
  bool found_extra = false;
  for (const auto& [k, v] : env2) {
    if (k == "BAT_THEME") {
      found_bat = true;
      REQUIRE(v == "my-bat");
    }
    if (k == "PRISM_EXTRA") {
      found_extra = true;
      REQUIRE(v == "extra value");
    }
  }
  REQUIRE(found_bat);
  REQUIRE(found_extra);
}

TEST_CASE("Theme: shell snippet generation (bash, zsh, fish, sh)", "[theme][shell]") {
  const Theme t = Theme::default_dark();
  const std::string bash = t.export_shell(Shell::Bash, 7, true);
  REQUIRE(bash.find("PRISM_THEME_SERIAL=7") != std::string::npos);
  REQUIRE(bash.find("PRISM_THEME_NAME='prism-dark'") != std::string::npos);
  REQUIRE(bash.find("export LS_COLORS") != std::string::npos);
  REQUIRE(bash.find("PRISM_THEME_OWN_LS_COLORS=1") != std::string::npos);
  REQUIRE(bash.find("ZSH_HIGHLIGHT_STYLES") == std::string::npos);
  REQUIRE(bash.find("fish_color_") == std::string::npos);

  const std::string raw_bash = t.export_shell(Shell::Bash, 8, false);
  REQUIRE(raw_bash.find("PRISM_THEME_SERIAL=8") != std::string::npos);
  REQUIRE(raw_bash.find("LS_COLORS='rs=0:di=01;") != std::string::npos);
  REQUIRE(raw_bash.find("PRISM_THEME_OWN_") == std::string::npos);

  const std::string zsh = t.export_shell(Shell::Zsh, 9, true);
  REQUIRE(zsh.find("ZSH_HIGHLIGHT_STYLES[command]='fg=#7aa2f0,bold'") != std::string::npos);
  REQUIRE(zsh.find("ZSH_AUTOSUGGEST_HIGHLIGHT_STYLE='fg=") != std::string::npos);
  REQUIRE(zsh.find("typeset -gA ZSH_HIGHLIGHT_STYLES") != std::string::npos);
  REQUIRE(zsh.find("PRISM_THEME_SERIAL=9") != std::string::npos);

  const std::string fish = t.export_shell(Shell::Fish, 10, true);
  REQUIRE(fish.find("set -gx LS_COLORS 'rs=0:di=01;") != std::string::npos);
  REQUIRE(fish.find("if not set -q LS_COLORS") != std::string::npos);
  REQUIRE(fish.find("set -g fish_color_command '#7aa2f0'") != std::string::npos);
  REQUIRE(fish.find("export ") == std::string::npos);
  const std::string raw_fish = t.export_shell(Shell::Fish, 10, false);
  REQUIRE(raw_fish.find("set -g fish_color_command '#7aa2f0'") != std::string::npos);
  REQUIRE(raw_fish.find("if not set -q") == std::string::npos);

  const std::string sh = t.export_shell(Shell::Sh, 11, true);
  REQUIRE(sh.find("export LS_COLORS") != std::string::npos);
  REQUIRE(sh.find("ZSH_HIGHLIGHT_STYLES") == std::string::npos);

  // Names with quotes are escaped.
  Theme quoted = t;
  quoted.name = "it's";
  const std::string qbash = quoted.export_shell(Shell::Bash, 1, true);
  REQUIRE(qbash.find("PRISM_THEME_NAME='it'\\''s'") != std::string::npos);

  check_golden("shell_bash_prism_dark.txt", bash);
  check_golden("shell_zsh_prism_dark.txt", zsh);
  check_golden("shell_fish_prism_dark.txt", fish);
  check_golden("shell_raw_bash_prism_dark.txt", raw_bash);
}

TEST_CASE("Theme: generated bash/zsh snippets preserve user env and live-reload",
          "[theme][shell][live]") {
  REQUIRE(is_live_bash(""));
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() /
                       ("prism-theme-test-" + std::to_string(static_cast<long>(::getpid())));
  fs::create_directories(dir);

  Theme a = Theme::default_dark();
  a.name = "theme-a";
  Theme b = Theme::default_dark();
  b.name = "theme-b";
  b.bg = vtcore::Rgb{0x20, 0x10, 0x30};
  b.fg = vtcore::Rgb{0xfa, 0xfa, 0xfa};
  b.palette[1] = vtcore::Rgb{0xff, 0x11, 0x22};
  b.palette[2] = vtcore::Rgb{0x11, 0xff, 0x22};
  b.palette[3] = vtcore::Rgb{0xff, 0xff, 0x22};
  b.palette[4] = vtcore::Rgb{0x22, 0x44, 0xff};
  b.palette[5] = vtcore::Rgb{0xff, 0x22, 0xff};
  b.palette[6] = vtcore::Rgb{0x22, 0xff, 0xff};

  const std::string script_a = a.export_shell(Shell::Bash, 1, true);
  const std::string script_b = b.export_shell(Shell::Bash, 2, true);
  const std::string raw_a = a.export_shell(Shell::Bash, 1, false);
  const std::string raw_b = b.export_shell(Shell::Bash, 2, false);
  write_file((dir / "a.sh").string(), script_a);
  write_file((dir / "b.sh").string(), script_b);
  write_file((dir / "raw_a.sh").string(), raw_a);
  write_file((dir / "raw_b.sh").string(), raw_b);

  const std::string ls_a = env_value(a, "LS_COLORS");
  const std::string ls_b = env_value(b, "LS_COLORS");
  REQUIRE(ls_a != ls_b);

  auto run = [&](const std::string& shell, const std::string& script, const std::string& out) {
    const std::string cmd = shell + " -f -c " +
                            shell_escape(
                                "unset LS_COLORS EZA_COLORS FZF_DEFAULT_OPTS GCC_COLORS "
                                "BAT_THEME PRISM_THEME_SERIAL PRISM_THEME_NAME "
                                "PRISM_THEME_OWN_LS_COLORS PRISM_THEME_LAST_LS_COLORS; " +
                                script) +
                            " > " + shell_escape(out) + " 2>&1";
    const int rc = std::system(cmd.c_str());
    REQUIRE(rc == 0);
    return read_file(out);
  };

  for (const std::string& shell : {std::string("bash"), std::string("zsh")}) {
    // 1) Unset: theme applies and updates when the theme changes.
    std::string out = run(shell,
                          "source " + shell_escape((dir / "a.sh").string()) +
                              "; "
                              "printf '%s\\n%s\\n' \"$PRISM_THEME_SERIAL\" \"$LS_COLORS\"; "
                              "source " +
                              shell_escape((dir / "b.sh").string()) +
                              "; "
                              "printf '%s\\n%s\\n' \"$PRISM_THEME_SERIAL\" \"$LS_COLORS\"",
                          (dir / "out1").string());
    std::vector<std::string> lines;
    {
      std::size_t p = 0;
      while (p <= out.size()) {
        const auto nl = out.find('\n', p);
        if (nl == std::string::npos) {
          lines.push_back(out.substr(p));
          break;
        }
        lines.push_back(out.substr(p, nl - p));
        p = nl + 1;
      }
    }
    INFO(shell << " output:\n" << out);
    REQUIRE(lines.size() >= 4);
    REQUIRE(lines[0] == "1");
    REQUIRE(lines[1] == ls_a);
    REQUIRE(lines[2] == "2");
    REQUIRE(lines[3] == ls_b);

    // 2) User pinned LS_COLORS before sourcing: theme never overrides it.
    out = run(shell,
              "LS_COLORS='user-pinned'; export LS_COLORS; "
              "source " +
                  shell_escape((dir / "a.sh").string()) +
                  "; "
                  "source " +
                  shell_escape((dir / "b.sh").string()) +
                  "; "
                  "printf '%s|%s' \"$LS_COLORS\" \"$PRISM_THEME_SERIAL\"",
              (dir / "out2").string());
    REQUIRE(out == "user-pinned|2");

    // 3) User changes LS_COLORS after a theme application: preserved on the
    //    next theme update.
    out = run(shell,
              "source " + shell_escape((dir / "a.sh").string()) +
                  "; "
                  "LS_COLORS='user-changed'; export LS_COLORS; "
                  "source " +
                  shell_escape((dir / "b.sh").string()) +
                  "; "
                  "printf '%s|%s' \"$LS_COLORS\" \"$PRISM_THEME_SERIAL\"",
              (dir / "out3").string());
    REQUIRE(out == "user-changed|2");

    // 4) respect_user_env=false: unconditional override.
    out = run(shell,
              "LS_COLORS='user-pinned'; export LS_COLORS; "
              "source " +
                  shell_escape((dir / "raw_a.sh").string()) +
                  "; "
                  "source " +
                  shell_escape((dir / "raw_b.sh").string()) +
                  "; "
                  "printf '%s|%s' \"$LS_COLORS\" \"$PRISM_THEME_SERIAL\"",
              (dir / "out4").string());
    REQUIRE(out == ls_b + "|2");
  }

  fs::remove_all(dir);
}

TEST_CASE("Theme importers: Alacritty", "[theme][import]") {
  const std::string toml = R"(
[colors.primary]
background = "#101010"
foreground = "#f0f0f0"

[colors.cursor]
text = "#101010"
cursor = "#ffcc00"

[colors.selection]
text = "#ffffff"
background = "#334455"

[colors.normal]
black = "#111111"
red = "#aa0000"
green = "#00aa00"
yellow = "#aa5500"
blue = "#0000aa"
magenta = "#aa00aa"
cyan = "#00aaaa"
white = "#aaaaaa"

[colors.bright]
black = "#555555"
red = "#ff0000"
green = "#00ff00"
yellow = "#ffff00"
blue = "#5555ff"
magenta = "#ff00ff"
cyan = "#55ffff"
white = "#ffffff"
)";
  std::string err;
  const auto t = import::alacritty(toml, &err);
  REQUIRE(t.has_value());
  REQUIRE(color_hex(t->bg) == "#101010");
  REQUIRE(color_hex(t->fg) == "#f0f0f0");
  REQUIRE(color_hex(t->cursor) == "#ffcc00");
  REQUIRE(color_hex(t->selection_bg) == "#334455");
  REQUIRE(color_hex(t->selection_fg) == "#ffffff");
  REQUIRE(color_hex(t->palette[0]) == "#111111");
  REQUIRE(color_hex(t->palette[1]) == "#aa0000");
  REQUIRE(color_hex(t->palette[4]) == "#0000aa");
  REQUIRE(color_hex(t->palette[8]) == "#555555");
  REQUIRE(color_hex(t->palette[9]) == "#ff0000");
  REQUIRE(color_hex(t->palette[15]) == "#ffffff");
  REQUIRE(color_hex(t->ui_accent) == "#0000aa");
  REQUIRE(err.empty());

  REQUIRE_FALSE(import::alacritty("not toml [", &err).has_value());
  REQUIRE_FALSE(err.empty());
  REQUIRE_FALSE(import::alacritty("[colors.primary]\nforeground = \"bad\"\n", &err).has_value());
  REQUIRE_FALSE(err.empty());
  REQUIRE_FALSE(import::alacritty("[window]\nopacity = 0.9\n", &err).has_value());
}

TEST_CASE("Theme importers: kitty", "[theme][import]") {
  const std::string conf = R"(
# kitty theme
background #0b0b12
foreground #eeeeee
cursor #ff8800
selection_background #444466
selection_foreground #ffffff
color0 #000000
color1 #cc0000
color2 #00cc00
color3 #cccc00
color4 #0000cc
color5 #cc00cc
color6 #00cccc
color7 #cccccc
color8 #555555
color9 #ff0000
color10 #00ff00
color11 #ffff00
color12 #0000ff
color13 #ff00ff
color14 #00ffff
color15 #ffffff
window_padding_width 4
)";
  std::string err;
  const auto t = import::kitty(conf, &err);
  REQUIRE(t.has_value());
  REQUIRE(color_hex(t->bg) == "#0b0b12");
  REQUIRE(color_hex(t->fg) == "#eeeeee");
  REQUIRE(color_hex(t->cursor) == "#ff8800");
  REQUIRE(color_hex(t->selection_bg) == "#444466");
  REQUIRE(color_hex(t->palette[4]) == "#0000cc");
  REQUIRE(color_hex(t->palette[14]) == "#00ffff");
  REQUIRE(color_hex(t->ui_accent) == "#0000cc");

  REQUIRE_FALSE(import::kitty("background #zzzzzz\n", &err).has_value());
  REQUIRE_FALSE(err.empty());
  REQUIRE_FALSE(import::kitty("font_size 12\n", &err).has_value());
}

TEST_CASE("Theme importers: iTerm2 .itermcolors", "[theme][import]") {
  auto color_dict = [](const char* key, double r, double g, double b) {
    return std::string("<key>") + key + "</key><dict><key>Red Component</key><real>" +
           std::to_string(r) + "</real><key>Green Component</key><real>" + std::to_string(g) +
           "</real><key>Blue Component</key><real>" + std::to_string(b) +
           "</real><key>Color Space</key><string>sRGB</string></dict>\n";
  };
  std::string xml = "<?xml version=\"1.0\"?>\n<plist version=\"1.0\">\n<dict>\n";
  xml += color_dict("Ansi 0 Color", 0.1, 0.1, 0.1);
  xml += color_dict("Ansi 1 Color", 0.8, 0.1, 0.1);
  xml += color_dict("Ansi 2 Color", 0.1, 0.8, 0.1);
  xml += color_dict("Ansi 4 Color", 0.1, 0.1, 0.8);
  xml += color_dict("Ansi 15 Color", 1.0, 1.0, 1.0);
  xml += color_dict("Foreground Color", 0.9, 0.9, 0.9);
  xml += color_dict("Background Color", 0.05, 0.05, 0.08);
  xml += color_dict("Cursor Color", 0.2, 0.7, 0.9);
  xml += color_dict("Selection Color", 0.25, 0.25, 0.4);
  xml += "</dict>\n</plist>\n";
  std::string err;
  // Components use a decimal point regardless of the user's locale.
  const std::string previous = std::setlocale(LC_NUMERIC, nullptr);
  for (const char* name : {"ro_RO.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8"}) {
    if (std::setlocale(LC_NUMERIC, name) != nullptr) break;
  }
  const auto t = import::itermcolors(xml, &err);
  std::setlocale(LC_NUMERIC, previous.c_str());
  REQUIRE(t.has_value());
  REQUIRE(t->name == "iterm2");
  REQUIRE(color_hex(t->fg) == "#e6e6e6");
  REQUIRE(color_hex(t->bg) == "#0d0d14");
  REQUIRE(color_hex(t->cursor) == "#33b3e6");
  REQUIRE(color_hex(t->selection_bg) == "#404066");
  REQUIRE(color_hex(t->palette[0]) == "#1a1a1a");
  REQUIRE(color_hex(t->palette[1]) == "#cc1a1a");
  REQUIRE(color_hex(t->palette[2]) == "#1acc1a");
  REQUIRE(color_hex(t->palette[4]) == "#1a1acc");
  REQUIRE(color_hex(t->palette[15]) == "#ffffff");

  REQUIRE_FALSE(import::itermcolors("not xml", &err).has_value());
  REQUIRE_FALSE(import::itermcolors("<plist><dict></dict></plist>", &err).has_value());
}

TEST_CASE("Theme importers: base16 YAML", "[theme][import]") {
  const std::string yaml = R"(scheme: "Test Scheme"
author: "Someone"
base00: "1a1b26"
base01: "292e42"
base02: "3b4261"
base03: "545c7e"
base04: "a9b1d6"
base05: "c0caf5"
base06: "d5daf7"
base07: "ffffff"
base08: "f7768e"
base09: "ff9e64"
base0A: "e0af68"
base0B: "9ece6a"
base0C: "7dcfff"
base0D: "7aa2f7"
base0E: "bb9af7"
base0F: "c53b53"
)";
  std::string err;
  const auto t = import::base16_yaml(yaml, &err);
  REQUIRE(t.has_value());
  REQUIRE(t->name == "Test Scheme");
  REQUIRE_FALSE(t->light);
  REQUIRE(color_hex(t->bg) == "#1a1b26");
  REQUIRE(color_hex(t->fg) == "#c0caf5");
  REQUIRE(color_hex(t->palette[0]) == "#1a1b26");
  REQUIRE(color_hex(t->palette[1]) == "#f7768e");
  REQUIRE(color_hex(t->palette[2]) == "#9ece6a");
  REQUIRE(color_hex(t->palette[3]) == "#e0af68");
  REQUIRE(color_hex(t->palette[4]) == "#7aa2f7");
  REQUIRE(color_hex(t->palette[5]) == "#bb9af7");
  REQUIRE(color_hex(t->palette[6]) == "#7dcfff");
  REQUIRE(color_hex(t->palette[7]) == "#c0caf5");
  REQUIRE(color_hex(t->palette[8]) == "#545c7e");
  REQUIRE(color_hex(t->palette[13]) == "#c53b53");

  // Light base16 detected from luminance.
  std::string light_yaml = "scheme: L\n";
  const char* vals[16] = {"fdf6e3", "eee8d5", "93a1a1", "839496", "657b83", "586e75",
                          "073642", "002b36", "dc322f", "cb4b16", "b58900", "859900",
                          "2aa198", "268bd2", "6c71c4", "d33682"};
  for (int i = 0; i < 16; ++i) {
    light_yaml +=
        "base0" +
        std::string(1, i < 10 ? static_cast<char>('0' + i) : static_cast<char>('A' + i - 10)) +
        ": \"" + vals[i] + "\"\n";
  }
  const auto lt = import::base16_yaml(light_yaml, &err);
  REQUIRE(lt.has_value());
  REQUIRE(lt->light);

  REQUIRE_FALSE(import::base16_yaml("scheme: missing\nbase00: \"000000\"\n", &err).has_value());
  REQUIRE_FALSE(err.empty());
  std::string bad = light_yaml;
  bad.replace(bad.find("fdf6e3"), 6, "zzzzzz");
  REQUIRE_FALSE(import::base16_yaml(bad, &err).has_value());
}

TEST_CASE("Theme importers: Omarchy colors.toml", "[theme][import][omarchy]") {
  const std::string colors = R"(
mode = "dark"
accent = "#7aa2f7"
selection = "#292e42"
muted = "#414868"
background = "#1a1b26"
dark_background = "#13141c"
lighter_background = "#24283b"
foreground = "#a9b1d6"
bright_foreground = "#c0caf5"
red = "#f7768e"
yellow = "#e0af68"
green = "#9ece6a"
cyan = "#449dab"
blue = "#7aa2f7"
magenta = "#ad8ee6"
bright_red = "#ff7a93"
bright_yellow = "#ff9e64"
bright_green = "#b9f27c"
bright_cyan = "#0db9d7"
bright_blue = "#7da6ff"
bright_magenta = "#bb9af7"
)";
  std::string err = "unset";
  const auto t = prism::theme::import::omarchy(colors, &err);
  REQUIRE(t.has_value());
  REQUIRE(err.empty());
  REQUIRE(t->name == "omarchy");
  REQUIRE_FALSE(t->light);
  REQUIRE(prism::theme::color_hex(t->bg) == "#1a1b26");
  REQUIRE(prism::theme::color_hex(t->fg) == "#a9b1d6");
  REQUIRE(prism::theme::color_hex(t->cursor) == "#c0caf5");
  REQUIRE(prism::theme::color_hex(t->selection_bg) == "#292e42");
  REQUIRE(prism::theme::color_hex(t->selection_fg) == "#c0caf5");
  REQUIRE(prism::theme::color_hex(t->palette[0]) == "#1a1b26");
  REQUIRE(prism::theme::color_hex(t->palette[1]) == "#f7768e");
  REQUIRE(prism::theme::color_hex(t->palette[2]) == "#9ece6a");
  REQUIRE(prism::theme::color_hex(t->palette[3]) == "#e0af68");
  REQUIRE(prism::theme::color_hex(t->palette[4]) == "#7aa2f7");
  REQUIRE(prism::theme::color_hex(t->palette[5]) == "#ad8ee6");
  REQUIRE(prism::theme::color_hex(t->palette[6]) == "#449dab");
  REQUIRE(prism::theme::color_hex(t->palette[7]) == "#a9b1d6");
  REQUIRE(prism::theme::color_hex(t->palette[8]) == "#414868");
  REQUIRE(prism::theme::color_hex(t->palette[9]) == "#ff7a93");
  REQUIRE(prism::theme::color_hex(t->palette[15]) == "#c0caf5");
  REQUIRE(prism::theme::color_hex(t->ui_accent) == "#7aa2f7");
  // Omarchy's muted/lighter_background tokens are background shades; the
  // importer lifts them to legible contrast instead of passing them through.
  REQUIRE(prism::theme::contrast_ratio(t->ui_muted, t->bg) >= 4.2);
  REQUIRE(prism::theme::contrast_ratio(t->ui_border, t->bg) >= 2.0);
  REQUIRE(prism::theme::color_hex(t->ui_error) == "#f7768e");
  REQUIRE(prism::theme::color_hex(t->ui_warning) == "#e0af68");
  REQUIRE(prism::theme::color_hex(t->ui_success) == "#9ece6a");

  // Light mode + minimal palette falls back to defaults for missing roles.
  const std::string light = R"(
mode = "light"
background = "#fafafa"
foreground = "#101010"
selection = "#c0d0ff"
red = "#c02020"
)";
  const auto lt = prism::theme::import::omarchy(light, &err);
  REQUIRE(lt.has_value());
  REQUIRE(lt->light);
  REQUIRE(prism::theme::color_hex(lt->palette[1]) == "#c02020");
  // selection foreground falls back to foreground; cursor likewise.
  REQUIRE(prism::theme::color_hex(lt->selection_fg) == "#101010");
  REQUIRE(prism::theme::color_hex(lt->cursor) == "#101010");
  // Derived border when lighter_background is absent.
  REQUIRE(prism::theme::color_hex(lt->ui_border) != "#101010");

  // Errors: missing required keys, invalid color, invalid mode, bad TOML.
  REQUIRE_FALSE(prism::theme::import::omarchy("background = \"#000000\"\n", &err).has_value());
  REQUIRE(err.find("foreground") != std::string::npos);
  REQUIRE_FALSE(
      prism::theme::import::omarchy("background = \"#000000\"\nforeground = \"nope\"\n", &err)
          .has_value());
  REQUIRE(err.find("invalid color") != std::string::npos);
  REQUIRE_FALSE(prism::theme::import::omarchy(
                    "mode = 3\nbackground = \"#000000\"\nforeground = \"#ffffff\"\n", &err)
                    .has_value());
  REQUIRE(err.find("mode") != std::string::npos);
  REQUIRE_FALSE(prism::theme::import::omarchy("this = [broken", &err).has_value());
  REQUIRE(err.find("parse error") != std::string::npos);
}
