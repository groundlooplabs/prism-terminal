// SPDX-License-Identifier: MIT
// Prism vtcore — grid cell and row storage.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "prism/vtcore/attributes.hpp"

namespace prism::vtcore {

/// One character cell.
///
/// Wide characters occupy two consecutive cells: the lead cell has
/// `width == 2` and holds the codepoint; the trailing cell has `width == 0`
/// (continuation) and is skipped by printers/renderers.
/// A combining mark attached to the previous cell is stored in `combining`
/// (0 = none).
struct Cell {
  char32_t codepoint = ' ';
  /// Second grapheme codepoint (combining mark / variation selector), or 0.
  char32_t combining = 0;
  Attributes attrs;
  /// 0 = continuation of a wide char, 1 = narrow, 2 = wide lead.
  std::uint8_t width = 1;
  /// OSC 8 hyperlink id (see Terminal::link_uri), or 0 for none.
  std::uint16_t link = 0;

  constexpr bool is_continuation() const noexcept { return width == 0; }
  constexpr bool is_wide() const noexcept { return width == 2; }

  friend constexpr bool operator==(const Cell&, const Cell&) = default;
};

/// One row of the grid plus bookkeeping used by the renderer and reflow.
struct Row {
  std::vector<Cell> cells;
  /// Soft-wrap marker: the logical line continues on the next row. Set when
  /// autowrap caused a line break (not when a hard newline did).
  bool wrapped = false;
  /// Renderer dirty flag; cleared via Terminal::take_dirty_rows().
  bool dirty = true;

  static Row blank(int cols);
};

/// Lightweight read-only view over the active screen buffer.
class Grid {
 public:
  Grid() = default;
  explicit Grid(const std::vector<Row>* rows) noexcept : rows_(rows) {}

  int rows() const noexcept { return rows_ ? static_cast<int>(rows_->size()) : 0; }
  int cols() const noexcept {
    return (rows_ && !rows_->empty()) ? static_cast<int>((*rows_)[0].cells.size()) : 0;
  }
  bool empty() const noexcept { return rows() == 0; }

  /// Row access, 0-based from the top of the active screen.
  const Row& row(int r) const { return (*rows_)[static_cast<std::size_t>(r)]; }
  const Cell& cell(int r, int c) const {
    return (*rows_)[static_cast<std::size_t>(r)].cells[static_cast<std::size_t>(c)];
  }
  std::vector<Row>::const_iterator begin() const { return rows_->begin(); }
  std::vector<Row>::const_iterator end() const { return rows_->end(); }

  /// Convenience: plain-text dump of row `r` with trailing blanks trimmed.
  /// Wide continuations are skipped; combining marks are appended as UTF-8.
  std::string row_text(int r) const;
  /// Every row joined by '\n' (no trailing newline), trailing blanks trimmed.
  std::string text() const;

 private:
  const std::vector<Row>* rows_ = nullptr;
};

/// Append `cp` to `out` as UTF-8.
void append_utf8(std::string& out, char32_t cp);

}  // namespace prism::vtcore
