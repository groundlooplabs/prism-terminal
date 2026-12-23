// SPDX-License-Identifier: MIT
// Pure tests for selection geometry / text extraction and scrollback search.
#include <catch2/catch.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "prism/session/search.hpp"
#include "prism/session/selection.hpp"
#include "prism/vtcore/terminal.hpp"

using namespace prism::session;
using namespace prism::vtcore;

namespace {

struct Page {
  std::map<std::uint64_t, Row> rows;
  int cols = 20;

  const Row* lookup(std::uint64_t line) const {
    auto it = rows.find(line);
    return it == rows.end() ? nullptr : &it->second;
  }
  LineLookup fn() const {
    return [this](std::uint64_t line) { return lookup(line); };
  }
  void add(std::uint64_t line, const std::string& text) {
    Row row = Row::blank(cols);
    int col = 0;
    for (char32_t cp : to_codepoints(text)) {
      if (col >= cols) break;
      const bool wide = cp >= 0x1100 && cp <= 0x115F ? true
                        : (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
                              (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFF60);
      if (wide && col + 1 < cols) {
        row.cells[static_cast<std::size_t>(col)].codepoint = cp;
        row.cells[static_cast<std::size_t>(col)].width = 2;
        row.cells[static_cast<std::size_t>(col + 1)] = Cell{};
        row.cells[static_cast<std::size_t>(col + 1)].width = 0;
        col += 2;
      } else {
        row.cells[static_cast<std::size_t>(col)].codepoint = cp;
        row.cells[static_cast<std::size_t>(col)].width = 1;
        ++col;
      }
    }
    rows[line] = std::move(row);
  }
  static std::u32string to_codepoints(const std::string& s) {
    // Tests use ASCII + a few 3-byte UTF-8 chars; decode simply.
    std::u32string out;
    for (std::size_t i = 0; i < s.size();) {
      const auto b = static_cast<unsigned char>(s[i]);
      if (b < 0x80) {
        out.push_back(b);
        ++i;
      } else if ((b & 0xE0) == 0xC0 && i + 1 < s.size()) {
        out.push_back(((b & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F));
        i += 2;
      } else if ((b & 0xF0) == 0xE0 && i + 2 < s.size()) {
        out.push_back(((b & 0x0F) << 12) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 2]) & 0x3F));
        i += 3;
      } else {
        ++i;
      }
    }
    return out;
  }
};

Selection make_sel(SelectionMode mode, std::uint64_t al, int ac, std::uint64_t el, int ec) {
  Selection s;
  s.active = true;
  s.mode = mode;
  s.anchor = {al, ac};
  s.extent = {el, ec};
  return s;
}

}  // namespace

TEST_CASE("Selection: character ranges single and multi line", "[selection]") {
  Page page;
  page.add(10, "hello world");
  page.add(11, "second line");
  page.add(12, "third");

  // Single line, forward and backward.
  auto ranges = selection_ranges(make_sel(SelectionMode::Char, 10, 0, 10, 4), 20, page.fn());
  REQUIRE(ranges.size() == 1);
  REQUIRE(ranges[0].line == 10);
  REQUIRE(ranges[0].start_col == 0);
  REQUIRE(ranges[0].end_col == 5);
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 10, 4, 10, 0), 20, page.fn()) ==
          "hello");

  // Multi-line char selection (end included).
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 10, 6, 11, 5), 20, page.fn()) ==
          "world\nsecond");
  // Backward multi-line.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 11, 5, 10, 6), 20, page.fn()) ==
          "world\nsecond");
  // Across lines 10..12 (including line 11).
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 10, 0, 12, 4), 20, page.fn()) ==
          "hello world\nsecond line\nthird");
  // Missing (blank) intermediate line yields an empty line.
  Page sparse;
  sparse.add(10, "hello world");
  sparse.add(12, "third");
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 10, 0, 12, 4), 20, sparse.fn()) ==
          "hello world\n\nthird");
  // Ranges clamped to cols.
  auto clamped = selection_ranges(make_sel(SelectionMode::Char, 10, 0, 10, 999), 20, page.fn());
  REQUIRE(clamped[0].end_col == 20);
}

TEST_CASE("Selection: word and line modes", "[selection]") {
  Page page;
  page.add(1, "foo_bar baz-qux  end");
  page.add(2, "  second line  ");

  // Word expansion from inside foo_bar.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Word, 1, 3, 1, 3), 20, page.fn()) ==
          "foo_bar");
  // Word spanning two words includes the space between.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Word, 1, 2, 1, 10), 20, page.fn()) ==
          "foo_bar baz");
  // Punctuation: non-word char selects a single cell.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Word, 1, 8, 1, 8), 20, page.fn()) ==
          "baz");
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Word, 1, 11, 1, 11), 20, page.fn()) ==
          "-");
  // Word across lines.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Word, 1, 1, 2, 4), 20, page.fn()) ==
          "foo_bar baz-qux  end\n  second");

  // Line mode selects full lines, backward allowed, trailing blanks trimmed.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Line, 2, 5, 1, 0), 20, page.fn()) ==
          "foo_bar baz-qux  end\n  second line");
  auto line_ranges = selection_ranges(make_sel(SelectionMode::Line, 1, 3, 2, 3), 20, page.fn());
  REQUIRE(line_ranges.size() == 2);
  REQUIRE(line_ranges[0].start_col == 0);
  REQUIRE(line_ranges[0].end_col == 20);
  REQUIRE(line_ranges[1].line == 2);
}

TEST_CASE("Selection: block mode is rectangular across lines", "[selection]") {
  Page page;
  page.add(0, "abcdefghij");
  page.add(1, "klmnopqrst");
  page.add(2, "uvwxyz");

  const auto sel = make_sel(SelectionMode::Block, 0, 2, 2, 4);
  const auto ranges = selection_ranges(sel, 20, page.fn());
  REQUIRE(ranges.size() == 3);
  REQUIRE(ranges[0].block);
  REQUIRE(ranges[0].start_col == 2);
  REQUIRE(ranges[0].end_col == 5);
  REQUIRE(extract_selection_text(sel, 20, page.fn()) == "cde\nmno\nwxy");

  // Backward block (anchor below/right of extent).
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Block, 2, 4, 0, 2), 20, page.fn()) ==
          "cde\nmno\nwxy");

  // View span clipping.
  const auto spans = selection_view_spans(ranges, 1, 2);
  REQUIRE(spans.size() == 2);
  REQUIRE(spans[0].row == 0);  // absolute line 1 -> view row 0
  REQUIRE(spans[0].block);
  REQUIRE(spans[1].row == 1);
}

TEST_CASE("Selection: wide characters and continuation cells", "[selection]") {
  Page page;
  page.cols = 10;
  Row row = Row::blank(10);
  // "a中b" : a at 0, 中 at 1-2 (lead + continuation), b at 3.
  row.cells[0].codepoint = 'a';
  row.cells[1].codepoint = U'中';
  row.cells[1].width = 2;
  row.cells[2].width = 0;
  row.cells[2].is_continuation();
  row.cells[3].codepoint = 'b';
  page.rows[0] = row;

  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 0, 0, 0, 3), 10, page.fn()) ==
          "a中b");
  // Selecting only the continuation half still copies the wide char.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 0, 2, 0, 2), 10, page.fn()) ==
          "中");
  // Selecting up to the lead half includes the continuation (whole char).
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Char, 0, 1, 0, 1), 10, page.fn()) ==
          "中");
  // Word selection treats the wide char as a word char.
  REQUIRE(extract_selection_text(make_sel(SelectionMode::Word, 0, 2, 0, 2), 10, page.fn()) ==
          "a中b");
}

TEST_CASE("Search: literal, case sensitivity, columns", "[search]") {
  Page page;
  page.cols = 30;
  page.add(0, "alpha beta ALPHA alpha");
  page.add(1, "nothing here");
  page.add(2, "xx alpha");

  const auto case_ins = search_rows({page.lookup(0), page.lookup(1), page.lookup(2)}, 100, "alpha",
                                    SearchOptions{false, false});
  REQUIRE(case_ins.size() == 4);
  REQUIRE(case_ins[0].line == 100);
  REQUIRE(case_ins[0].start_col == 0);
  REQUIRE(case_ins[0].end_col == 5);
  REQUIRE(case_ins[1].line == 100);
  REQUIRE(case_ins[1].start_col == 11);  // ALPHA
  REQUIRE(case_ins[2].start_col == 17);  // alpha
  REQUIRE(case_ins[3].line == 102);
  REQUIRE(case_ins[3].start_col == 3);
  REQUIRE(case_ins[3].end_col == 8);

  const auto case_sens = search_rows({page.lookup(0)}, 0, "alpha", SearchOptions{false, true});
  REQUIRE(case_sens.size() == 2);
  REQUIRE(case_sens[0].start_col == 0);
  REQUIRE(case_sens[1].start_col == 17);

  // Non-overlapping literal matches.
  Page p2;
  p2.add(0, "aaaa");
  const auto non_overlap = search_rows({p2.lookup(0)}, 0, "aa", SearchOptions{false, true});
  REQUIRE(non_overlap.size() == 2);
  REQUIRE(non_overlap[0].start_col == 0);
  REQUIRE(non_overlap[1].start_col == 2);

  REQUIRE(search_rows({page.lookup(0)}, 0, "", SearchOptions{}).empty());
}

TEST_CASE("Search: regular expressions and invalid patterns", "[search]") {
  Page page;
  page.cols = 30;
  page.add(0, "foo123bar fooXYZ");
  page.add(1, "abc abc abc");

  const auto re = search_rows({page.lookup(0)}, 5, "foo[0-9]+", SearchOptions{true, true});
  REQUIRE(re.size() == 1);
  REQUIRE(re[0].line == 5);
  REQUIRE(re[0].start_col == 0);
  REQUIRE(re[0].end_col == 6);

  const auto re_icase = search_rows({page.lookup(0)}, 0, "fooxyz", SearchOptions{true, false});
  REQUIRE(re_icase.size() == 1);
  REQUIRE(re_icase[0].start_col == 10);

  const auto all_abc = search_rows({page.lookup(1)}, 0, "abc", SearchOptions{true, true});
  REQUIRE(all_abc.size() == 3);
  REQUIRE(all_abc[2].start_col == 8);

  // Invalid regex returns no matches rather than throwing.
  REQUIRE(search_rows({page.lookup(0)}, 0, "([", SearchOptions{true, true}).empty());
}

TEST_CASE("Search: UTF-8 cell column mapping", "[search]") {
  Page page;
  page.cols = 20;
  page.add(0, "é中xé");  // é (1 col), 中 (2 cols), x (1), é (1)

  const auto m = search_rows({page.lookup(0)}, 0, "中x", SearchOptions{false, true});
  REQUIRE(m.size() == 1);
  REQUIRE(m[0].start_col == 1);
  REQUIRE(m[0].end_col == 4);  // 中 occupies cols 1-2, x at col 3 -> end exclusive 4

  const auto e = search_rows({page.lookup(0)}, 0, "é", SearchOptions{false, true});
  REQUIRE(e.size() == 2);
  REQUIRE(e[0].start_col == 0);
  REQUIRE(e[0].end_col == 1);
  REQUIRE(e[1].start_col == 4);
  REQUIRE(e[1].end_col == 5);
}

TEST_CASE("Selection: integration with Terminal grid", "[selection][terminal]") {
  Terminal t({.rows = 4, .cols = 20});
  t.feed("first line\r\nsecond line\r\nthird");
  const std::uint64_t first_screen = t.scrollback().first_line() + t.scrollback().size();
  auto lookup = [&](std::uint64_t line) -> const Row* {
    if (line >= first_screen) {
      const auto r = line - first_screen;
      return r < static_cast<std::uint64_t>(t.grid().rows()) ? &t.grid().row(static_cast<int>(r))
                                                              : nullptr;
    }
    const auto& sb = t.scrollback();
    if (sb.size() == 0 || line < sb.first_line()) return nullptr;
    const auto idx = line - sb.first_line();
    return idx < sb.size() ? &sb.at(static_cast<std::size_t>(idx)) : nullptr;
  };
  Selection sel;
  sel.active = true;
  sel.mode = SelectionMode::Char;
  sel.anchor = {first_screen, 6};
  sel.extent = {first_screen + 1, 5};
  REQUIRE(extract_selection_text(sel, 20, lookup) == "line\nsecond");
}
