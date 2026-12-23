// SPDX-License-Identifier: MIT
// Prism theme — importers for Alacritty TOML, kitty conf, iTerm2 .itermcolors
// and base16 YAML (T5.3).
#include "prism/theme/theme.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <toml++/toml.hpp>

namespace prism::theme::import {

namespace {

vtcore::Rgb blend(vtcore::Rgb a, vtcore::Rgb b, double t) {
  auto mix = [t](std::uint8_t x, std::uint8_t y) {
    const double v = static_cast<double>(x) * t + static_cast<double>(y) * (1.0 - t);
    return static_cast<std::uint8_t>(v + 0.5);
  };
  return vtcore::Rgb{mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}

void derive_ui(Theme& t) {
  t.ui_bg = t.bg;
  t.ui_fg = t.fg;
  t.ui_muted = blend(t.fg, t.bg, 0.52);
  t.ui_border = blend(t.fg, t.bg, 0.80);
  t.ui_accent = t.palette[4];
  t.ui_error = t.palette[1];
  t.ui_warning = t.palette[3];
  t.ui_success = t.palette[2];
  ensure_ui_contrast(t);
}

std::string trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
    s.remove_prefix(1);
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
    s.remove_suffix(1);
  }
  return std::string(s);
}

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

}  // namespace

std::optional<Theme> alacritty(std::string_view toml_text, std::string* error) {
  auto fail = [error](const std::string& msg) -> std::optional<Theme> {
    if (error != nullptr) *error = msg;
    return std::nullopt;
  };
  toml::table tbl;
  try {
    tbl = toml::parse(toml_text);
  } catch (const toml::parse_error& e) {
    return fail(std::string("Alacritty TOML parse error: ") + std::string(e.description()));
  }
  const auto* colors = tbl.get("colors");
  if (colors == nullptr || colors->as_table() == nullptr) {
    return fail("missing [colors] table");
  }
  const toml::table& c = *colors->as_table();
  Theme t = Theme::default_dark();
  t.name = "alacritty";
  t.light = false;
  t.shell_overrides.clear();
  bool any = false;

  auto read_color = [&](const toml::table* tab, const char* key, vtcore::Rgb& out) -> bool {
    if (tab == nullptr) return true;
    const toml::node* node = tab->get(key);
    if (node == nullptr) return true;
    const auto s = node->value<std::string>();
    const auto parsed = s ? parse_color(*s) : std::nullopt;
    if (!parsed) {
      fail(std::string("invalid color for ") + key);
      return false;
    }
    out = *parsed;
    any = true;
    return true;
  };

  if (const toml::node* primary = c.get("primary");
      primary != nullptr && primary->as_table() != nullptr) {
    const toml::table& p = *primary->as_table();
    if (!read_color(&p, "foreground", t.fg)) return std::nullopt;
    if (!read_color(&p, "background", t.bg)) return std::nullopt;
  }
  if (const toml::node* cursor = c.get("cursor");
      cursor != nullptr && cursor->as_table() != nullptr) {
    const toml::table& cur = *cursor->as_table();
    if (!read_color(&cur, "cursor", t.cursor)) return std::nullopt;
    if (!read_color(&cur, "text", t.selection_fg)) return std::nullopt;
  }
  if (const toml::node* sel = c.get("selection"); sel != nullptr && sel->as_table() != nullptr) {
    const toml::table& s = *sel->as_table();
    if (!read_color(&s, "background", t.selection_bg)) return std::nullopt;
    if (!read_color(&s, "text", t.selection_fg)) return std::nullopt;
  }
  static const char* kNames[8] = {"black", "red",     "green", "yellow",
                                  "blue",  "magenta", "cyan",  "white"};
  for (const auto& [table_name, base] :
       std::array<std::pair<const char*, std::size_t>, 2>{{{"normal", 0}, {"bright", 8}}}) {
    const toml::node* node = c.get(table_name);
    if (node == nullptr || node->as_table() == nullptr) continue;
    const toml::table& tab = *node->as_table();
    for (std::size_t i = 0; i < 8; ++i) {
      if (!read_color(&tab, kNames[i], t.palette[base + i])) return std::nullopt;
    }
  }
  if (!any) return fail("no Alacritty colors found");
  derive_ui(t);
  if (error != nullptr) error->clear();
  return t;
}

std::optional<Theme> kitty(std::string_view conf, std::string* error) {
  auto fail = [error](const std::string& msg) -> std::optional<Theme> {
    if (error != nullptr) *error = msg;
    return std::nullopt;
  };
  Theme t = Theme::default_dark();
  t.name = "kitty";
  t.light = false;
  t.shell_overrides.clear();
  bool any = false;

  std::string_view rest = conf;
  int line_no = 0;
  while (!rest.empty()) {
    ++line_no;
    const auto nl = rest.find('\n');
    std::string line = trim(rest.substr(0, nl == std::string_view::npos ? rest.size() : nl));
    rest = nl == std::string_view::npos ? std::string_view{} : rest.substr(nl + 1);
    if (line.empty() || line[0] == '#') continue;
    // key value (value may be quoted)
    const auto sp = line.find_first_of(" \t");
    if (sp == std::string::npos) continue;
    const std::string key = line.substr(0, sp);
    std::string value = trim(line.substr(sp + 1));
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
        value.back() == value.front()) {
      value = value.substr(1, value.size() - 2);
    }
    vtcore::Rgb* target = nullptr;
    if (key == "background") target = &t.bg;
    else if (key == "foreground") target = &t.fg;
    else if (key == "cursor") target = &t.cursor;
    else if (key == "selection_background") target = &t.selection_bg;
    else if (key == "selection_foreground") target = &t.selection_fg;
    else if (key.size() > 5 && key.compare(0, 5, "color") == 0) {
      int idx = -1;
      for (std::size_t i = 5; i < key.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(key[i])) == 0) {
          idx = -1;
          break;
        }
        idx = (idx < 0 ? 0 : idx * 10) + (key[i] - '0');
      }
      if (idx >= 0 && idx < 16) target = &t.palette[static_cast<std::size_t>(idx)];
    }
    if (target == nullptr) continue;
    const auto parsed = parse_color(value);
    if (!parsed) {
      return fail("invalid color for " + key + " on line " + std::to_string(line_no));
    }
    *target = *parsed;
    any = true;
  }
  if (!any) return fail("no kitty colors found");
  derive_ui(t);
  if (error != nullptr) error->clear();
  return t;
}

namespace {

bool parse_plist_real(const std::string& xml, std::size_t from, std::size_t to,
                      const std::string& key, double& out) {
  const std::string needle = "<key>" + key + "</key>";
  const std::size_t pos = xml.find(needle, from);
  if (pos == std::string::npos || pos >= to) return false;
  std::size_t p = pos + needle.size();
  auto skip_ws = [&]() {
    while (p < to && std::isspace(static_cast<unsigned char>(xml[p])) != 0) ++p;
  };
  skip_ws();
  std::string tag;
  if (xml.compare(p, 6, "<real>") == 0) tag = "<real>";
  else if (xml.compare(p, 9, "<integer>") == 0) tag = "<integer>";
  else return false;
  p += tag.size();
  const std::size_t end = xml.find('<', p);
  if (end == std::string::npos || end > to) return false;
  const std::string num = trim(std::string_view(xml).substr(p, end - p));
  double v = 0.0;  // from_chars: strtod would expect a comma in some locales
  if (std::from_chars(num.data(), num.data() + num.size(), v).ec != std::errc{}) return false;
  out = v;
  return true;
}

vtcore::Rgb component_to_rgb(double r, double g, double b) {
  auto c = [](double v) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(v * 255.0), 0L, 255L));
  };
  return vtcore::Rgb{c(r), c(g), c(b)};
}

}  // namespace

std::optional<Theme> itermcolors(std::string_view xml_view, std::string* error) {
  auto fail = [error](const std::string& msg) -> std::optional<Theme> {
    if (error != nullptr) *error = msg;
    return std::nullopt;
  };
  const std::string xml(xml_view);
  if (xml.find("<plist") == std::string::npos) return fail("not a plist XML document");

  std::map<std::string, vtcore::Rgb> colors;
  std::size_t pos = 0;
  while ((pos = xml.find("<key>", pos)) != std::string::npos) {
    const std::size_t key_end = xml.find("</key>", pos);
    if (key_end == std::string::npos) break;
    const std::string name = xml.substr(pos + 5, key_end - (pos + 5));
    std::size_t after = key_end + 6;
    while (after < xml.size() && std::isspace(static_cast<unsigned char>(xml[after])) != 0) {
      ++after;
    }
    if (xml.compare(after, 6, "<dict>") != 0) {
      pos = key_end + 6;
      continue;
    }
    const std::size_t dict_end = xml.find("</dict>", after);
    if (dict_end == std::string::npos) return fail("unterminated <dict> in iTerm2 plist");
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    if (parse_plist_real(xml, after, dict_end, "Red Component", r) &&
        parse_plist_real(xml, after, dict_end, "Green Component", g) &&
        parse_plist_real(xml, after, dict_end, "Blue Component", b)) {
      colors[name] = component_to_rgb(r, g, b);
    }
    pos = dict_end + 7;
  }
  if (colors.empty()) return fail("no color entries found in iTerm2 plist");

  Theme t = Theme::default_dark();
  t.name = "iterm2";
  t.light = false;
  t.shell_overrides.clear();
  bool recognized = false;
  auto get = [&](const std::string& key, vtcore::Rgb& out) {
    const auto it = colors.find(key);
    if (it == colors.end()) return;
    out = it->second;
    recognized = true;
  };
  get("Foreground Color", t.fg);
  get("Background Color", t.bg);
  get("Cursor Color", t.cursor);
  get("Selection Color", t.selection_bg);
  get("Selected Text Color", t.selection_fg);
  for (int i = 0; i < 16; ++i) {
    get("Ansi " + std::to_string(i) + " Color", t.palette[static_cast<std::size_t>(i)]);
  }
  if (!recognized) return fail("no recognized iTerm2 color keys");
  derive_ui(t);
  if (error != nullptr) error->clear();
  return t;
}

std::optional<Theme> base16_yaml(std::string_view yaml, std::string* error) {
  auto fail = [error](const std::string& msg) -> std::optional<Theme> {
    if (error != nullptr) *error = msg;
    return std::nullopt;
  };
  std::array<std::optional<vtcore::Rgb>, 16> base;
  std::string scheme;
  std::string_view rest = yaml;
  while (!rest.empty()) {
    const auto nl = rest.find('\n');
    const std::string line = trim(rest.substr(0, nl == std::string_view::npos ? rest.size() : nl));
    rest = nl == std::string_view::npos ? std::string_view{} : rest.substr(nl + 1);
    if (line.empty() || line[0] == '#' || line == "---") continue;
    const auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string key = lower(trim(line.substr(0, colon)));
    std::string value = trim(line.substr(colon + 1));
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
        value.back() == value.front()) {
      value = value.substr(1, value.size() - 2);
    }
    if (key == "scheme" || key == "name") {
      if (scheme.empty()) scheme = value;
      continue;
    }
    if (key.size() == 6 && key.compare(0, 4, "base") == 0) {
      int hi = 0;
      int lo = 0;
      const char a = key[4];
      const char b = key[5];
      auto hexv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
      };
      hi = hexv(a);
      lo = hexv(b);
      if (hi < 0 || lo < 0) continue;
      const int idx = hi * 16 + lo;
      const auto parsed = parse_color(value.find('#') == 0 ? value : "#" + value);
      if (!parsed) return fail("invalid color for " + key + ": " + value);
      base[static_cast<std::size_t>(idx)] = *parsed;
    }
  }
  for (std::size_t i = 0; i < 16; ++i) {
    if (!base[i])
      return fail("missing base" + std::string(i < 10 ? "0" : "") +
                  (i < 10 ? std::to_string(i) : std::string(1, static_cast<char>('a' + (i - 10)))));
  }
  Theme t = Theme::default_dark();
  t.name = scheme.empty() ? "base16" : scheme;
  t.shell_overrides.clear();
  const auto b = [&](int i) { return *base[static_cast<std::size_t>(i)]; };
  t.bg = b(0);
  t.fg = b(5);
  t.cursor = b(5);
  t.selection_bg = b(2);
  t.selection_fg = b(5);
  t.palette = {b(0), b(8), b(0xB), b(0xA), b(0xD), b(0xE), b(0xC), b(5),
               b(3), b(8), b(0xB), b(0xA), b(0xD), b(0xF), b(0xC), b(7)};
  t.light = relative_luminance(t.bg) > relative_luminance(t.fg);
  derive_ui(t);
  if (error != nullptr) error->clear();
  return t;
}

std::optional<Theme> omarchy(std::string_view colors_toml, std::string* error) {
  auto fail = [error](const std::string& msg) -> std::optional<Theme> {
    if (error != nullptr) *error = msg;
    return std::nullopt;
  };
  toml::table tbl;
  try {
    tbl = toml::parse(colors_toml);
  } catch (const toml::parse_error& e) {
    return fail(std::string("Omarchy colors.toml parse error: ") + std::string(e.description()));
  }
  auto read_color = [&](const char* key) -> std::optional<vtcore::Rgb> {
    const toml::node* node = tbl.get(key);
    if (node == nullptr) return std::nullopt;
    const auto text = node->value<std::string>();
    if (!text) {
      if (error != nullptr)
        *error = std::string("Omarchy colors.toml: ") + key + " must be a string";
      return std::nullopt;
    }
    const auto parsed = parse_color(*text);
    if (!parsed) {
      if (error != nullptr)
        *error = std::string("Omarchy colors.toml: invalid color for ") + key + ": " + *text;
      return std::nullopt;
    }
    return parsed;
  };
  // Parse every color up-front so malformed values always fail consistently.
  const std::vector<const char*> keys = {"background",
                                         "foreground",
                                         "bright_foreground",
                                         "dark_background",
                                         "dark_foreground",
                                         "lighter_background",
                                         "selection",
                                         "accent",
                                         "muted",
                                         "red",
                                         "green",
                                         "yellow",
                                         "blue",
                                         "magenta",
                                         "cyan",
                                         "bright_red",
                                         "bright_green",
                                         "bright_yellow",
                                         "bright_blue",
                                         "bright_magenta",
                                         "bright_cyan"};
  std::map<std::string, vtcore::Rgb> colors;
  for (const char* key : keys) {
    const bool present = tbl.get(key) != nullptr;
    const auto parsed = read_color(key);
    if (present) {
      if (!parsed) return std::nullopt;
      colors[key] = *parsed;
    }
  }
  if (!colors.count("background") || !colors.count("foreground")) {
    return fail("Omarchy colors.toml: missing required background/foreground");
  }
  Theme t = Theme::default_dark();
  t.name = "omarchy";
  t.shell_overrides.clear();
  t.bg = colors["background"];
  t.fg = colors["foreground"];
  auto get = [&](const char* key) -> std::optional<vtcore::Rgb> {
    const auto it = colors.find(key);
    if (it == colors.end()) return std::nullopt;
    return it->second;
  };
  t.cursor = get("bright_foreground").value_or(t.fg);
  t.selection_bg = get("selection").value_or(blend(t.fg, t.bg, 0.3));
  t.selection_fg = get("bright_foreground").value_or(t.fg);
  const auto fallback = Theme::default_dark();
  auto pal = [&](int idx, const char* key) -> vtcore::Rgb {
    if (auto c = get(key)) return *c;
    return fallback.palette[static_cast<std::size_t>(idx)];
  };
  t.palette = {t.bg,
               pal(1, "red"),
               pal(2, "green"),
               pal(3, "yellow"),
               pal(4, "blue"),
               pal(5, "magenta"),
               pal(6, "cyan"),
               t.fg,
               get("muted").value_or(get("dark_foreground").value_or(fallback.palette[8])),
               pal(9, "bright_red"),
               pal(10, "bright_green"),
               pal(11, "bright_yellow"),
               pal(12, "bright_blue"),
               pal(13, "bright_magenta"),
               pal(14, "bright_cyan"),
               get("bright_foreground").value_or(t.fg)};
  if (const toml::node* mode = tbl.get("mode"); mode != nullptr) {
    if (const auto text = mode->value<std::string>()) {
      t.light = lower(*text) == "light";
    } else {
      return fail("Omarchy colors.toml: mode must be a string");
    }
  } else {
    t.light = relative_luminance(t.bg) > relative_luminance(t.fg);
  }
  t.ui_bg = t.bg;
  t.ui_fg = t.fg;
  t.ui_muted = get("muted").value_or(blend(t.fg, t.bg, 0.52));
  t.ui_border = get("lighter_background").value_or(blend(t.fg, t.bg, 0.80));
  t.ui_accent = get("accent").value_or(t.palette[4]);
  t.ui_error = t.palette[1];
  t.ui_warning = t.palette[3];
  t.ui_success = t.palette[2];
  // Omarchy's muted/lighter_background are background shades, not text/border
  // tokens (~1.2–2:1 against bg): lift them to legible contrast (see
  // ensure_ui_contrast) instead of inheriting the wash-out.
  ensure_ui_contrast(t);
  if (error != nullptr) error->clear();
  return t;
}

}  // namespace prism::theme::import
