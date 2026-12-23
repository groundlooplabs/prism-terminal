// SPDX-License-Identifier: MIT
#include "prism/session/selection.hpp"

#include <algorithm>
#include <utility>

namespace prism::session {

namespace {

int clamp_col(int col, int cols) {
  if (col < 0) return 0;
  if (col >= cols) return cols > 0 ? cols - 1 : 0;
  return col;
}

char32_t cell_cp(const vtcore::Row* row, int col) {
  if (row == nullptr || col < 0 || col >= static_cast<int>(row->cells.size())) return 0;
  const vtcore::Cell& c = row->cells[static_cast<std::size_t>(col)];
  if (c.is_continuation()) return 0;
  return c.codepoint;
}

/// Expand `col` on `line` to a word boundary [start, end) (end exclusive).
std::pair<int, int> word_span(const LineLookup& line_at, std::uint64_t line, int col, int cols) {
  const vtcore::Row* row = line_at ? line_at(line) : nullptr;
  // A click on the continuation half of a wide character targets the lead.
  if (row != nullptr && col > 0 && col < cols &&
      row->cells[static_cast<std::size_t>(col)].is_continuation()) {
    col = col - 1;
  }
  const char32_t cp = cell_cp(row, col);
  if (cp == 0 || !is_word_char(cp)) {
    return {col, std::min(cols, col + 1)};
  }
  int start = col;
  while (start > 0) {
    const int prev = start - 1;
    const char32_t p = cell_cp(row, prev);
    // Wide char continuation: step over the whole character.
    if (p == 0) {
      if (prev > 0 && cell_cp(row, prev - 1) != 0) {
        if (!is_word_char(cell_cp(row, prev - 1))) break;
        --start;
        continue;
      }
      break;
    }
    if (!is_word_char(p)) break;
    start = prev;
  }
  const int first_width = (row != nullptr && col < cols &&
                           row->cells[static_cast<std::size_t>(col)].is_wide())
                              ? 2
                              : 1;
  int end = col + first_width;
  while (end < cols) {
    const char32_t p = cell_cp(row, end);
    if (p == 0) {
      // Continuation cell of the current wide character.
      ++end;
      continue;
    }
    if (!is_word_char(p)) break;
    ++end;
  }
  return {start, end};
}

}  // namespace

bool is_word_char(char32_t cp) {
  if (cp >= 0x80) return true;
  if (cp >= '0' && cp <= '9') return true;
  if (cp >= 'A' && cp <= 'Z') return true;
  if (cp >= 'a' && cp <= 'z') return true;
  return cp == '_';
}

std::vector<SelectionRange> selection_ranges(const Selection& selection, int cols,
                                             const LineLookup& line_at) {
  std::vector<SelectionRange> out;
  if (!selection.active || cols <= 0) return out;

  SelectionPoint a;
  SelectionPoint b;
  const bool forward = selection.anchor.line < selection.extent.line ||
                       (selection.anchor.line == selection.extent.line &&
                        selection.anchor.col <= selection.extent.col);
  a = forward ? selection.anchor : selection.extent;
  b = forward ? selection.extent : selection.anchor;
  a.col = clamp_col(a.col, cols);
  b.col = clamp_col(b.col, cols);

  if (selection.mode == SelectionMode::Block) {
    const int start = std::min(a.col, b.col);
    const int end = std::max(a.col, b.col) + 1;
    for (std::uint64_t line = a.line; line <= b.line; ++line) {
      out.push_back({line, start, end, true});
      if (line == b.line) break;  // overflow guard
    }
    return out;
  }

  if (selection.mode == SelectionMode::Line) {
    for (std::uint64_t line = a.line; line <= b.line; ++line) {
      out.push_back({line, 0, cols, false});
      if (line == b.line) break;
    }
    return out;
  }

  if (selection.mode == SelectionMode::Word) {
    const auto start_span = word_span(line_at, a.line, a.col, cols);
    const auto end_span = word_span(line_at, b.line, b.col, cols);
    for (std::uint64_t line = a.line; line <= b.line; ++line) {
      int start = 0;
      int end = cols;
      if (line == a.line) start = start_span.first;
      if (line == b.line) end = end_span.second;
      if (line == a.line && line == b.line) {
        start = start_span.first;
        end = end_span.second;
      }
      if (start < end) out.push_back({line, start, end, false});
      if (line == b.line) break;
    }
    return out;
  }

  // Character (stream) selection.
  for (std::uint64_t line = a.line; line <= b.line; ++line) {
    int start = 0;
    int end = cols;
    if (line == a.line) start = a.col;
    if (line == b.line) end = b.col + 1;
    if (line == a.line && line == b.line) {
      start = a.col;
      end = b.col + 1;
    }
    end = std::min(end, cols);
    if (start < end) out.push_back({line, start, end, false});
    if (line == b.line) break;
  }
  return out;
}

std::vector<ViewSpan> selection_view_spans(const std::vector<SelectionRange>& ranges,
                                           std::uint64_t first_view_line, int rows) {
  std::vector<ViewSpan> out;
  for (const auto& r : ranges) {
    if (r.line < first_view_line) continue;
    const std::uint64_t off = r.line - first_view_line;
    if (off >= static_cast<std::uint64_t>(rows)) continue;
    out.push_back({static_cast<int>(off), r.start_col, r.end_col, r.block});
  }
  return out;
}

std::string row_text_range(const vtcore::Row& row, int start_col, int end_col) {
  const int cols = static_cast<int>(row.cells.size());
  start_col = std::max(0, std::min(start_col, cols));
  end_col = std::max(start_col, std::min(end_col, cols));
  std::string out;
  for (int col = start_col; col < end_col; ++col) {
    const vtcore::Cell& c = row.cells[static_cast<std::size_t>(col)];
    if (c.is_continuation()) continue;
    if (c.codepoint != 0) vtcore::append_utf8(out, c.codepoint);
    if (c.combining != 0) vtcore::append_utf8(out, c.combining);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::string extract_selection_text(const Selection& selection, int cols,
                                   const LineLookup& line_at) {
  const auto ranges = selection_ranges(selection, cols, line_at);
  std::string out;
  bool first = true;
  vtcore::Row blank = vtcore::Row::blank(cols);
  for (const auto& r : ranges) {
    const vtcore::Row* row = line_at ? line_at(r.line) : nullptr;
    if (row == nullptr) row = &blank;
    int start = r.start_col;
    int end = r.end_col;
    // If the range starts on a continuation cell, include its lead cell.
    if (start > 0 && start < cols &&
        row->cells[static_cast<std::size_t>(start)].is_continuation()) {
      --start;
    }
    // If the range ends on the lead half of a wide char, include the whole
    // character (and conversely when it starts on a continuation).
    if (end > 0) {
      const int last = end - 1;
      if (last < cols && row->cells[static_cast<std::size_t>(last)].is_wide()) {
        end = std::min(cols, end + 1);
      }
    }
    const std::string text = row_text_range(*row, start, end);
    if (!first) out.push_back('\n');
    out += text;
    first = false;
  }
  return out;
}

}  // namespace prism::session
