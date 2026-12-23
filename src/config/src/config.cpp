// SPDX-License-Identifier: MIT
#include "prism/config/config.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSaveFile>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

namespace prism::config {

namespace {

std::string fmt_double(double v) {
  char buf[64];
  const auto res = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::general, 6);
  std::string s(buf, res.ptr);
  if (s.find('.') == std::string::npos && s.find('e') == std::string::npos &&
      s.find('E') == std::string::npos) {
    s += ".0";
  }
  return s;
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

bool parse_bool_text(std::string_view s, bool& out) {
  if (s == "true" || s == "1") {
    out = true;
    return true;
  }
  if (s == "false" || s == "0") {
    out = false;
    return true;
  }
  return false;
}

bool parse_double_text(std::string_view s, double& out) {
  if (s.empty()) return false;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  const auto r = std::from_chars(first, last, out);
  return r.ec == std::errc() && r.ptr == last && std::isfinite(out);
}

bool parse_int_text(std::string_view s, int& out) {
  if (s.empty()) return false;
  long long v = 0;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  const auto r = std::from_chars(first, last, v);
  if (r.ec != std::errc() || r.ptr != last) return false;
  if (v < -2147483648LL || v > 2147483647LL) return false;
  out = static_cast<int>(v);
  return true;
}

const SchemaEntry* find_schema(const std::string& key) {
  for (const auto& e : config_schema()) {
    if (e.key == key) return &e;
  }
  return nullptr;
}

struct FieldReaders {
  std::vector<std::string>* warnings;
  std::vector<std::string>* errors;

  void unknown(const toml::table& table, const std::string& prefix,
               const std::vector<std::string>& known) {
    for (const auto& [k, v] : table) {
      (void)v;
      const std::string key(k.str());
      if (std::find(known.begin(), known.end(), key) == known.end()) {
        warnings->push_back("unknown config key: " + (prefix.empty() ? key : prefix + "." + key));
      }
    }
  }

  void read_bool(const toml::table& t, const char* key, const std::string& path, bool& out) {
    const toml::node* n = t.get(key);
    if (n == nullptr) return;
    if (!n->is_boolean()) {
      errors->push_back(path + " must be a boolean");
      return;
    }
    out = n->value<bool>().value_or(out);
  }

  void read_string(const toml::table& t, const char* key, const std::string& path, std::string& out,
                   bool non_empty = false) {
    const toml::node* n = t.get(key);
    if (n == nullptr) return;
    const auto v = n->value<std::string>();
    if (!v) {
      errors->push_back(path + " must be a string");
      return;
    }
    if (non_empty && v->empty()) {
      errors->push_back(path + " must not be empty");
      return;
    }
    out = *v;
  }

  void read_double(const toml::table& t, const char* key, const std::string& path, double& out,
                   double min, double max, bool check_range = true) {
    const toml::node* n = t.get(key);
    if (n == nullptr) return;
    double v = 0.0;
    bool ok = false;
    if (const auto d = n->value<double>()) {
      v = *d;
      ok = true;
    } else if (const auto i = n->value<std::int64_t>()) {
      v = static_cast<double>(*i);
      ok = true;
    }
    if (!ok || !std::isfinite(v)) {
      errors->push_back(path + " must be a number");
      return;
    }
    if (check_range && (v < min || v > max)) {
      std::ostringstream msg;
      msg << path << " must be between " << fmt_double(min) << " and " << fmt_double(max);
      errors->push_back(msg.str());
      return;
    }
    out = v;
  }

  void read_int(const toml::table& t, const char* key, const std::string& path, int& out, int min,
                int max) {
    const toml::node* n = t.get(key);
    if (n == nullptr) return;
    const auto v = n->value<std::int64_t>();
    if (!v) {
      errors->push_back(path + " must be an integer");
      return;
    }
    if (*v < min || *v > max) {
      errors->push_back(path + " must be between " + std::to_string(min) + " and " +
                        std::to_string(max));
      return;
    }
    out = static_cast<int>(*v);
  }
};

}  // namespace

// ---------------------------------------------------------------------------
// Defaults / schema
// ---------------------------------------------------------------------------

Config Config::defaults() {
  Config c;
  ProfileConfig def;
  def.name = "default";
  c.profiles.push_back(std::move(def));
  return c;
}

const std::vector<SchemaEntry>& config_schema() {
  static const std::vector<SchemaEntry> kSchema = {
      {"appearance.theme", "string", "Appearance", "Theme name", "prism-dark", 0, 0, false, {}},
      {"appearance.font_family",
       "string",
       "Appearance",
       "Terminal font family",
       "monospace",
       0,
       0,
       false,
       {}},
      {"appearance.font_size",
       "double",
       "Appearance",
       "Font size (logical pixels)",
       "14.0",
       6.0,
       72.0,
       true,
       {}},
      {"appearance.line_height",
       "double",
       "Appearance",
       "Line height multiplier",
       "1.15",
       0.8,
       3.0,
       true,
       {}},
      {"appearance.ligatures",
       "bool",
       "Appearance",
       "Enable programming ligatures",
       "true",
       0,
       0,
       false,
       {}},
      {"appearance.padding",
       "double",
       "Appearance",
       "Pane inner padding",
       "10.0",
       0.0,
       64.0,
       true,
       {}},
      {"appearance.opacity",
       "double",
       "Appearance",
       "Window background opacity",
       "1.0",
       0.1,
       1.0,
       true,
       {}},
      {"appearance.background_opacity",
       "double",
       "Appearance",
       "Terminal background opacity (text stays opaque)",
       "1.0",
       0.1,
       1.0,
       true,
       {}},
      {"appearance.ui_scale",
       "double",
       "Appearance",
       "Scale of the entire UI (1.0 = 100%)",
       "1.0",
       0.5,
       3.0,
       true,
       {}},
      {"appearance.blur",
       "bool",
       "Appearance",
       "Request background blur (compositor support)",
       "false",
       0,
       0,
       false,
       {}},
      {"appearance.reduce_motion",
       "bool",
       "Appearance",
       "Disable animations",
       "false",
       0,
       0,
       false,
       {}},
      {"terminal.scrollback_lines",
       "int",
       "Terminal",
       "Scrollback capacity in lines",
       "10000",
       0,
       1000000,
       true,
       {}},
      {"terminal.cursor_shape",
       "enum",
       "Terminal",
       "Cursor shape",
       "block",
       0,
       0,
       false,
       {"block", "underline", "bar"}},
      {"terminal.cursor_blink", "bool", "Terminal", "Blink cursor", "true", 0, 0, false, {}},
      {"terminal.copy_on_select",
       "bool",
       "Terminal",
       "Copy selection immediately",
       "false",
       0,
       0,
       false,
       {}},
      {"terminal.confirm_multiline_paste",
       "bool",
       "Terminal",
       "Confirm pasting multiple lines",
       "true",
       0,
       0,
       false,
       {}},
      {"terminal.bell", "bool", "Terminal", "Visual bell", "true", 0, 0, false, {}},
      {"shell.integration",
       "bool",
       "Shell",
       "Inject shell integration scripts",
       "true",
       0,
       0,
       false,
       {}},
      {"shell.respect_user_env",
       "bool",
       "Shell",
       "Do not override environment variables set by the user",
       "true",
       0,
       0,
       false,
       {}},
      {"shell.default_profile",
       "string",
       "Shell",
       "Profile used for new terminals",
       "default",
       0,
       0,
       false,
       {}},
      {"omarchy.enabled",
       "bool",
       "Appearance",
       "Follow Omarchy theme colors.toml and monospace font live",
       "false",
       0,
       0,
       false,
       {}},
  };
  return kSchema;
}

// ---------------------------------------------------------------------------
// Flat key access (schema driven; used by settings UI)
// ---------------------------------------------------------------------------

std::optional<std::string> Config::get_flat(const std::string& key) const {
  if (key == "appearance.theme") return appearance.theme;
  if (key == "appearance.font_family") return appearance.font_family;
  if (key == "appearance.font_size") return fmt_double(appearance.font_size);
  if (key == "appearance.line_height") return fmt_double(appearance.line_height);
  if (key == "appearance.ligatures") return appearance.ligatures ? "true" : "false";
  if (key == "appearance.padding") return fmt_double(appearance.padding);
  if (key == "appearance.opacity") return fmt_double(appearance.opacity);
  if (key == "appearance.background_opacity") return fmt_double(appearance.background_opacity);
  if (key == "appearance.ui_scale") return fmt_double(appearance.ui_scale);
  if (key == "appearance.blur") return appearance.blur ? "true" : "false";
  if (key == "appearance.reduce_motion") return appearance.reduce_motion ? "true" : "false";
  if (key == "terminal.scrollback_lines") return std::to_string(terminal.scrollback_lines);
  if (key == "terminal.cursor_shape") return terminal.cursor_shape;
  if (key == "terminal.cursor_blink") return terminal.cursor_blink ? "true" : "false";
  if (key == "terminal.copy_on_select") return terminal.copy_on_select ? "true" : "false";
  if (key == "terminal.confirm_multiline_paste") {
    return terminal.confirm_multiline_paste ? "true" : "false";
  }
  if (key == "terminal.bell") return terminal.bell ? "true" : "false";
  if (key == "shell.integration") return shell.integration ? "true" : "false";
  if (key == "shell.respect_user_env") return shell.respect_user_env ? "true" : "false";
  if (key == "shell.default_profile") return shell.default_profile;
  if (key == "omarchy.enabled") return omarchy.enabled ? "true" : "false";
  return std::nullopt;
}

bool Config::set_flat(const std::string& key, const std::string& value, std::string* error) {
  auto fail = [error](const std::string& msg) {
    if (error != nullptr) *error = msg;
    return false;
  };
  const SchemaEntry* entry = find_schema(key);
  if (entry == nullptr) return fail("unknown config key: " + key);

  bool b = false;
  int i = 0;
  double d = 0.0;
  if (entry->type == "bool") {
    if (!parse_bool_text(value, b)) return fail(key + " must be a boolean (true/false)");
  } else if (entry->type == "int") {
    if (!parse_int_text(value, i)) return fail(key + " must be an integer");
    if (entry->has_range && (i < entry->min || i > entry->max)) {
      return fail(key + " is out of range");
    }
  } else if (entry->type == "double") {
    if (!parse_double_text(value, d)) return fail(key + " must be a number");
    if (entry->has_range && (d < entry->min || d > entry->max)) {
      return fail(key + " is out of range");
    }
  } else if (entry->type == "enum") {
    if (std::find(entry->allowed.begin(), entry->allowed.end(), value) == entry->allowed.end()) {
      return fail(key + " must be one of the allowed values");
    }
  }
  if (entry->type == "string" && value.empty() &&
      (key == "appearance.theme" || key == "appearance.font_family" ||
       key == "shell.default_profile")) {
    return fail(key + " must not be empty");
  }
  if (key == "shell.default_profile") {
    bool found = false;
    for (const auto& p : profiles) {
      if (p.name == value) found = true;
    }
    if (!found) return fail("shell.default_profile refers to an unknown profile: " + value);
  }

  if (key == "appearance.theme") appearance.theme = value;
  else if (key == "appearance.font_family") appearance.font_family = value;
  else if (key == "appearance.font_size") appearance.font_size = d;
  else if (key == "appearance.line_height") appearance.line_height = d;
  else if (key == "appearance.ligatures") appearance.ligatures = b;
  else if (key == "appearance.padding") appearance.padding = d;
  else if (key == "appearance.opacity") appearance.opacity = d;
  else if (key == "appearance.background_opacity") appearance.background_opacity = d;
  else if (key == "appearance.ui_scale") appearance.ui_scale = d;
  else if (key == "appearance.blur") appearance.blur = b;
  else if (key == "appearance.reduce_motion") appearance.reduce_motion = b;
  else if (key == "terminal.scrollback_lines") terminal.scrollback_lines = i;
  else if (key == "terminal.cursor_shape") terminal.cursor_shape = value;
  else if (key == "terminal.cursor_blink") terminal.cursor_blink = b;
  else if (key == "terminal.copy_on_select") terminal.copy_on_select = b;
  else if (key == "terminal.confirm_multiline_paste") terminal.confirm_multiline_paste = b;
  else if (key == "terminal.bell") terminal.bell = b;
  else if (key == "shell.integration") shell.integration = b;
  else if (key == "shell.respect_user_env") shell.respect_user_env = b;
  else if (key == "shell.default_profile") shell.default_profile = value;
  else if (key == "omarchy.enabled") {
    if (value == "true") omarchy.enabled = true;
    else if (value == "false") omarchy.enabled = false;
    else {
      if (error != nullptr) *error = "omarchy.enabled must be a boolean";
      return false;
    }
  }
  if (error != nullptr) error->clear();
  return true;
}

// ---------------------------------------------------------------------------
// TOML serialization
// ---------------------------------------------------------------------------

std::string Config::to_toml() const {
  std::ostringstream out;
  out << "[appearance]\n";
  out << "theme = \"" << toml_escape(appearance.theme) << "\"\n";
  out << "font_family = \"" << toml_escape(appearance.font_family) << "\"\n";
  out << "font_size = " << fmt_double(appearance.font_size) << "\n";
  out << "line_height = " << fmt_double(appearance.line_height) << "\n";
  out << "ligatures = " << (appearance.ligatures ? "true" : "false") << "\n";
  out << "padding = " << fmt_double(appearance.padding) << "\n";
  out << "opacity = " << fmt_double(appearance.opacity) << "\n";
  out << "background_opacity = " << fmt_double(appearance.background_opacity) << "\n";
  out << "ui_scale = " << fmt_double(appearance.ui_scale) << "\n";
  out << "blur = " << (appearance.blur ? "true" : "false") << "\n";
  out << "reduce_motion = " << (appearance.reduce_motion ? "true" : "false") << "\n";

  out << "\n[terminal]\n";
  out << "scrollback_lines = " << terminal.scrollback_lines << "\n";
  out << "cursor_shape = \"" << toml_escape(terminal.cursor_shape) << "\"\n";
  out << "cursor_blink = " << (terminal.cursor_blink ? "true" : "false") << "\n";
  out << "copy_on_select = " << (terminal.copy_on_select ? "true" : "false") << "\n";
  out << "confirm_multiline_paste = " << (terminal.confirm_multiline_paste ? "true" : "false")
      << "\n";
  out << "bell = " << (terminal.bell ? "true" : "false") << "\n";

  out << "\n[shell]\n";
  out << "integration = " << (shell.integration ? "true" : "false") << "\n";
  out << "respect_user_env = " << (shell.respect_user_env ? "true" : "false") << "\n";
  out << "default_profile = \"" << toml_escape(shell.default_profile) << "\"\n";

  out << "\n[omarchy]\n";
  out << "enabled = " << (omarchy.enabled ? "true" : "false") << "\n";

  for (const auto& p : profiles) {
    out << "\n[[profiles]]\n";
    out << "name = \"" << toml_escape(p.name) << "\"\n";
    out << "shell = \"" << toml_escape(p.shell) << "\"\n";
    out << "args = [";
    for (std::size_t i = 0; i < p.args.size(); ++i) {
      if (i != 0) out << ", ";
      out << "\"" << toml_escape(p.args[i]) << "\"";
    }
    out << "]\n";
    out << "env = {";
    bool first_env = true;
    for (const auto& [k, v] : p.env) {
      if (!first_env) out << ", ";
      first_env = false;
      out << "\"" << toml_escape(k) << "\" = \"" << toml_escape(v) << "\"";
    }
    out << "}\n";
    out << "cwd = \"" << toml_escape(p.cwd) << "\"\n";
    out << "login_shell = " << (p.login_shell ? "true" : "false") << "\n";
    out << "theme = \"" << toml_escape(p.theme) << "\"\n";
    out << "font_family = \"" << toml_escape(p.font_family) << "\"\n";
    out << "font_size = " << fmt_double(p.font_size) << "\n";
  }

  if (!keybindings.empty()) {
    out << "\n[keybindings]\n";
    for (const auto& [sequence, command] : keybindings) {
      out << "\"" << toml_escape(sequence) << "\" = \"" << toml_escape(command) << "\"\n";
    }
  }
  return out.str();
}

// ---------------------------------------------------------------------------
// Parsing + validation
// ---------------------------------------------------------------------------

ConfigParseResult parse_config(std::string_view toml_text) {
  ConfigParseResult result;
  result.config = Config::defaults();
  toml::table tbl;
  try {
    tbl = toml::parse(toml_text);
  } catch (const toml::parse_error& e) {
    result.errors.push_back(std::string("TOML syntax error: ") + std::string(e.description()));
    return result;
  }
  FieldReaders rd{&result.warnings, &result.errors};
  Config& c = result.config;

  rd.unknown(tbl, "", {"appearance", "terminal", "shell", "omarchy", "profiles", "keybindings"});

  // [appearance]
  if (const toml::node* node = tbl.get("appearance")) {
    const toml::table* t = node->as_table();
    if (t == nullptr) {
      result.errors.push_back("appearance must be a table");
    } else {
      rd.read_string(*t, "theme", "appearance.theme", c.appearance.theme, true);
      rd.read_string(*t, "font_family", "appearance.font_family", c.appearance.font_family, true);
      rd.read_double(*t, "font_size", "appearance.font_size", c.appearance.font_size, 6.0, 72.0);
      rd.read_double(*t, "line_height", "appearance.line_height", c.appearance.line_height, 0.8,
                     3.0);
      rd.read_bool(*t, "ligatures", "appearance.ligatures", c.appearance.ligatures);
      rd.read_double(*t, "padding", "appearance.padding", c.appearance.padding, 0.0, 64.0);
      rd.read_double(*t, "opacity", "appearance.opacity", c.appearance.opacity, 0.1, 1.0);
      rd.read_double(*t, "background_opacity", "appearance.background_opacity",
                     c.appearance.background_opacity, 0.1, 1.0);
      rd.read_double(*t, "ui_scale", "appearance.ui_scale", c.appearance.ui_scale, 0.5, 3.0);
      rd.read_bool(*t, "blur", "appearance.blur", c.appearance.blur);
      rd.read_bool(*t, "reduce_motion", "appearance.reduce_motion", c.appearance.reduce_motion);
      rd.unknown(*t, "appearance",
                 {"theme", "font_family", "font_size", "line_height", "ligatures", "padding",
                  "opacity", "background_opacity", "ui_scale", "blur", "reduce_motion"});
    }
  }

  // [terminal]
  if (const toml::node* node = tbl.get("terminal")) {
    const toml::table* t = node->as_table();
    if (t == nullptr) {
      result.errors.push_back("terminal must be a table");
    } else {
      rd.read_int(*t, "scrollback_lines", "terminal.scrollback_lines", c.terminal.scrollback_lines,
                  0, 1000000);
      rd.read_string(*t, "cursor_shape", "terminal.cursor_shape", c.terminal.cursor_shape, true);
      if (c.terminal.cursor_shape != "block" && c.terminal.cursor_shape != "underline" &&
          c.terminal.cursor_shape != "bar") {
        result.errors.push_back("terminal.cursor_shape must be one of: block, underline, bar");
      }
      rd.read_bool(*t, "cursor_blink", "terminal.cursor_blink", c.terminal.cursor_blink);
      rd.read_bool(*t, "copy_on_select", "terminal.copy_on_select", c.terminal.copy_on_select);
      rd.read_bool(*t, "confirm_multiline_paste", "terminal.confirm_multiline_paste",
                   c.terminal.confirm_multiline_paste);
      rd.read_bool(*t, "bell", "terminal.bell", c.terminal.bell);
      rd.unknown(*t, "terminal",
                 {"scrollback_lines", "cursor_shape", "cursor_blink", "copy_on_select",
                  "confirm_multiline_paste", "bell"});
    }
  }

  // [shell]
  if (const toml::node* node = tbl.get("shell")) {
    const toml::table* t = node->as_table();
    if (t == nullptr) {
      result.errors.push_back("shell must be a table");
    } else {
      rd.read_bool(*t, "integration", "shell.integration", c.shell.integration);
      rd.read_bool(*t, "respect_user_env", "shell.respect_user_env", c.shell.respect_user_env);
      rd.read_string(*t, "default_profile", "shell.default_profile", c.shell.default_profile, true);
      rd.unknown(*t, "shell", {"integration", "respect_user_env", "default_profile"});
    }
  }

  // [omarchy]
  if (const toml::node* node = tbl.get("omarchy")) {
    const toml::table* t = node->as_table();
    if (t == nullptr) {
      result.errors.push_back("omarchy must be a table");
    } else {
      rd.read_bool(*t, "enabled", "omarchy.enabled", c.omarchy.enabled);
      rd.unknown(*t, "omarchy", {"enabled"});
    }
  }

  // [[profiles]]
  if (const toml::node* node = tbl.get("profiles")) {
    const toml::array* arr = node->as_array();
    if (arr == nullptr) {
      result.errors.push_back("profiles must be an array of tables ([[profiles]])");
    } else {
      std::vector<ProfileConfig> profiles;
      std::set<std::string> seen_names;
      for (const auto& elem : *arr) {
        const toml::table* pt = elem.as_table();
        if (pt == nullptr) {
          result.errors.push_back("each profile must be a table");
          continue;
        }
        ProfileConfig p;
        rd.read_string(*pt, "name", "profiles.name", p.name, true);
        const std::string prefix = "profiles." + (p.name.empty() ? "?" : p.name);
        rd.read_string(*pt, "shell", prefix + ".shell", p.shell);
        rd.read_string(*pt, "cwd", prefix + ".cwd", p.cwd);
        rd.read_bool(*pt, "login_shell", prefix + ".login_shell", p.login_shell);
        rd.read_string(*pt, "theme", prefix + ".theme", p.theme);
        rd.read_string(*pt, "font_family", prefix + ".font_family", p.font_family);
        rd.read_double(*pt, "font_size", prefix + ".font_size", p.font_size, 6.0, 72.0, false);
        if (p.font_size != 0.0 && (p.font_size < 6.0 || p.font_size > 72.0)) {
          result.errors.push_back(prefix + ".font_size must be 0 or between 6 and 72");
        }
        if (const toml::node* args_node = pt->get("args")) {
          const toml::array* arr2 = args_node->as_array();
          if (arr2 == nullptr) {
            result.errors.push_back(prefix + ".args must be an array of strings");
          } else {
            for (const auto& a : *arr2) {
              const auto s = a.value<std::string>();
              if (!s) {
                result.errors.push_back(prefix + ".args must contain only strings");
                break;
              }
              p.args.push_back(*s);
            }
          }
        }
        if (const toml::node* env_node = pt->get("env")) {
          const toml::table* env = env_node->as_table();
          if (env == nullptr) {
            result.errors.push_back(prefix + ".env must be a table of NAME = \"value\"");
          } else {
            for (const auto& [k, v] : *env) {
              const auto s = v.value<std::string>();
              if (!s) {
                result.errors.push_back(prefix + ".env." + std::string(k.str()) +
                                        " must be a string");
                continue;
              }
              p.env.emplace_back(std::string(k.str()), *s);
            }
          }
        }
        rd.unknown(*pt, prefix,
                   {"name", "shell", "args", "env", "cwd", "login_shell", "theme", "font_family",
                    "font_size"});
        if (!p.name.empty()) {
          if (!seen_names.insert(p.name).second) {
            result.errors.push_back("duplicate profile name: " + p.name);
          }
        }
        profiles.push_back(std::move(p));
      }
      if (profiles.empty()) {
        result.errors.push_back("profiles must contain at least one profile");
      } else {
        c.profiles = std::move(profiles);
      }
    }
  }
  bool default_found = false;
  for (const auto& p : c.profiles) {
    if (p.name == c.shell.default_profile) default_found = true;
  }
  if (!default_found) {
    result.errors.push_back("shell.default_profile refers to an unknown profile: " +
                            c.shell.default_profile);
  }

  // [keybindings]
  if (const toml::node* node = tbl.get("keybindings")) {
    const toml::table* t = node->as_table();
    if (t == nullptr) {
      result.errors.push_back("keybindings must be a table of \"sequence\" = \"command\"");
    } else {
      std::set<std::string> builtin_ids;
      for (const auto& cmd : Keybindings::builtin_commands()) builtin_ids.insert(cmd.id);
      Keybindings user_kb;
      std::vector<std::string> user_sequences;
      for (const auto& [k, v] : *t) {
        const std::string seq = std::string(k.str());
        const auto cmd = v.value<std::string>();
        if (!cmd || cmd->empty()) {
          result.errors.push_back("keybindings." + seq + " must be a non-empty command string");
          continue;
        }
        auto parsed = KeySequence::parse(seq);
        if (!parsed) {
          result.errors.push_back("keybindings: invalid key sequence '" + seq + "'");
          continue;
        }
        std::string conflict;
        if (!user_kb.bind(*parsed, *cmd, false, &conflict)) {
          result.errors.push_back("keybindings: '" + seq + "' conflicts with command '" + conflict +
                                  "'");
          continue;
        }
        if (builtin_ids.count(*cmd) == 0) {
          result.warnings.push_back("keybindings: unknown command '" + *cmd + "' for '" + seq +
                                    "'");
        }
        c.keybindings[seq] = *cmd;
      }
    }
  }
  return result;
}

Keybindings build_keybindings(const Config& config, std::vector<std::string>* warnings) {
  Keybindings kb = Keybindings::withDefaults();
  for (const auto& [seq_text, command] : config.keybindings) {
    auto seq = KeySequence::parse(seq_text);
    if (!seq) {
      if (warnings != nullptr) warnings->push_back("invalid key sequence: " + seq_text);
      continue;
    }
    std::string conflict;
    if (!kb.bind(*seq, command, true, &conflict) && warnings != nullptr) {
      warnings->push_back("keybinding '" + seq_text + "' could not be applied");
    }
  }
  return kb;
}

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------

QString default_config_path() {
  QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
  if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
  return base + QStringLiteral("/prism/prism.toml");
}

bool save_config_file(const QString& path, const Config& config, QString* error) {
  const QFileInfo info(path);
  if (!QDir().mkpath(info.absolutePath())) {
    if (error != nullptr) *error = QStringLiteral("cannot create config directory");
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    if (error != nullptr) *error = file.errorString();
    return false;
  }
  const std::string toml = config.to_toml();
  const qint64 n = static_cast<qint64>(toml.size());
  if (file.write(toml.data(), n) != n) {
    if (error != nullptr) *error = file.errorString();
    file.cancelWriting();
    return false;
  }
  if (!file.commit()) {
    if (error != nullptr) *error = file.errorString();
    return false;
  }
  return true;
}

std::optional<ConfigParseResult> load_config_file(const QString& path, bool missing_is_default,
                                                  QString* error) {
  QFile file(path);
  if (!file.exists()) {
    if (!missing_is_default) {
      if (error != nullptr) *error = QStringLiteral("config file does not exist");
      return std::nullopt;
    }
    ConfigParseResult result;
    result.config = Config::defaults();
    return result;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    if (error != nullptr) *error = file.errorString();
    return std::nullopt;
  }
  const QByteArray data = file.readAll();
  return parse_config(std::string_view(data.constData(), static_cast<std::size_t>(data.size())));
}

// ---------------------------------------------------------------------------
// ConfigStore
// ---------------------------------------------------------------------------

ConfigStore::ConfigStore(QObject* parent) : QObject(parent) {
  config_ = Config::defaults();
  path_ = default_config_path();
  watcher_ = new QFileSystemWatcher(this);
  debounce_ = new QTimer(this);
  debounce_->setSingleShot(true);
  connect(watcher_, &QFileSystemWatcher::fileChanged, this, [this]() { onFileChanged(); });
  connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() { onFileChanged(); });
  connect(debounce_, &QTimer::timeout, this, [this]() { (void)reload(); });
}

ConfigStore::~ConfigStore() = default;

QStringList ConfigStore::warningList() const {
  QStringList out;
  for (const auto& w : warnings_) out << QString::fromStdString(w);
  return out;
}
QStringList ConfigStore::errorList() const {
  QStringList out;
  for (const auto& e : errors_) out << QString::fromStdString(e);
  return out;
}

void ConfigStore::startWatching() {
  for (const QString& f : watcher_->files()) watcher_->removePath(f);
  for (const QString& d : watcher_->directories()) watcher_->removePath(d);
  if (!watch_enabled_ || path_.isEmpty()) return;
  if (QFileInfo::exists(path_)) watcher_->addPath(path_);
  const QString dir = QFileInfo(path_).absolutePath();
  if (QDir(dir).exists()) watcher_->addPath(dir);
}

void ConfigStore::setWatchEnabled(bool enabled) {
  watch_enabled_ = enabled;
  if (enabled) startWatching();
  else startWatching();
}

void ConfigStore::onFileChanged() { debounce_->start(debounce_ms_); }

bool ConfigStore::applyParseResult(const ConfigParseResult& result, bool from_disk) {
  if (!result.ok()) {
    warnings_ = result.warnings;
    errors_ = result.errors;
    emit configErrorsChanged();
    return false;
  }
  config_ = result.config;
  warnings_ = result.warnings;
  errors_.clear();
  if (from_disk) startWatching();
  emit configChanged();
  emit configErrorsChanged();
  return true;
}

bool ConfigStore::loadFile(const QString& path) {
  const QString target = path.isEmpty() ? default_config_path() : path;
  const QString abs = QFileInfo(target).absoluteFilePath();
  const bool path_changed = abs != path_;
  path_ = abs;
  if (path_changed) emit pathChanged();
  QString err;
  const auto result = load_config_file(path_, true, &err);
  if (!result) {
    errors_.clear();
    errors_.push_back(err.toStdString());
    emit configErrorsChanged();
    startWatching();
    return false;
  }
  return applyParseResult(*result, true);
}

bool ConfigStore::loadText(const std::string& toml, const QString& fake_path) {
  if (!fake_path.isEmpty()) {
    const QString abs = QFileInfo(fake_path).absoluteFilePath();
    if (abs != path_) {
      path_ = abs;
      emit pathChanged();
    }
  }
  const ConfigParseResult result = parse_config(toml);
  return applyParseResult(result, false);
}

bool ConfigStore::reload() {
  if (path_.isEmpty()) return false;
  if (!QFileInfo::exists(path_)) {
    // File removed externally: fall back to defaults and keep watching the
    // directory for re-creation.
    ConfigParseResult result;
    result.config = Config::defaults();
    return applyParseResult(result, true);
  }
  QFile file(path_);
  if (!file.open(QIODevice::ReadOnly)) {
    errors_.clear();
    errors_.push_back(file.errorString().toStdString());
    emit configErrorsChanged();
    return false;
  }
  const QByteArray data = file.readAll();
  const ConfigParseResult result =
      parse_config(std::string_view(data.constData(), static_cast<std::size_t>(data.size())));
  return applyParseResult(result, true);
}

bool ConfigStore::saveFile(const QString& path, const Config& config) {
  QString err;
  if (!save_config_file(path, config, &err)) {
    errors_.clear();
    errors_.push_back(err.toStdString());
    emit configErrorsChanged();
    return false;
  }
  const QString abs = QFileInfo(path).absoluteFilePath();
  if (abs != path_) {
    path_ = abs;
    emit pathChanged();
  }
  config_ = config;
  warnings_.clear();
  errors_.clear();
  startWatching();
  emit configChanged();
  emit configErrorsChanged();
  return true;
}

bool ConfigStore::save() { return saveFile(path_, config_); }

bool ConfigStore::setKey(const std::string& key, const std::string& value, QString* error) {
  if (error != nullptr) error->clear();
  Config next = config_;
  std::string err;
  if (!next.set_flat(key, value, &err)) {
    if (error != nullptr) *error = QString::fromStdString(err);
    return false;
  }
  QString save_error;
  if (!path_.isEmpty() && !save_config_file(path_, next, &save_error)) {
    if (error != nullptr) *error = save_error;
    return false;
  }
  config_ = next;
  if (error != nullptr) error->clear();
  startWatching();
  emit configChanged();
  return true;
}

}  // namespace prism::config
