// SPDX-License-Identifier: MIT
// Prism config — key chords, keybindings trie, conflict detection (T3.3).
// Pure C++20, no Qt.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prism::config {

/// A single key press with modifiers. Canonical key names: single uppercase
/// letters/digits, "F1".."F24", or named keys (Tab, Enter, Escape, Space,
/// Backspace, Delete, Insert, Home, End, PageUp, PageDown, Up, Down, Left,
/// Right, Plus, Minus, Comma, Period, Slash, Backslash, Semicolon, Quote,
/// Backquote, BracketLeft, BracketRight, Equal).
struct KeyChord {
  std::string key;
  bool ctrl = false;
  bool alt = false;
  bool shift = false;
  bool meta = false;

  /// Parse "Ctrl+Shift+T", "F11", "Ctrl+Alt+Left", "Ctrl+K". Modifier order
  /// is free; key must be last. Returns nullopt on malformed input.
  static std::optional<KeyChord> parse(std::string_view text);
  /// Canonical string, e.g. "Ctrl+Shift+T".
  std::string to_string() const;
  friend bool operator==(const KeyChord&, const KeyChord&) = default;
  friend bool operator<(const KeyChord& a, const KeyChord& b);
};

/// A sequence of one or more chords, serialized space-separated:
/// "Ctrl+K Ctrl+T". A single-chord sequence is the common case.
struct KeySequence {
  std::vector<KeyChord> chords;

  static std::optional<KeySequence> parse(std::string_view text);
  std::string to_string() const;
  friend bool operator==(const KeySequence&, const KeySequence&) = default;
  bool operator<(const KeySequence& other) const;
};

/// Resolve state of a chord prefix.
struct ResolveResult {
  enum class Status { NoMatch, Prefix, Matched };
  Status status = Status::NoMatch;
  std::string command;
};

struct CommandInfo {
  std::string id;
  std::string title;
  std::string category;
};

struct Binding {
  KeySequence sequence;
  std::string command;
};

/// Trie of key sequences → command ids, supporting multi-chord sequences and
/// prefix resolution (UI typically waits ~500 ms before firing a prefix
/// command). Bindings are unambiguous: a sequence cannot be both a complete
/// binding and a prefix of a longer binding, nor can one sequence map to two
/// commands.
class Keybindings {
 public:
  Keybindings();
  ~Keybindings();
  Keybindings(const Keybindings&);
  Keybindings& operator=(const Keybindings&);
  Keybindings(Keybindings&&) noexcept;
  Keybindings& operator=(Keybindings&&) noexcept;

  /// Registry with Prism's default keybindings (single chords + one chord
  /// sequence demo: Ctrl+K Ctrl+T -> tab.new).
  static Keybindings withDefaults();

  /// Bind `sequence` to `command`. Returns false if the sequence is empty,
  /// the command is empty, or the binding conflicts with an existing one and
  /// `replace` is false. On conflict *conflict is set to the conflicting
  /// command id. With `replace == true`, conflicting existing bindings are
  /// replaced/removed.
  bool bind(const KeySequence& sequence, std::string command, bool replace = false,
            std::string* conflict = nullptr);

  /// Parse and bind a textual sequence ("Ctrl+Shift+T"). Returns false on
  /// parse or conflict errors; *error describes the failure.
  bool bindString(std::string_view sequence, std::string command, bool replace = false,
                  std::string* error = nullptr, std::string* conflict = nullptr);

  /// Remove the binding for `sequence` (no-op if absent). Returns true if a
  /// binding was removed; *removed gets the command that was removed.
  bool unbind(const KeySequence& sequence, std::string* removed = nullptr);

  /// Resolve a chord prefix.
  ResolveResult resolve(const std::vector<KeyChord>& chords) const;

  /// Exact binding lookup (no prefix semantics).
  std::optional<std::string> lookup(const KeySequence& sequence) const;

  /// True if any binding starts with `chords` (and chords is not empty).
  bool is_prefix(const std::vector<KeyChord>& chords) const;

  /// All bindings sorted by sequence.
  std::vector<Binding> bindings() const;

  /// Total number of bound sequences.
  int size() const;

  /// Command registry used by the command palette and settings UI.
  static std::vector<CommandInfo> builtin_commands();

 private:
  struct TrieNode;
  std::unique_ptr<TrieNode> root_;

  bool conflict_check(const std::vector<KeyChord>& chords, std::string& conflict) const;
  void remove_node_path(const std::vector<KeyChord>& chords);
};

}  // namespace prism::config
