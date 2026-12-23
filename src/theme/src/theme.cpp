// SPDX-License-Identifier: MIT
// Prism theme — TOML model, exporters (OSC/env/shell) and WCAG validation
// (T5.2/T5.3).
#include "prism/theme/theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

namespace prism::theme {

namespace {

bool hex_digit(char c, int& out) {
  if (c >= '0' && c <= '9') {
    out = c - '0';
    return true;
  }
  if (c >= 'a' && c <= 'f') {
    out = c - 'a' + 10;
    return true;
  }
  if (c >= 'A' && c <= 'F') {
    out = c - 'A' + 10;
    return true;
  }
  return false;
}

std::optional<std::uint8_t> parse_component(std::string_view s) {
  if (s.empty() || s.size() > 4) return std::nullopt;
  std::uint32_t v = 0;
  for (char c : s) {
    int d = 0;
    if (!hex_digit(c, d)) return std::nullopt;
    v = (v << 4) | static_cast<std::uint32_t>(d);
  }
  if (s.size() == 1) v *= 0x11;
  else if (s.size() == 3) v = (v * 255 + 0x7FF) / 0xFFF;
  else if (s.size() == 4) v >>= 8;
  return static_cast<std::uint8_t>(v);
}

std::string format_osc_rgb(vtcore::Rgb c) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "rgb:";
  bool first = true;
  for (std::uint8_t v : {c.r, c.g, c.b}) {
    if (!first) out.push_back('/');
    first = false;
    const std::uint16_t w = static_cast<std::uint16_t>(v) * 0x101u;
    for (int shift = 12; shift >= 0; shift -= 4) out.push_back(kHex[(w >> shift) & 0xF]);
  }
  return out;
}

std::string toml_escape(std::string_view s) {
  std::string out;
  for (char c : s) {
    switch (c) {
      case '\\': out += "\\\\"; break;
      case '"': out += "\\\""; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default: out.push_back(c);
    }
  }
  return out;
}

std::string sh_quote(std::string_view s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') out += "'\\''";
    else out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

std::string fish_quote(std::string_view s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'' || c == '\\') out.push_back('\\');
    out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

std::string sanitize_var(std::string_view s) {
  std::string out;
  for (char c : s) {
    if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_') out.push_back(c);
    else out.push_back('_');
  }
  return out;
}

std::string fg_sgr(vtcore::Rgb c, bool bold = false) {
  return std::string(bold ? "01;" : "") + "38;2;" + std::to_string(c.r) + ";" +
         std::to_string(c.g) + ";" + std::to_string(c.b);
}

std::string bg_sgr(vtcore::Rgb c) {
  return "48;2;" + std::to_string(c.r) + ";" + std::to_string(c.g) + ";" + std::to_string(c.b);
}

std::string join_entries(const std::vector<std::pair<std::string, std::string>>& entries) {
  std::string out;
  for (const auto& [k, v] : entries) {
    if (!out.empty()) out.push_back(':');
    out += k;
    out.push_back('=');
    out += v;
  }
  return out;
}

std::string toml_color(const vtcore::Rgb& c) { return color_hex(c); }

double srgb_linear(std::uint8_t v) {
  const double c = static_cast<double>(v) / 255.0;
  return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

}  // namespace

// ---------------------------------------------------------------------------
// Colors
// ---------------------------------------------------------------------------

std::optional<vtcore::Rgb> parse_color(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
    text.remove_prefix(1);
  }
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
    text.remove_suffix(1);
  }
  if (text.size() > 4 && text.substr(0, 4) == "rgb:") {
    const auto rest = text.substr(4);
    const auto p1 = rest.find('/');
    if (p1 == std::string_view::npos) return std::nullopt;
    const auto p2 = rest.find('/', p1 + 1);
    if (p2 == std::string_view::npos) return std::nullopt;
    if (rest.find('/', p2 + 1) != std::string_view::npos) return std::nullopt;
    const auto r = parse_component(rest.substr(0, p1));
    const auto g = parse_component(rest.substr(p1 + 1, p2 - p1 - 1));
    const auto b = parse_component(rest.substr(p2 + 1));
    if (!r || !g || !b) return std::nullopt;
    return vtcore::Rgb{*r, *g, *b};
  }
  if (text.size() == 4 && text[0] == '#') {
    int d[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
      if (!hex_digit(text[1 + static_cast<std::size_t>(i)], d[i])) return std::nullopt;
    }
    return vtcore::Rgb{static_cast<std::uint8_t>(d[0] * 17), static_cast<std::uint8_t>(d[1] * 17),
                       static_cast<std::uint8_t>(d[2] * 17)};
  }
  if (text.size() == 7 && text[0] == '#') {
    const auto r = parse_component(text.substr(1, 2));
    const auto g = parse_component(text.substr(3, 2));
    const auto b = parse_component(text.substr(5, 2));
    if (!r || !g || !b) return std::nullopt;
    return vtcore::Rgb{*r, *g, *b};
  }
  if (text.size() == 13 && text[0] == '#') {
    const auto r = parse_component(text.substr(1, 4));
    const auto g = parse_component(text.substr(5, 4));
    const auto b = parse_component(text.substr(9, 4));
    if (!r || !g || !b) return std::nullopt;
    return vtcore::Rgb{*r, *g, *b};
  }
  return std::nullopt;
}

std::string color_hex(vtcore::Rgb c) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "#";
  for (std::uint8_t v : {c.r, c.g, c.b}) {
    out.push_back(kHex[v >> 4]);
    out.push_back(kHex[v & 0xF]);
  }
  return out;
}

// ---------------------------------------------------------------------------
// TOML
// ---------------------------------------------------------------------------

std::optional<Theme> Theme::from_toml(std::string_view toml, std::string* error) {
  auto fail = [error](const std::string& msg) -> std::optional<Theme> {
    if (error != nullptr) *error = msg;
    return std::nullopt;
  };
  toml::table tbl;
  try {
    tbl = toml::parse(toml);
  } catch (const toml::parse_error& e) {
    return fail(std::string("TOML parse error: ") + std::string(e.description()));
  }

  Theme t = Theme::default_dark();
  t.name = "custom";
  t.light = false;
  t.shell_overrides.clear();

  if (auto v = tbl["name"].value<std::string>()) t.name = *v;
  else if (tbl["name"]) return fail("name must be a string");
  if (auto v = tbl["light"].value<bool>()) t.light = *v;
  else if (tbl["light"]) return fail("light must be a boolean");

  auto read_color = [&](const toml::node* node, const char* field,
                        vtcore::Rgb& out) -> std::optional<Theme> {
    if (node == nullptr) return t;
    const auto s = node->value<std::string>();
    if (!s) return fail(std::string(field) + " must be a color string");
    const auto parsed = parse_color(*s);
    if (!parsed) return fail(std::string("invalid color for ") + field + ": " + *s);
    out = *parsed;
    return t;
  };
  struct Field {
    const char* name;
    vtcore::Rgb* target;
  };
  const Field root_fields[] = {{"foreground", &t.fg},
                               {"background", &t.bg},
                               {"cursor", &t.cursor},
                               {"selection_fg", &t.selection_fg},
                               {"selection_bg", &t.selection_bg}};
  for (const auto& f : root_fields) {
    if (auto r = read_color(tbl.get(f.name), f.name, *f.target); !r) return std::nullopt;
  }

  if (const toml::node* pal = tbl.get("palette")) {
    if (const auto* arr = pal->as_array()) {
      if (arr->size() != 16) return fail("palette array must have 16 colors");
      for (std::size_t i = 0; i < 16; ++i) {
        const auto s = (*arr)[i].value<std::string>();
        const auto parsed = s ? parse_color(*s) : std::nullopt;
        if (!parsed) return fail("invalid palette[" + std::to_string(i) + "]");
        t.palette[i] = *parsed;
      }
    } else if (const auto* tab = pal->as_table()) {
      for (std::size_t i = 0; i < 16; ++i) {
        const std::string key = "color" + std::to_string(i);
        if (const toml::node* node = tab->get(key)) {
          const auto s = node->value<std::string>();
          const auto parsed = s ? parse_color(*s) : std::nullopt;
          if (!parsed) return fail("invalid palette." + key);
          t.palette[i] = *parsed;
        }
      }
    } else {
      return fail("palette must be a table or array");
    }
  }

  if (const toml::node* ui_node = tbl.get("ui")) {
    const auto* ui = ui_node->as_table();
    if (ui == nullptr) return fail("ui must be a table");
    const Field ui_fields[] = {{"background", &t.ui_bg},   {"foreground", &t.ui_fg},
                               {"muted", &t.ui_muted},     {"border", &t.ui_border},
                               {"accent", &t.ui_accent},   {"error", &t.ui_error},
                               {"warning", &t.ui_warning}, {"success", &t.ui_success}};
    for (const auto& f : ui_fields) {
      if (auto r = read_color(ui->get(f.name), (std::string("ui.") + f.name).c_str(), *f.target);
          !r) {
        return std::nullopt;
      }
    }
  }

  if (const toml::node* shell_node = tbl.get("shell")) {
    const auto* shell = shell_node->as_table();
    if (shell == nullptr) return fail("shell must be a table of NAME = \"value\"");
    for (const auto& [k, v] : *shell) {
      const auto s = v.value<std::string>();
      if (!s) return fail("shell." + std::string(k.str()) + " must be a string");
      t.shell_overrides[std::string(k.str())] = *s;
    }
  }
  if (error != nullptr) error->clear();
  return t;
}

std::string Theme::to_toml() const {
  std::ostringstream out;
  out << "name = \"" << toml_escape(name) << "\"\n";
  out << "light = " << (light ? "true" : "false") << "\n";
  out << "foreground = \"" << toml_color(fg) << "\"\n";
  out << "background = \"" << toml_color(bg) << "\"\n";
  out << "cursor = \"" << toml_color(cursor) << "\"\n";
  out << "selection_fg = \"" << toml_color(selection_fg) << "\"\n";
  out << "selection_bg = \"" << toml_color(selection_bg) << "\"\n\n";
  out << "[palette]\n";
  for (std::size_t i = 0; i < 16; ++i) {
    out << "color" << i << " = \"" << toml_color(palette[i]) << "\"\n";
  }
  out << "\n[ui]\n";
  out << "background = \"" << toml_color(ui_bg) << "\"\n";
  out << "foreground = \"" << toml_color(ui_fg) << "\"\n";
  out << "muted = \"" << toml_color(ui_muted) << "\"\n";
  out << "border = \"" << toml_color(ui_border) << "\"\n";
  out << "accent = \"" << toml_color(ui_accent) << "\"\n";
  out << "error = \"" << toml_color(ui_error) << "\"\n";
  out << "warning = \"" << toml_color(ui_warning) << "\"\n";
  out << "success = \"" << toml_color(ui_success) << "\"\n";
  if (!shell_overrides.empty()) {
    out << "\n[shell]\n";
    for (const auto& [k, v] : shell_overrides) {
      out << k << " = \"" << toml_escape(v) << "\"\n";
    }
  }
  return out.str();
}

// ---------------------------------------------------------------------------
// Exporters
// ---------------------------------------------------------------------------

std::string Theme::export_osc() const {
  std::string out;
  for (int i = 0; i < 16; ++i) {
    out += "\x1b]4;";
    out += std::to_string(i);
    out.push_back(';');
    out += format_osc_rgb(palette[static_cast<std::size_t>(i)]);
    out += "\x1b\\";
  }
  out += "\x1b]10;" + format_osc_rgb(fg) + "\x1b\\";
  out += "\x1b]11;" + format_osc_rgb(bg) + "\x1b\\";
  out += "\x1b]12;" + format_osc_rgb(cursor) + "\x1b\\";
  return out;
}

std::vector<std::pair<std::string, std::string>> Theme::export_env() const {
  std::vector<std::pair<std::string, std::string>> env;

  std::vector<std::pair<std::string, std::string>> ls;
  ls.emplace_back("rs", "0");
  ls.emplace_back("di", fg_sgr(palette[4], true));
  ls.emplace_back("ln", fg_sgr(palette[6]));
  ls.emplace_back("mh", "00");
  ls.emplace_back("pi", fg_sgr(palette[3]));
  ls.emplace_back("so", fg_sgr(palette[5]));
  ls.emplace_back("do", fg_sgr(palette[5]));
  ls.emplace_back("bd", fg_sgr(palette[3], true));
  ls.emplace_back("cd", fg_sgr(palette[3], true));
  ls.emplace_back("or", fg_sgr(palette[1], true));
  ls.emplace_back("mi", fg_sgr(palette[1]));
  ls.emplace_back("su", fg_sgr(palette[15]) + ";" + bg_sgr(palette[1]));
  ls.emplace_back("sg", fg_sgr(palette[0]) + ";" + bg_sgr(palette[3]));
  ls.emplace_back("ca", fg_sgr(palette[0]) + ";" + bg_sgr(palette[1]));
  ls.emplace_back("tw", fg_sgr(palette[0]) + ";" + bg_sgr(palette[2]));
  ls.emplace_back("ow", fg_sgr(palette[4]));
  ls.emplace_back("st", bg_sgr(palette[6]));
  ls.emplace_back("ex", fg_sgr(palette[2], true));
  ls.emplace_back("*.tar", fg_sgr(palette[3]));
  ls.emplace_back("*.gz", fg_sgr(palette[3]));
  ls.emplace_back("*.zip", fg_sgr(palette[3]));
  ls.emplace_back("*.png", fg_sgr(palette[5]));
  ls.emplace_back("*.jpg", fg_sgr(palette[5]));
  ls.emplace_back("*.md", fg_sgr(palette[6]));
  env.emplace_back("LS_COLORS", join_entries(ls));

  std::vector<std::pair<std::string, std::string>> eza;
  eza.emplace_back("di", fg_sgr(palette[4], true));
  eza.emplace_back("ln", fg_sgr(palette[6]));
  eza.emplace_back("ex", fg_sgr(palette[2], true));
  eza.emplace_back("uu", fg_sgr(palette[3], true));
  eza.emplace_back("un", fg_sgr(palette[3]));
  eza.emplace_back("gn", fg_sgr(palette[2]));
  eza.emplace_back("tr", fg_sgr(palette[6]));
  eza.emplace_back("sn", fg_sgr(palette[5]));
  eza.emplace_back("sb", fg_sgr(palette[5], true));
  eza.emplace_back("mh", fg_sgr(palette[5]));
  eza.emplace_back("or", fg_sgr(palette[1], true));
  eza.emplace_back("*.tar", fg_sgr(palette[3]));
  eza.emplace_back("*.png", fg_sgr(palette[5]));
  eza.emplace_back("*.md", fg_sgr(palette[6]));
  env.emplace_back("EZA_COLORS", join_entries(eza));

  env.emplace_back("BAT_THEME", name);

  const std::string fg_h = color_hex(fg);
  const std::string bg_h = color_hex(bg);
  const std::string accent_h = color_hex(ui_accent);
  const std::string muted_h = color_hex(ui_muted);
  const std::string border_h = color_hex(ui_border);
  const std::string sel_h = color_hex(selection_bg);
  const std::string mark_h = color_hex(ui_success);
  env.emplace_back("FZF_DEFAULT_OPTS",
                   "--color=fg:" + fg_h + ",bg:" + bg_h + ",hl:" + accent_h + ",fg+:" + fg_h +
                       ",bg+:" + sel_h + ",hl+:" + accent_h + ",info:" + muted_h +
                       ",border:" + border_h + ",prompt:" + accent_h + ",pointer:" + accent_h +
                       ",marker:" + mark_h + ",spinner:" + accent_h + ",header:" + muted_h);

  env.emplace_back("GCC_COLORS", "error=01;" + fg_sgr(palette[1]) + ":warning=01;" +
                                     fg_sgr(palette[3]) + ":note=01;" + fg_sgr(palette[6]) +
                                     ":caret=01;" + fg_sgr(palette[2]) + ":locus=01;" + fg_sgr(fg) +
                                     ":quote=01;" + fg_sgr(palette[5]));

  for (const auto& [k, v] : shell_overrides) {
    auto it = std::find_if(env.begin(), env.end(), [&](const auto& p) { return p.first == k; });
    if (it != env.end()) it->second = v;
    else env.emplace_back(k, v);
  }
  return env;
}

std::string Theme::export_shell(Shell shell, std::uint64_t serial, bool respect_user_env) const {
  const bool fish = shell == Shell::Fish;
  const bool zsh = shell == Shell::Zsh;
  std::ostringstream out;
  out << "# Prism theme: " << name << " (serial " << serial << ")\n";
  if (fish) {
    out << "set -gx PRISM_THEME_SERIAL " << serial << "\n";
    out << "set -gx PRISM_THEME_NAME " << fish_quote(name) << "\n";
  } else {
    out << "PRISM_THEME_SERIAL=" << serial << "\n";
    out << "PRISM_THEME_NAME=" << sh_quote(name) << "\n";
  }

  auto emit_var = [&](const std::string& var, const std::string& value) {
    const std::string own = "PRISM_THEME_OWN_" + sanitize_var(var);
    const std::string last = "PRISM_THEME_LAST_" + sanitize_var(var);
    if (fish) {
      const std::string q = fish_quote(value);
      if (!respect_user_env) {
        out << "set -gx " << var << ' ' << q << "\n";
        return;
      }
      out << "if not set -q " << var << "\n";
      out << "    set -gx " << var << ' ' << q << "\n";
      out << "    set -g " << own << " 1\n";
      out << "else if test \"$" << own << "\" = 1; and test \"$" << var << "\" = \"$" << last
          << "\"\n";
      out << "    set -gx " << var << ' ' << q << "\n";
      out << "end\n";
      out << "set -g " << last << " \"$" << var << "\"\n";
    } else {
      const std::string q = sh_quote(value);
      if (!respect_user_env) {
        out << var << '=' << q << "\n";
        out << "export " << var << "\n";
        return;
      }
      out << "if [ -z \"${" << var << "+x}\" ] || { [ \"${" << own << ":-0}\" = \"1\" ] && [ \"${"
          << var << ":-}\" = \"${" << last << ":-}\" ]; }; then\n";
      out << "  " << var << '=' << q << "\n";
      out << "  export " << var << "\n";
      out << "  " << own << "=1\n";
      out << "else\n";
      out << "  " << own << "=0\n";
      out << "fi\n";
      out << last << "=\"${" << var << ":-}\"\n";
    }
  };

  for (const auto& [k, v] : export_env()) emit_var(k, v);

  if (zsh) {
    const std::string accent = color_hex(ui_accent);
    const std::string muted = color_hex(ui_muted);
    out << "# zsh-syntax-highlighting and zsh-autosuggestions\n";
    out << "typeset -gA ZSH_HIGHLIGHT_STYLES\n";
    out << "ZSH_HIGHLIGHT_STYLES[command]='fg=" << accent << ",bold'\n";
    out << "ZSH_HIGHLIGHT_STYLES[builtin]='fg=" << color_hex(palette[6]) << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[alias]='fg=" << color_hex(palette[5]) << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[path]='fg=" << color_hex(palette[4]) << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[comment]='fg=" << muted << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[single-quoted-argument]='fg=" << color_hex(palette[3]) << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[double-quoted-argument]='fg=" << color_hex(palette[3]) << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[redirection]='fg=" << color_hex(palette[5]) << "'\n";
    out << "ZSH_HIGHLIGHT_STYLES[unknown-token]='fg=" << color_hex(palette[1]) << "'\n";
    out << "ZSH_AUTOSUGGEST_HIGHLIGHT_STYLE='fg=" << muted << "'\n";
  } else if (fish) {
    struct FishColor {
      const char* var;
      std::string value;
    };
    const std::vector<FishColor> colors = {
        {"fish_color_normal", color_hex(fg)},
        {"fish_color_command", color_hex(ui_accent)},
        {"fish_color_param", color_hex(fg)},
        {"fish_color_comment", color_hex(ui_muted)},
        {"fish_color_error", color_hex(ui_error)},
        {"fish_color_quote", color_hex(palette[3])},
        {"fish_color_redirection", color_hex(palette[5])},
        {"fish_color_autosuggestion", color_hex(ui_muted)},
        {"fish_color_operator", color_hex(palette[6])},
        {"fish_color_escape", color_hex(palette[5])},
        {"fish_color_cwd", color_hex(ui_accent)},
    };
    out << "# fish syntax highlighting colors\n";
    for (const auto& c : colors) {
      const std::string var = c.var;
      const std::string q = fish_quote(c.value);
      if (!respect_user_env) {
        out << "set -g " << var << ' ' << q << "\n";
        continue;
      }
      const std::string own = "PRISM_THEME_OWN_" + var;
      const std::string last = "PRISM_THEME_LAST_" + var;
      out << "if not set -q " << var << "\n";
      out << "    set -g " << var << ' ' << q << "\n";
      out << "    set -g " << own << " 1\n";
      out << "else if test \"$" << own << "\" = 1; and test \"$" << var << "\" = \"$" << last
          << "\"\n";
      out << "    set -g " << var << ' ' << q << "\n";
      out << "end\n";
      out << "set -g " << last << " \"$" << var << "\"\n";
    }
  }
  return out.str();
}

// ---------------------------------------------------------------------------
// Custom theme files (T5.5)
// ---------------------------------------------------------------------------

std::string custom_themes_dir() {
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  std::filesystem::path dir;
  if (xdg != nullptr && xdg[0] != '\0') {
    dir = std::filesystem::path(xdg) / "prism" / "themes";
  } else {
    const char* home = std::getenv("HOME");
    dir = std::filesystem::path(home != nullptr ? home : "") / ".config" / "prism" / "themes";
  }
  return dir.string();
}

std::vector<Theme> custom_themes() {
  std::vector<Theme> out;
  std::error_code ec;
  const std::filesystem::path dir(custom_themes_dir());
  if (!std::filesystem::is_directory(dir, ec)) return out;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec) break;
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != ".toml") continue;
    std::ifstream in(entry.path(), std::ios::binary);
    if (!in) continue;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (auto theme = Theme::from_toml(text)) out.push_back(std::move(*theme));
  }
  std::sort(out.begin(), out.end(), [](const Theme& a, const Theme& b) { return a.name < b.name; });
  return out;
}

std::optional<Theme> find_theme(std::string_view name) {
  if (name.empty() || name.find('/') != std::string_view::npos) return std::nullopt;
  // User themes in $XDG_CONFIG_HOME/prism/themes override bundled themes of
  // the same name, so saving edits to a bundled theme applies live.
  for (const auto& custom : custom_themes()) {
    if (custom.name == name) return custom;
  }
  return Theme::bundled_by_name(name);
}

// ---------------------------------------------------------------------------
// Contrast validation
// ---------------------------------------------------------------------------

double relative_luminance(vtcore::Rgb c) {
  return 0.2126 * srgb_linear(c.r) + 0.7152 * srgb_linear(c.g) + 0.0722 * srgb_linear(c.b);
}

double contrast_ratio(vtcore::Rgb a, vtcore::Rgb b) {
  const double la = relative_luminance(a);
  const double lb = relative_luminance(b);
  const double hi = std::max(la, lb);
  const double lo = std::min(la, lb);
  return (hi + 0.05) / (lo + 0.05);
}

void ensure_ui_contrast(Theme& theme) {
  auto mix_toward = [](vtcore::Rgb from, vtcore::Rgb to, double t) {
    auto mix = [t](std::uint8_t x, std::uint8_t y) {
      const double v =
          static_cast<double>(x) + (static_cast<double>(y) - static_cast<double>(x)) * t;
      return static_cast<std::uint8_t>(v + 0.5);
    };
    return vtcore::Rgb{mix(from.r, to.r), mix(from.g, to.g), mix(from.b, to.b)};
  };
  auto nudge = [&](vtcore::Rgb& color, double minimum) {
    // Moving toward fg raises contrast against bg in both directions (fg is
    // the high-contrast pole of every sane light/dark pairing). Bounded so a
    // pathological theme (fg itself too close to bg) cannot loop forever.
    for (int i = 0; i < 40 && contrast_ratio(color, theme.bg) < minimum; ++i) {
      const vtcore::Rgb next = mix_toward(color, theme.fg, 0.12);
      if (next.r == color.r && next.g == color.g && next.b == color.b) break;
      color = next;
    }
  };
  nudge(theme.ui_muted, 4.2);
  nudge(theme.ui_border, 2.0);
}

std::vector<ContrastIssue> contrast_issues(const Theme& theme) {
  std::vector<ContrastIssue> issues;
  const double fg_ratio = contrast_ratio(theme.fg, theme.bg);
  if (fg_ratio < 4.5) issues.push_back({"foreground/background", fg_ratio, 4.5});
  for (int i = 1; i <= 6; ++i) {
    const double r = contrast_ratio(theme.palette[static_cast<std::size_t>(i)], theme.bg);
    if (r < 3.0) {
      issues.push_back({"palette[" + std::to_string(i) + "]/background", r, 3.0});
    }
  }
  for (int i = 9; i <= 14; ++i) {
    const double r = contrast_ratio(theme.palette[static_cast<std::size_t>(i)], theme.bg);
    if (r < 3.0) {
      issues.push_back({"palette[" + std::to_string(i) + "]/background", r, 3.0});
    }
  }
  return issues;
}

}  // namespace prism::theme
