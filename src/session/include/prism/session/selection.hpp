// SPDX-License-Identifier: MIT
// Prism session — selection geometry and text extraction (pure C++20).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "prism/vtcore/cell.hpp"

namespace prism::session {

enum class SelectionMode : std::uint8_t {
  Char = 0,   ///< stream selection between two cells (inclusive)
  Word = 1,   ///< word-granular selection (double-click)
  Line = 2,   ///< full lines (triple-click)
  Block = 3,  ///< rectangular block (Alt+drag)
};

/// A selection endpoint in absolute line / cell column coordinates.
/// `col` is a cell column in [0, cols-1]; the cell under the endpoint is
/// included.
struct SelectionPoint {
  std::uint64_t line = 0;
  int col = 0;
};

struct Selection {
  bool active = false;
  SelectionMode mode = SelectionMode::Char;
  SelectionPoint anchor;
  SelectionPoint extent;
};

/// One selected cell range on a single absolute line (`end_col` exclusive).
struct SelectionRange {
  std::uint64_t line = 0;
  int start_col = 0;
  int end_col = 0;
  bool block = false;
};

/// One highlight span in view coordinates (`end_col` exclusive).
struct ViewSpan {
  int row = 0;
  int start_col = 0;
  int end_col = 0;
  bool block = false;
};

/// Returns the row for an absolute line id, or nullptr if it does not exist.
using LineLookup = std::function<const vtcore::Row*(std::uint64_t line)>;

/// Expand a selection into per-line column ranges. `Word` and `Line` modes
/// consume row contents via `line_at`; all modes clamp columns to [0, cols).
std::vector<SelectionRange> selection_ranges(const Selection& selection, int cols,
                                             const LineLookup& line_at);

/// Clip absolute-line ranges to the view [first_view_line, first_view_line+rows).
std::vector<ViewSpan> selection_view_spans(const std::vector<SelectionRange>& ranges,
                                           std::uint64_t first_view_line, int rows);

/// Extract selected text. Cell continuations are skipped, lines are joined by
/// '\n', trailing blank cells are trimmed on every line (block mode trims each
/// row independently; char/word/line join lines in order). If a range selects
/// only the continuation half of a wide char, the wide char is still copied.
std::string extract_selection_text(const Selection& selection, int cols,
                                   const LineLookup& line_at);

/// Text of cells [start_col, end_col) in a row, skipping continuations and
/// trimming trailing blanks.
std::string row_text_range(const vtcore::Row& row, int start_col, int end_col);

/// True for characters considered part of a word: alphanumeric ASCII and '_'
/// plus any non-ASCII code point.
bool is_word_char(char32_t cp);

}  // namespace prism::session
