// SPDX-License-Identifier: MIT
// Shared helpers for vtcore tests.
#pragma once

#include <catch2/catch.hpp>

#include <string>
#include <utility>
#include <vector>

#include "prism/vtcore/terminal.hpp"

namespace testutil {

using namespace prism::vtcore;

struct RecordingObserver final : Observer {
  struct TitleEvent {
    std::string text;
    int osc = 0;
  };
  struct ModeChange {
    int mode = 0;
    bool enabled = false;
    bool private_mode = false;
  };

  std::vector<TitleEvent> titles;
  int bells = 0;
  std::vector<std::string> cwds;
  std::vector<PromptMark> marks;
  std::vector<std::pair<std::string, std::string>> hyperlinks;
  std::vector<std::pair<std::string, std::string>> clipboards;
  std::vector<std::string> clipboard_queries;
  std::vector<std::pair<int, Color>> palette_changes;
  std::vector<std::pair<int, Color>> default_color_changes;
  std::vector<ModeChange> mode_changes;
  std::vector<std::string> replies;

  void on_title_changed(std::string_view title, int osc) override {
    titles.push_back({std::string(title), osc});
  }
  void on_bell() override { ++bells; }
  void on_cwd_changed(std::string_view cwd) override { cwds.emplace_back(cwd); }
  void on_prompt_mark(const PromptMark& mark) override { marks.push_back(mark); }
  void on_hyperlink_changed(std::string_view uri, std::string_view id) override {
    hyperlinks.emplace_back(std::string(uri), std::string(id));
  }
  void on_clipboard_request(std::string_view selection, std::string_view data) override {
    clipboards.emplace_back(std::string(selection), std::string(data));
  }
  void on_clipboard_query(std::string_view selection) override {
    clipboard_queries.emplace_back(selection);
  }
  void on_palette_changed(int index, const Color& color) override {
    palette_changes.emplace_back(index, color);
  }
  void on_default_color_changed(int which, const Color& color) override {
    default_color_changes.emplace_back(which, color);
  }
  void on_mode_changed(int mode, bool enabled, bool private_mode) override {
    mode_changes.push_back({mode, enabled, private_mode});
  }
  void on_write_back(std::string_view bytes) override { replies.emplace_back(bytes); }

  std::string last_reply() const { return replies.empty() ? std::string{} : replies.back(); }
  void clear() {
    titles.clear();
    bells = 0;
    cwds.clear();
    marks.clear();
    hyperlinks.clear();
    clipboards.clear();
    clipboard_queries.clear();
    palette_changes.clear();
    default_color_changes.clear();
    mode_changes.clear();
    replies.clear();
  }
};

inline void feed(Terminal& t, std::string_view s) { t.feed(s); }

/// Lines of the active grid with trailing blanks trimmed (via Grid::text()).
inline std::vector<std::string> lines(const Terminal& t) {
  const std::string text = t.grid().text();
  std::vector<std::string> out;
  std::string cur;
  for (char c : text) {
    if (c == '\n') {
      out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  out.push_back(cur);
  return out;
}

inline std::string line(const Terminal& t, int r) { return t.grid().row_text(r); }

inline std::string cell_text(const Terminal& t, int r, int c) {
  const Cell& cell = t.grid().cell(r, c);
  std::string out;
  if (!cell.is_continuation()) append_utf8(out, cell.codepoint);
  if (cell.combining != 0) append_utf8(out, cell.combining);
  return out;
}

/// Feed `input` as one chunk and as `chunk_size` pieces; REQUIRE both yield
/// the same grid, cursor, modes, scrollback and replies.
inline void check_chunk_invariance(Terminal::Options opts, std::string_view input,
                                   std::size_t chunk_size) {
  RecordingObserver obs_whole;
  Terminal whole(opts);
  whole.set_observer(&obs_whole);
  whole.feed(input);

  RecordingObserver obs_chunked;
  Terminal chunked(opts);
  chunked.set_observer(&obs_chunked);
  for (std::size_t i = 0; i < input.size(); i += chunk_size) {
    chunked.feed(input.substr(i, std::min(chunk_size, input.size() - i)));
  }

  REQUIRE(whole.grid().text() == chunked.grid().text());
  REQUIRE(whole.cursor() == chunked.cursor());
  REQUIRE(whole.title() == chunked.title());
  REQUIRE(whole.modes().alt_screen == chunked.modes().alt_screen);
  REQUIRE(whole.modes().cursor_visible == chunked.modes().cursor_visible);
  REQUIRE(whole.modes().application_cursor_keys == chunked.modes().application_cursor_keys);
  REQUIRE(whole.modes().bracketed_paste == chunked.modes().bracketed_paste);
  REQUIRE(whole.scrollback().size() == chunked.scrollback().size());
  for (std::size_t i = 0; i < whole.scrollback().size(); ++i) {
    REQUIRE(whole.scrollback().at(i).wrapped == chunked.scrollback().at(i).wrapped);
    for (int c = 0; c < opts.cols; ++c) {
      REQUIRE(whole.scrollback().at(i).cells[static_cast<std::size_t>(c)] ==
              chunked.scrollback().at(i).cells[static_cast<std::size_t>(c)]);
    }
  }
  for (int r = 0; r < opts.rows; ++r) {
    REQUIRE(whole.grid().row(r).wrapped == chunked.grid().row(r).wrapped);
    for (int c = 0; c < opts.cols; ++c) {
      REQUIRE(whole.grid().cell(r, c) == chunked.grid().cell(r, c));
    }
  }
  REQUIRE(obs_whole.replies == obs_chunked.replies);
  REQUIRE(obs_whole.titles.size() == obs_chunked.titles.size());
}

}  // namespace testutil
