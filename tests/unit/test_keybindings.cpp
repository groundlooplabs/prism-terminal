// SPDX-License-Identifier: MIT
// Keybindings trie, conflict detection, chord resolution and fuzzy palette
// matcher tests (T3.3).
#include <catch2/catch.hpp>

#include <set>
#include <string>
#include <vector>

#include "prism/config/command_palette.hpp"
#include "prism/config/keybindings.hpp"

using namespace prism::config;

TEST_CASE("KeyChord: parsing and canonical formatting", "[keybindings]") {
  auto c = KeyChord::parse("Ctrl+Shift+T");
  REQUIRE(c.has_value());
  REQUIRE(c->ctrl);
  REQUIRE(c->shift);
  REQUIRE_FALSE(c->alt);
  REQUIRE_FALSE(c->meta);
  REQUIRE(c->key == "T");
  REQUIRE(c->to_string() == "Ctrl+Shift+T");

  // Modifier order and case are normalized.
  auto c2 = KeyChord::parse("shift+ctrl+t");
  REQUIRE(c2.has_value());
  REQUIRE(*c == *c2);
  REQUIRE(c2->to_string() == "Ctrl+Shift+T");

  auto f11 = KeyChord::parse("f11");
  REQUIRE(f11.has_value());
  REQUIRE(f11->key == "F11");
  REQUIRE_FALSE(f11->ctrl);
  REQUIRE(f11->to_string() == "F11");

  auto combo = KeyChord::parse("Ctrl+Alt+Left");
  REQUIRE(combo.has_value());
  REQUIRE(combo->key == "Left");
  REQUIRE(combo->ctrl);
  REQUIRE(combo->alt);

  auto all_mods = KeyChord::parse("Meta+Alt+Shift+Ctrl+Space");
  REQUIRE(all_mods.has_value());
  REQUIRE(all_mods->to_string() == "Ctrl+Alt+Shift+Meta+Space");

  auto plus = KeyChord::parse("Ctrl+Plus");
  REQUIRE(plus.has_value());
  REQUIRE(plus->key == "Plus");
  REQUIRE(plus->to_string() == "Ctrl+Plus");

  auto single = KeyChord::parse("a");
  REQUIRE(single.has_value());
  REQUIRE(single->key == "A");

  // Invalid inputs.
  REQUIRE_FALSE(KeyChord::parse("").has_value());
  REQUIRE_FALSE(KeyChord::parse("Ctrl+").has_value());
  REQUIRE_FALSE(KeyChord::parse("+A").has_value());
  REQUIRE_FALSE(KeyChord::parse("Ctrl+UnknownKey").has_value());
  REQUIRE_FALSE(KeyChord::parse("Ctrl+F25").has_value());
  REQUIRE_FALSE(KeyChord::parse("Ctrl+K+T").has_value());
  REQUIRE_FALSE(KeyChord::parse("Ctrl + T").has_value());
}

TEST_CASE("KeySequence: multi-chord sequences", "[keybindings]") {
  auto seq = KeySequence::parse("Ctrl+K Ctrl+T");
  REQUIRE(seq.has_value());
  REQUIRE(seq->chords.size() == 2);
  REQUIRE(seq->to_string() == "Ctrl+K Ctrl+T");
  REQUIRE(seq->chords[0].key == "K");
  REQUIRE(seq->chords[1].key == "T");

  auto single = KeySequence::parse("F5");
  REQUIRE(single.has_value());
  REQUIRE(single->chords.size() == 1);
  REQUIRE(single->to_string() == "F5");

  REQUIRE_FALSE(KeySequence::parse("").has_value());
  REQUIRE_FALSE(KeySequence::parse("Ctrl+K Bogus").has_value());
  REQUIRE(single->to_string() == "F5");

  // Ordering is used for sorted bindings listing.
  auto a = KeySequence::parse("Ctrl+A");
  auto b = KeySequence::parse("Ctrl+B");
  auto c = KeySequence::parse("Ctrl+K Ctrl+T");
  REQUIRE(*a < *b);
  REQUIRE(*b < *c);
}

TEST_CASE("Keybindings: default command set and bindings", "[keybindings]") {
  const auto kb = Keybindings::withDefaults();
  REQUIRE(kb.size() >= 15);

  std::set<std::string> ids;
  for (const auto& cmd : Keybindings::builtin_commands()) {
    REQUIRE_FALSE(cmd.id.empty());
    REQUIRE_FALSE(cmd.title.empty());
    REQUIRE_FALSE(cmd.category.empty());
    REQUIRE(ids.insert(cmd.id).second);
  }
  REQUIRE(ids.count("tab.new") == 1);
  REQUIRE(ids.count("pane.splitRight") == 1);
  REQUIRE(ids.count("commandPalette.open") == 1);

  // Every default binding targets a known command.
  for (const auto& b : kb.bindings()) {
    INFO("binding " << b.sequence.to_string() << " -> " << b.command);
    REQUIRE(ids.count(b.command) == 1);
  }

  auto cmd = [&](const char* seq) { return kb.lookup(*KeySequence::parse(seq)); };
  REQUIRE(cmd("Ctrl+Shift+T") == std::optional<std::string>("tab.new"));
  REQUIRE(cmd("Ctrl+Shift+Tab") == std::optional<std::string>("tab.prev"));
  REQUIRE(cmd("Ctrl+Tab") == std::optional<std::string>("tab.next"));
  REQUIRE(cmd("Ctrl+Shift+W") == std::optional<std::string>("pane.close"));
  REQUIRE(cmd("Ctrl+Shift+E") == std::optional<std::string>("pane.splitRight"));
  REQUIRE(cmd("Ctrl+Shift+O") == std::optional<std::string>("pane.splitDown"));
  REQUIRE(cmd("Ctrl+Shift+Z") == std::optional<std::string>("pane.zoom"));
  REQUIRE(cmd("Ctrl+Alt+Left") == std::optional<std::string>("pane.focusLeft"));
  REQUIRE(cmd("Ctrl+Alt+Right") == std::optional<std::string>("pane.focusRight"));
  REQUIRE(cmd("Ctrl+Alt+Up") == std::optional<std::string>("pane.focusUp"));
  REQUIRE(cmd("Ctrl+Alt+Down") == std::optional<std::string>("pane.focusDown"));
  REQUIRE(cmd("Ctrl+Shift+C") == std::optional<std::string>("clipboard.copy"));
  REQUIRE(cmd("Ctrl+Shift+V") == std::optional<std::string>("clipboard.paste"));
  REQUIRE(cmd("Ctrl+Shift+F") == std::optional<std::string>("search.open"));
  REQUIRE(cmd("Ctrl+Shift+P") == std::optional<std::string>("commandPalette.open"));
  REQUIRE(cmd("Ctrl+Shift+Comma") == std::optional<std::string>("settings.open"));
  REQUIRE(cmd("Ctrl+Shift+N") == std::optional<std::string>("window.new"));
  REQUIRE(cmd("Ctrl+Shift+Up") == std::optional<std::string>("prompt.previous"));
  REQUIRE(cmd("Ctrl+Shift+Down") == std::optional<std::string>("prompt.next"));
  REQUIRE(cmd("Ctrl+Shift+Q") == std::optional<std::string>("app.quit"));
}

TEST_CASE("Keybindings: chord sequence resolution and prefix state", "[keybindings]") {
  const auto kb = Keybindings::withDefaults();
  const auto k = *KeyChord::parse("Ctrl+K");
  const auto t = *KeyChord::parse("Ctrl+T");
  const auto x = *KeyChord::parse("Ctrl+X");
  const auto ctrl_shift_t = *KeyChord::parse("Ctrl+Shift+T");

  // A prefix of a longer binding resolves as Prefix.
  auto r = kb.resolve({k});
  REQUIRE(r.status == ResolveResult::Status::Prefix);
  REQUIRE(r.command.empty());
  REQUIRE(kb.is_prefix({k}));
  REQUIRE_FALSE(kb.lookup(*KeySequence::parse("Ctrl+K")).has_value());

  r = kb.resolve({k, t});
  REQUIRE(r.status == ResolveResult::Status::Matched);
  REQUIRE(r.command == "tab.new");
  REQUIRE_FALSE(kb.is_prefix({k, t}));

  r = kb.resolve({k, x});
  REQUIRE(r.status == ResolveResult::Status::NoMatch);
  REQUIRE(r.command.empty());

  r = kb.resolve({ctrl_shift_t});
  REQUIRE(r.status == ResolveResult::Status::Matched);
  REQUIRE(r.command == "tab.new");

  // Prefix with no bindings at all.
  const auto s = *KeyChord::parse("Ctrl+S");
  REQUIRE(kb.resolve({s}).status == ResolveResult::Status::NoMatch);
  REQUIRE_FALSE(kb.is_prefix({s}));
  REQUIRE(kb.resolve({}).status == ResolveResult::Status::Prefix);
  REQUIRE_FALSE(kb.is_prefix({}));
}

TEST_CASE("Keybindings: bind, replace, conflicts and unbind", "[keybindings]") {
  Keybindings kb;
  const auto f5 = *KeySequence::parse("F5");
  const auto f6 = *KeySequence::parse("F6");
  const auto f7 = *KeySequence::parse("F7");

  REQUIRE(kb.size() == 0);
  REQUIRE(kb.bind(f5, "action.one"));
  REQUIRE(kb.size() == 1);
  REQUIRE(kb.lookup(f5) == std::optional<std::string>("action.one"));
  REQUIRE(kb.bind(f6, "action.two"));
  REQUIRE(kb.size() == 2);

  // Empty sequence / command rejected.
  REQUIRE_FALSE(kb.bind(KeySequence{}, "action.x"));
  REQUIRE_FALSE(kb.bind(f7, ""));

  // Exact conflict.
  std::string conflict;
  REQUIRE_FALSE(kb.bind(f5, "action.other", false, &conflict));
  REQUIRE(conflict == "action.one");
  REQUIRE(kb.lookup(f5) == std::optional<std::string>("action.one"));
  REQUIRE(kb.size() == 2);

  // Replace resolves the conflict.
  conflict.clear();
  REQUIRE(kb.bind(f5, "action.other", true, &conflict));
  REQUIRE(conflict == "action.one");
  REQUIRE(kb.lookup(f5) == std::optional<std::string>("action.other"));
  REQUIRE(kb.size() == 2);

  // Prefix conflict: "Ctrl+K" cannot be bound while "Ctrl+K Ctrl+T" exists.
  REQUIRE(kb.bindString("Ctrl+K Ctrl+T", "tab.new"));
  REQUIRE_FALSE(kb.bindString("Ctrl+K", "other", false, nullptr, &conflict));
  REQUIRE(conflict == "tab.new");
  REQUIRE(kb.size() == 3);

  // Prefix conflict the other way: cannot extend a bound command sequence.
  REQUIRE(kb.bindString("Alt+W", "window.close"));
  REQUIRE_FALSE(kb.bindString("Alt+W Alt+X", "weird", false, nullptr, &conflict));
  REQUIRE(conflict == "window.close");

  // Replace removes the conflicting longer sequence.
  REQUIRE(kb.bind(*KeySequence::parse("Ctrl+K"), "leader", true));
  REQUIRE(kb.lookup(*KeySequence::parse("Ctrl+K")) == std::optional<std::string>("leader"));
  REQUIRE_FALSE(kb.lookup(*KeySequence::parse("Ctrl+K Ctrl+T")).has_value());
  REQUIRE(kb.size() == 4);

  // Replace a short sequence with a longer one removes the short binding.
  REQUIRE(kb.bind(*KeySequence::parse("Alt+W Alt+X"), "weird", true));
  REQUIRE_FALSE(kb.lookup(*KeySequence::parse("Alt+W")).has_value());
  REQUIRE(kb.lookup(*KeySequence::parse("Alt+W Alt+X")) == std::optional<std::string>("weird"));

  // Unbind.
  std::string removed;
  REQUIRE(kb.unbind(f6, &removed));
  REQUIRE(removed == "action.two");
  REQUIRE(kb.size() == 3);
  REQUIRE_FALSE(kb.unbind(f6, &removed));
  REQUIRE(kb.lookup(f6) == std::nullopt);

  // Unbinding the last child prunes the prefix path.
  REQUIRE(kb.unbind(*KeySequence::parse("Ctrl+K")));
  REQUIRE(kb.resolve({*KeyChord::parse("Ctrl+K")}).status == ResolveResult::Status::NoMatch);
  REQUIRE_FALSE(kb.is_prefix({*KeyChord::parse("Ctrl+K")}));

  // bindString error reporting.
  std::string err;
  REQUIRE_FALSE(kb.bindString("Ctrl+Bogus", "x", false, &err));
  REQUIRE_FALSE(err.empty());
  err.clear();
  REQUIRE_FALSE(kb.bindString("F5", "action.other", false, &err));
  REQUIRE(err.find("conflict") != std::string::npos);

  // Sorted bindings and size agree.
  REQUIRE(kb.size() == static_cast<int>(kb.bindings().size()));

  // Copy/assignment semantics.
  Keybindings copy(kb);
  REQUIRE(copy.size() == kb.size());
  REQUIRE(copy.lookup(f5) == kb.lookup(f5));
  Keybindings assigned;
  assigned = kb;
  REQUIRE(assigned.size() == kb.size());
  REQUIRE(assigned.bindings().back().sequence == kb.bindings().back().sequence);
}

TEST_CASE("Keybindings: overriding defaults replaces conflicting binding", "[keybindings]") {
  auto kb = Keybindings::withDefaults();
  const auto before = kb.size();
  std::string err;
  std::string conflict;
  REQUIRE_FALSE(kb.bindString("Ctrl+Shift+T", "custom.action", false, &err, &conflict));
  REQUIRE(conflict == "tab.new");
  REQUIRE(kb.size() == before);

  REQUIRE(kb.bindString("Ctrl+Shift+T", "custom.action", true, &err, &conflict));
  REQUIRE(kb.lookup(*KeySequence::parse("Ctrl+Shift+T")) ==
          std::optional<std::string>("custom.action"));
  REQUIRE(kb.size() == before);
}

TEST_CASE("Keybindings: randomized bind/unbind keeps trie consistent", "[keybindings][property]") {
  Keybindings kb;
  const std::vector<std::string> sequences = {
      "Ctrl+A", "Ctrl+B", "Ctrl+K", "Ctrl+K Ctrl+T", "Ctrl+K Ctrl+W",
      "Alt+X",  "F1",     "F2",     "Ctrl+Alt+Left", "Ctrl+Alt+Right"};
  int counter = 0;
  for (int i = 0; i < 500; ++i) {
    const auto& seq_text = sequences[static_cast<std::size_t>((i * 7) % sequences.size())];
    const auto seq = *KeySequence::parse(seq_text);
    if ((i % 3) == 0) {
      (void)kb.unbind(seq);
    } else {
      const std::string cmd = "cmd" + std::to_string(counter++);
      const bool ok = kb.bind(seq, cmd, true);
      REQUIRE(ok);
    }
    REQUIRE(kb.size() == static_cast<int>(kb.bindings().size()));
    for (const auto& b : kb.bindings()) {
      const auto r = kb.resolve(b.sequence.chords);
      REQUIRE(r.status == ResolveResult::Status::Matched);
      REQUIRE(r.command == b.command);
      REQUIRE(kb.is_prefix(b.sequence.chords) == false);
      // No binding may be a strict prefix of another.
      for (const auto& other : kb.bindings()) {
        const auto& a = b.sequence.chords;
        const auto& c = other.sequence.chords;
        if (a.size() < c.size()) {
          bool prefix = true;
          for (std::size_t k = 0; k < a.size(); ++k) {
            if (!(a[k] == c[k])) prefix = false;
          }
          REQUIRE_FALSE(prefix);
        }
      }
    }
  }
}

TEST_CASE("Fuzzy palette: matching, scoring and positions", "[palette]") {
  auto m = fuzzy_match("spr", "pane.splitRight");
  REQUIRE(m.has_value());
  REQUIRE(m->positions.size() == 3);
  REQUIRE(m->positions[0] == 5);   // s
  REQUIRE(m->positions[1] == 6);   // p
  REQUIRE(m->positions[2] == 10);  // r in "splitRight"
  for (std::size_t i = 0; i < 3; ++i) {
    REQUIRE(std::tolower(static_cast<unsigned char>("pane.splitRight"[m->positions[i]])) ==
            "spr"[i]);
  }

  // Case-insensitive and non-contiguous.
  auto m2 = fuzzy_match("TAB", "tab.new");
  REQUIRE(m2.has_value());
  REQUIRE(m2->positions == std::vector<int>{0, 1, 2});
  auto m3 = fuzzy_match("tbn", "tab.new");
  REQUIRE(m3.has_value());
  REQUIRE(m3->positions == std::vector<int>{0, 2, 4});

  // Non-matches and ordering constraints.
  REQUIRE_FALSE(fuzzy_match("xyz", "tab.new").has_value());
  REQUIRE_FALSE(fuzzy_match("tba", "tab").has_value());  // order matters
  REQUIRE_FALSE(fuzzy_match("toolongpattern", "short").has_value());

  // Empty pattern matches everything with zero score.
  auto empty = fuzzy_match("", "anything");
  REQUIRE(empty.has_value());
  REQUIRE(empty->score == 0);
  REQUIRE(empty->positions.empty());

  // Contiguous / word-boundary matches score higher than scattered ones.
  auto contiguous = fuzzy_match("tab", "tab.new");
  auto scattered = fuzzy_match("tab", "zzztzzazb");
  REQUIRE(contiguous.has_value());
  REQUIRE(scattered.has_value());
  REQUIRE(contiguous->score > scattered->score);

  auto word_start = fuzzy_match("sp", "pane.splitRight");
  auto mid_word = fuzzy_match("sp", "grasp");
  REQUIRE(word_start.has_value());
  REQUIRE(mid_word.has_value());
  REQUIRE(word_start->score > mid_word->score);
}

TEST_CASE("Fuzzy palette: filtering and ranking candidates", "[palette]") {
  const std::vector<std::string> candidates = {
      "New tab",          "Close tab",     "Split pane right",    "Split pane down",
      "Toggle pane zoom", "Open settings", "Show command palette"};
  const auto all = fuzzy_filter("", candidates);
  REQUIRE(all.size() == candidates.size());
  for (std::size_t i = 0; i < all.size(); ++i) {
    REQUIRE(all[i].index == static_cast<int>(i));
    REQUIRE(all[i].score == 0);
  }

  const auto tab = fuzzy_filter("tab", candidates);
  REQUIRE(!tab.empty());
  REQUIRE(tab[0].index == 0);  // "New tab" (word-boundary "tab" at end)
  REQUIRE(tab[1].index == 1);  // "Close tab"
  for (const auto& m : tab) {
    const auto& text = candidates[static_cast<std::size_t>(m.index)];
    REQUIRE(text.find("tab") != std::string::npos);
  }

  const auto split = fuzzy_filter("split", candidates);
  REQUIRE(split.size() == 2);
  REQUIRE(split[0].index == 2);
  REQUIRE(split[1].index == 3);

  const auto pal = fuzzy_filter("scp", candidates);
  REQUIRE(!pal.empty());
  REQUIRE(pal[0].index == 6);  // "Show command palette"

  const auto none = fuzzy_filter("zzzz", candidates);
  REQUIRE(none.empty());

  // Ties keep input order.
  const std::vector<std::string> ties = {"ab", "ab", "ab"};
  const auto tied = fuzzy_filter("ab", ties);
  REQUIRE(tied.size() == 3);
  REQUIRE(tied[0].index == 0);
  REQUIRE(tied[1].index == 1);
  REQUIRE(tied[2].index == 2);
}
