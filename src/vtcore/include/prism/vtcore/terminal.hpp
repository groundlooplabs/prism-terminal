// SPDX-License-Identifier: MIT
// Prism vtcore — terminal state machine: grid, scrollback, parser, replies.
//
// Frozen interface (PLAN.md §1, M0/T0.2). Pure C++20, no Qt.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "prism/vtcore/attributes.hpp"
#include "prism/vtcore/cell.hpp"
#include "prism/vtcore/color.hpp"
#include "prism/vtcore/modes.hpp"
#include "prism/vtcore/observer.hpp"
#include "prism/vtcore/scrollback.hpp"

namespace prism::vtcore {

/// Text cursor position and deferred-wrap state.
struct Cursor {
  /// 0-based row/column of the cursor inside the active screen.
  int row = 0;
  int col = 0;
  /// The last column was written and the next printable character wraps.
  bool pending_wrap = false;

  friend constexpr bool operator==(const Cursor&, const Cursor&) = default;
};

/// Cursor shape selected by DECSCUSR (CSI Ps SP q).
enum class CursorShape : std::uint8_t { Block = 0, Underline = 1, Bar = 2 };

/// A complete VT terminal: parser + screen buffer + scrollback + modes.
///
/// Typical use:
///   Terminal term({.rows = 24, .cols = 80});
///   term.set_observer(&my_observer);
///   term.feed(pty_bytes);      // any chunking is equivalent
///   auto& g = term.grid();     // read-only view of the active screen
///   auto dirty = term.take_dirty_rows();
///
/// Thread-safety: not thread-safe. The session layer owns a Terminal on its
/// worker thread and hands snapshots/deltas to the GUI thread.
class Terminal final {
 public:
  struct Options {
    int rows = 24;
    int cols = 80;
    std::size_t scrollback_limit = 10000;
  };

  Terminal();
  explicit Terminal(Options options);
  ~Terminal();
  Terminal(Terminal&&) noexcept;
  Terminal& operator=(Terminal&&) noexcept;
  Terminal(const Terminal&) = delete;
  Terminal& operator=(const Terminal&) = delete;

  // ------------------------------------------------------------------ setup

  /// Observer must outlive its registration or be replaced with nullptr.
  void set_observer(Observer* observer);
  Observer* observer() const noexcept;

  /// Reset all terminal state (RIS / ESC c semantics, keeps dimensions and
  /// observer). Scrollback is cleared and the active screen is blanked.
  void reset();

  // ------------------------------------------------------------------ input

  /// Feed bytes from the application/pty. Chunk-safe: feeding the same byte
  /// stream as one buffer or as any sequence of chunks yields identical state.
  void feed(std::span<const std::byte> bytes);
  void feed(std::string_view bytes) {
    feed(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                    bytes.size()));
  }

  /// Resize the terminal. Reflows soft-wrapped lines on the primary screen;
  /// the alternate screen is simply resized (no reflow).
  void resize(int rows, int cols);

  // ------------------------------------------------------------------ state

  int rows() const noexcept;
  int cols() const noexcept;

  /// Read-only view of the active screen buffer (alt screen while active).
  const Grid& grid() const;
  /// Change the scrollback capacity live. Shrinking trims the oldest lines;
  /// the lines covering the current screen are never dropped.
  void set_scrollback_limit(std::size_t limit);
  std::size_t scrollback_limit() const noexcept;

  /// Read-only view of the primary screen buffer.
  const Grid& primary_grid() const;
  /// Read-only view of the alternate screen buffer.
  const Grid& alt_grid() const;
  const Scrollback& scrollback() const noexcept;

  const Cursor& cursor() const noexcept;
  const Modes& modes() const noexcept;
  /// Current SGR pen used for new cells.
  const Attributes& attributes() const noexcept;

  /// Cursor appearance from DECSCUSR; changing it marks the cursor dirty.
  CursorShape cursor_shape() const noexcept;
  bool cursor_blink() const noexcept;

  /// Set the cursor appearance (user preference from config). Later DECSCUSR
  /// sequences from the application override this again. Marks cursor dirty.
  void set_cursor_shape(CursorShape shape);
  void set_cursor_blink(bool blink);

  /// Current window title from OSC 0/2 (empty until set).
  const std::string& title() const noexcept;
  /// OSC 8 hyperlink currently active (empty when none).
  const std::string& hyperlink_uri() const noexcept;
  const std::string& hyperlink_id() const noexcept;
  /// URI for a Cell::link id (empty for 0 or unknown ids).
  const std::string& link_uri(std::uint16_t link) const noexcept;

  /// Current theme palette entry (OSC 4 overrides applied).
  Rgb palette_color(int index) const;
  /// Default terminal colors as seen by OSC 10/11/12 (10=fg, 11=bg, 12=cursor).
  Rgb default_color(int which) const;
  /// Current OSC 4 palette (0..255).
  const std::array<Rgb, 256>& palette() const noexcept;

  // --------------------------------------------------------------- dirtying

  /// Rows of the active screen changed since the last call. Clears the row
  /// dirty flags. Rows are sorted ascending and unique.
  std::vector<int> take_dirty_rows();
  /// Marks every row of both screens dirty (e.g. after a theme/font change).
  void mark_all_dirty();
  /// Cursor moved / changed since last clear.
  bool cursor_dirty() const noexcept;
  void clear_cursor_dirty();
  /// True if anything changed since the last take_dirty_rows/clear.
  bool has_dirty() const noexcept;

  // ------------------------------------------------ mouse / keyboard (T1.4)
  // Encoders live in keyboard.hpp / mouse.hpp so the GUI layer can use them
  // without touching Terminal internals.

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace prism::vtcore
