// SPDX-License-Identifier: MIT
// Prism session — immutable snapshot handed from the worker thread to the UI.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "prism/vtcore/attributes.hpp"
#include "prism/vtcore/cell.hpp"
#include "prism/vtcore/modes.hpp"
#include "prism/vtcore/terminal.hpp"

namespace prism::session {

/// Highlight span in view coordinates (0-based row within Snapshot::view,
/// columns [start_col, end_col) in cells).
struct HighlightSpan {
  int row = 0;
  int start_col = 0;
  int end_col = 0;
  bool block = false;    ///< block (rectangular) selection
  bool current = false;  ///< current search match
};

/// Exit-status gutter span for a command output block (view coordinates,
/// inclusive rows). `exit_code` is -1 when unknown.
struct PromptGutterSpan {
  int start_row = 0;
  int end_row = 0;
  int exit_code = -1;
};

/// Complete render state for one frame. Copied on the worker thread while
/// holding its own Terminal; immutable once published to the GUI thread.
struct Snapshot {
  std::uint64_t sequence = 0;

  int rows = 0;
  int cols = 0;

  /// Visible rows, top to bottom, in view order. May include scrollback rows
  /// when scrolled up; row 0 is absolute line `first_view_line`.
  std::vector<vtcore::Row> view;
  /// Absolute id of the first visible line. Line ids grow monotonically as
  /// content scrolls into scrollback: scrollback occupies
  /// [first_screen_line - scrollback_lines, first_screen_line), the active
  /// screen occupies [first_screen_line, first_screen_line + rows).
  std::uint64_t first_view_line = 0;
  std::uint64_t first_screen_line = 0;
  std::size_t scrollback_lines = 0;

  /// Lines scrolled up into history (0 = following live output).
  int scroll_offset = 0;

  /// Cursor in active-screen coordinates. Its view row is
  /// `cursor.row + scroll_offset` (hidden when outside [0, rows)).
  vtcore::Cursor cursor;
  vtcore::Modes modes;
  vtcore::CursorShape cursor_shape = vtcore::CursorShape::Block;
  bool cursor_blink = true;

  std::string title;
  /// OSC 8 URIs for the Cell::link ids present in `view`.
  std::unordered_map<std::uint16_t, std::string> links;

  /// Selection highlight spans clipped to the view.
  std::vector<HighlightSpan> selection;
  /// Search highlight spans clipped to the view.
  std::vector<HighlightSpan> search_spans;
  int search_total = 0;
  int search_current = -1;

  /// Prompt-mark UI (OSC 133): gutter spans for completed command outputs.
  /// Empty in the alternate screen (prompt marks belong to the shell's
  /// main-screen history and must not overlay TUIs).
  std::vector<PromptGutterSpan> prompt_gutters;

  /// True when there is no color/selection/search override active for cells.
  bool has_selection() const noexcept { return !selection.empty(); }
};

}  // namespace prism::session
