// SPDX-License-Identifier: MIT
#include "prism/config/keybindings.hpp"

#include <algorithm>
#include <cctype>
#include <tuple>

namespace prism::config {

namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::vector<std::string> split_ws(std::string_view s) {
  std::vector<std::string> out;
  std::size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    if (i >= s.size()) break;
    const std::size_t start = i;
    while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    out.emplace_back(s.substr(start, i - start));
  }
  return out;
}

std::optional<std::string> canonical_key(std::string_view token) {
  if (token.empty()) return std::nullopt;
  if (token.size() == 1) {
    const unsigned char c = static_cast<unsigned char>(token[0]);
    if (std::isalpha(c) != 0) {
      return std::string(1, static_cast<char>(std::toupper(c)));
    }
    if (std::isdigit(c) != 0) return std::string(token);
    switch (token[0]) {
      case '+': return std::string("Plus");
      case '-': return std::string("Minus");
      case ',': return std::string("Comma");
      case '.': return std::string("Period");
      case '/': return std::string("Slash");
      case '\\': return std::string("Backslash");
      case ';': return std::string("Semicolon");
      case '\'': return std::string("Quote");
      case '`': return std::string("Backquote");
      case '[': return std::string("BracketLeft");
      case ']': return std::string("BracketRight");
      case '=': return std::string("Equal");
      default: return std::nullopt;
    }
  }
  const std::string lo = lower(token);
  if (lo.size() >= 2 && lo[0] == 'f') {
    // F1..F24
    int n = 0;
    bool ok = true;
    for (std::size_t i = 1; i < lo.size(); ++i) {
      if (lo[i] < '0' || lo[i] > '9') {
        ok = false;
        break;
      }
      n = n * 10 + (lo[i] - '0');
    }
    if (ok && n >= 1 && n <= 24) return "F" + std::to_string(n);
  }
  static const std::pair<const char*, const char*> names[] = {
      {"tab", "Tab"},
      {"enter", "Enter"},
      {"return", "Enter"},
      {"escape", "Escape"},
      {"esc", "Escape"},
      {"space", "Space"},
      {"backspace", "Backspace"},
      {"delete", "Delete"},
      {"del", "Delete"},
      {"insert", "Insert"},
      {"ins", "Insert"},
      {"home", "Home"},
      {"end", "End"},
      {"pageup", "PageUp"},
      {"pgup", "PageUp"},
      {"pagedown", "PageDown"},
      {"pgdown", "PageDown"},
      {"up", "Up"},
      {"down", "Down"},
      {"left", "Left"},
      {"right", "Right"},
      {"plus", "Plus"},
      {"minus", "Minus"},
      {"comma", "Comma"},
      {"period", "Period"},
      {"slash", "Slash"},
      {"backslash", "Backslash"},
      {"semicolon", "Semicolon"},
      {"quote", "Quote"},
      {"backquote", "Backquote"},
      {"bracketleft", "BracketLeft"},
      {"bracketright", "BracketRight"},
      {"equal", "Equal"},
  };
  for (const auto& [name, canonical] : names) {
    if (lo == name) return std::string(canonical);
  }
  return std::nullopt;
}

}  // namespace

bool operator<(const KeyChord& a, const KeyChord& b) {
  return std::tie(a.ctrl, a.alt, a.shift, a.meta, a.key) <
         std::tie(b.ctrl, b.alt, b.shift, b.meta, b.key);
}

std::optional<KeyChord> KeyChord::parse(std::string_view text) {
  const auto parts = split_ws(text);
  if (parts.empty()) return std::nullopt;
  // A chord is split on '+' (no whitespace allowed inside).
  const std::string& token = parts[0];
  if (parts.size() != 1) {
    // Allow a trailing empty part caused by "Ctrl++" style is not supported;
    // use "Ctrl+Plus".
    return std::nullopt;
  }
  std::vector<std::string> segs;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= token.size(); ++i) {
    if (i == token.size() || token[i] == '+') {
      segs.push_back(token.substr(start, i - start));
      start = i + 1;
    }
  }
  if (segs.empty() || segs.back().empty()) return std::nullopt;
  KeyChord chord;
  for (std::size_t i = 0; i + 1 < segs.size(); ++i) {
    const std::string mod = lower(segs[i]);
    if (mod == "ctrl" || mod == "control") chord.ctrl = true;
    else if (mod == "alt" || mod == "option") chord.alt = true;
    else if (mod == "shift") chord.shift = true;
    else if (mod == "meta" || mod == "super" || mod == "win" || mod == "cmd") chord.meta = true;
    else return std::nullopt;
  }
  const auto key = canonical_key(segs.back());
  if (!key) return std::nullopt;
  chord.key = *key;
  return chord;
}

std::string KeyChord::to_string() const {
  std::string out;
  if (ctrl) out += "Ctrl+";
  if (alt) out += "Alt+";
  if (shift) out += "Shift+";
  if (meta) out += "Meta+";
  out += key;
  return out;
}

std::optional<KeySequence> KeySequence::parse(std::string_view text) {
  const auto parts = split_ws(text);
  if (parts.empty()) return std::nullopt;
  KeySequence seq;
  for (const auto& part : parts) {
    auto chord = KeyChord::parse(part);
    if (!chord) return std::nullopt;
    seq.chords.push_back(std::move(*chord));
  }
  return seq;
}

std::string KeySequence::to_string() const {
  std::string out;
  for (std::size_t i = 0; i < chords.size(); ++i) {
    if (i != 0) out.push_back(' ');
    out += chords[i].to_string();
  }
  return out;
}

bool KeySequence::operator<(const KeySequence& other) const { return chords < other.chords; }

// ===========================================================================
// Keybindings trie
// ===========================================================================

struct Keybindings::TrieNode {
  std::map<KeyChord, std::unique_ptr<TrieNode>> children;
  std::optional<std::string> command;
};

Keybindings::Keybindings() : root_(std::make_unique<TrieNode>()) {}
Keybindings::~Keybindings() = default;
Keybindings::Keybindings(const Keybindings& other) : root_(std::make_unique<TrieNode>()) {
  for (const auto& b : other.bindings()) {
    (void)bind(b.sequence, b.command, true);
  }
}
Keybindings& Keybindings::operator=(const Keybindings& other) {
  if (this != &other) {
    root_ = std::make_unique<TrieNode>();
    for (const auto& b : other.bindings()) {
      (void)bind(b.sequence, b.command, true);
    }
  }
  return *this;
}
Keybindings::Keybindings(Keybindings&&) noexcept = default;
Keybindings& Keybindings::operator=(Keybindings&&) noexcept = default;

bool Keybindings::conflict_check(const std::vector<KeyChord>& chords, std::string& conflict) const {
  const TrieNode* node = root_.get();
  for (std::size_t i = 0; i < chords.size(); ++i) {
    // An ancestor with a command would be shadowed by this longer sequence.
    if (node->command) {
      conflict = *node->command;
      return true;
    }
    const auto it = node->children.find(chords[i]);
    if (it == node->children.end()) return false;
    node = it->second.get();
  }
  // At the final node: exact existing command or existing longer sequences.
  if (node->command) {
    conflict = *node->command;
    return true;
  }
  if (!node->children.empty()) {
    // Find one descendant command for diagnostics.
    const TrieNode* n = node;
    while (!n->children.empty()) {
      n = n->children.begin()->second.get();
    }
    conflict = n->command.value_or("(existing binding)");
    return true;
  }
  return false;
}

bool Keybindings::bind(const KeySequence& sequence, std::string command, bool replace,
                       std::string* conflict) {
  if (sequence.chords.empty() || command.empty()) return false;
  std::string existing;
  if (conflict_check(sequence.chords, existing)) {
    if (conflict != nullptr) *conflict = existing;
    if (!replace) {
      return false;
    }
    // Remove the conflicting binding(s): exact match, descendants or ancestor.
    if (!unbind(sequence)) {
      // Conflict is with a descendant or ancestor: remove any binding whose
      // sequence has this sequence as prefix, or whose sequence is a prefix.
      const std::string prefix = sequence.to_string();
      for (const auto& b : bindings()) {
        const std::string bs = b.sequence.to_string();
        const bool is_shorter_prefix = prefix.size() > bs.size() &&
                                       prefix.compare(0, bs.size(), bs) == 0 &&
                                       prefix[bs.size()] == ' ';
        const bool has_longer = bs.size() > prefix.size() &&
                                bs.compare(0, prefix.size(), prefix) == 0 &&
                                bs[prefix.size()] == ' ';
        if (is_shorter_prefix || has_longer) {
          (void)unbind(b.sequence);
        }
      }
    }
  }
  TrieNode* node = root_.get();
  for (const auto& chord : sequence.chords) {
    auto& child = node->children[chord];
    if (!child) child = std::make_unique<TrieNode>();
    node = child.get();
  }
  node->command = std::move(command);
  return true;
}

bool Keybindings::bindString(std::string_view sequence, std::string command, bool replace,
                             std::string* error, std::string* conflict) {
  auto seq = KeySequence::parse(sequence);
  if (!seq) {
    if (error != nullptr) *error = "invalid key sequence: " + std::string(sequence);
    return false;
  }
  if (command.empty()) {
    if (error != nullptr) *error = "empty command";
    return false;
  }
  std::string existing;
  if (!bind(*seq, std::move(command), replace, &existing)) {
    if (error != nullptr) {
      *error = "conflict with command '" + existing + "'";
    }
    if (conflict != nullptr) *conflict = existing;
    return false;
  }
  return true;
}

void Keybindings::remove_node_path(const std::vector<KeyChord>& chords) {
  // Recursively prune empty nodes not holding commands.
  std::vector<TrieNode*> path;
  std::vector<KeyChord> keys;
  TrieNode* node = root_.get();
  for (const auto& chord : chords) {
    const auto it = node->children.find(chord);
    if (it == node->children.end()) return;
    node = it->second.get();
    path.push_back(node);
    keys.push_back(chord);
  }
  path.back()->command.reset();
  for (std::size_t i = path.size(); i-- > 0;) {
    TrieNode* current = path[i];
    if (current->command || !current->children.empty()) break;
    if (i == 0) break;
    path[i - 1]->children.erase(keys[i]);
  }
}

bool Keybindings::unbind(const KeySequence& sequence, std::string* removed) {
  if (sequence.chords.empty()) return false;
  TrieNode* node = root_.get();
  for (const auto& chord : sequence.chords) {
    const auto it = node->children.find(chord);
    if (it == node->children.end()) return false;
    node = it->second.get();
  }
  if (!node->command) return false;
  if (removed != nullptr) *removed = *node->command;
  remove_node_path(sequence.chords);
  return true;
}

ResolveResult Keybindings::resolve(const std::vector<KeyChord>& chords) const {
  ResolveResult out;
  const TrieNode* node = root_.get();
  for (const auto& chord : chords) {
    const auto it = node->children.find(chord);
    if (it == node->children.end()) return out;  // NoMatch
    node = it->second.get();
  }
  if (!node->children.empty()) {
    out.status = ResolveResult::Status::Prefix;
    return out;
  }
  if (node->command) {
    out.status = ResolveResult::Status::Matched;
    out.command = *node->command;
  }
  return out;
}

std::optional<std::string> Keybindings::lookup(const KeySequence& sequence) const {
  const auto r = resolve(sequence.chords);
  if (r.status == ResolveResult::Status::Matched) return r.command;
  return std::nullopt;
}

bool Keybindings::is_prefix(const std::vector<KeyChord>& chords) const {
  if (chords.empty()) return false;
  return resolve(chords).status == ResolveResult::Status::Prefix;
}

std::vector<Binding> Keybindings::bindings() const {
  std::vector<Binding> out;
  std::vector<KeyChord> stack;
  auto walk = [&](const TrieNode* node, auto&& self) -> void {
    if (node->command) out.push_back({KeySequence{stack}, *node->command});
    for (const auto& [chord, child] : node->children) {
      stack.push_back(chord);
      self(child.get(), self);
      stack.pop_back();
    }
  };
  walk(root_.get(), walk);
  std::sort(out.begin(), out.end(),
            [](const Binding& a, const Binding& b) { return a.sequence < b.sequence; });
  return out;
}

int Keybindings::size() const {
  int count = 0;
  std::vector<KeyChord> stack;
  auto walk = [&](const TrieNode* node, auto&& self) -> void {
    if (node->command) ++count;
    for (const auto& [chord, child] : node->children) {
      (void)chord;
      self(child.get(), self);
    }
  };
  walk(root_.get(), walk);
  return count;
}

Keybindings Keybindings::withDefaults() {
  Keybindings kb;
  const std::pair<const char*, const char*> defaults[] = {
      {"Ctrl+Shift+T", "tab.new"},
      {"Ctrl+K Ctrl+T", "tab.new"},
      {"Ctrl+K Ctrl+W", "tab.close"},
      {"Ctrl+Tab", "tab.next"},
      {"Ctrl+Shift+Tab", "tab.prev"},
      {"Ctrl+Shift+W", "pane.close"},
      {"Ctrl+Shift+E", "pane.splitRight"},
      {"Ctrl+Shift+O", "pane.splitDown"},
      {"Ctrl+Shift+Z", "pane.zoom"},
      {"Ctrl+Alt+Left", "pane.focusLeft"},
      {"Ctrl+Alt+Right", "pane.focusRight"},
      {"Ctrl+Alt+Up", "pane.focusUp"},
      {"Ctrl+Alt+Down", "pane.focusDown"},
      {"Ctrl+Shift+C", "clipboard.copy"},
      {"Ctrl+Shift+V", "clipboard.paste"},
      {"Ctrl+Shift+F", "search.open"},
      {"Ctrl+Shift+P", "commandPalette.open"},
      {"Ctrl+Shift+Comma", "settings.open"},
      {"Ctrl+Shift+Up", "prompt.previous"},
      {"Ctrl+Shift+Down", "prompt.next"},
      {"Ctrl+Shift+N", "window.new"},
      {"Ctrl+Shift+Q", "app.quit"},
      {"Ctrl+Shift+S", "serial.new"},
      {"Ctrl+Shift+R", "connection.toggle"},
      {"Ctrl+Shift+B", "serial.sendBreak"},
      {"Ctrl+Shift+H", "ssh.open"},
      // "+" arrives as Ctrl+Shift+Plus or Ctrl+Equal depending on the layout
      // and on whether Shift is held; the keypad sends Ctrl+Plus.
      {"Ctrl+Plus", "view.zoomIn"},
      {"Ctrl+Shift+Plus", "view.zoomIn"},
      {"Ctrl+Equal", "view.zoomIn"},
      {"Ctrl+Minus", "view.zoomOut"},
      {"Ctrl+0", "view.zoomReset"},
  };
  for (const auto& [seq, cmd] : defaults) {
    std::string err;
    if (!kb.bindString(seq, cmd, false, &err)) {
      // Defaults must never conflict; ignore failures defensively.
    }
  }
  return kb;
}

std::vector<CommandInfo> Keybindings::builtin_commands() {
  return {
      {"tab.new", "New tab", "Tabs"},
      {"tab.close", "Close tab", "Tabs"},
      {"tab.next", "Next tab", "Tabs"},
      {"tab.prev", "Previous tab", "Tabs"},
      {"tab.rename", "Rename tab", "Tabs"},
      {"pane.splitRight", "Split pane right", "Panes"},
      {"pane.splitDown", "Split pane down", "Panes"},
      {"pane.close", "Close pane", "Panes"},
      {"pane.zoom", "Toggle pane zoom", "Panes"},
      {"pane.focusLeft", "Focus pane left", "Panes"},
      {"pane.focusRight", "Focus pane right", "Panes"},
      {"pane.focusUp", "Focus pane up", "Panes"},
      {"pane.focusDown", "Focus pane down", "Panes"},
      {"pane.next", "Focus next pane", "Panes"},
      {"window.new", "New window", "Window"},
      {"window.close", "Close window", "Window"},
      {"clipboard.copy", "Copy selection", "Edit"},
      {"clipboard.paste", "Paste clipboard", "Edit"},
      {"clipboard.copyLastOutput", "Copy last command output", "Edit"},
      {"scroll.pageUp", "Scroll up one page", "View"},
      {"scroll.pageDown", "Scroll down one page", "View"},
      {"prompt.previous", "Jump to previous prompt", "View"},
      {"prompt.next", "Jump to next prompt", "View"},
      {"search.open", "Find in terminal", "View"},
      {"search.next", "Find next match", "View"},
      {"search.prev", "Find previous match", "View"},
      {"view.zoomIn", "Increase font size", "View"},
      {"view.zoomOut", "Decrease font size", "View"},
      {"view.zoomReset", "Reset font size", "View"},
      {"commandPalette.open", "Show command palette", "View"},
      {"serial.new", "New serial connection", "Serial"},
      {"ssh.open", "SSH connections", "Connections"},
      {"connection.toggle", "Disconnect or reconnect (serial, SSH)", "Connections"},
      {"serial.sendBreak", "Serial: send break", "Serial"},
      {"settings.open", "Open settings", "Application"},
      {"app.quit", "Quit Prism", "Application"},
  };
}

}  // namespace prism::config
