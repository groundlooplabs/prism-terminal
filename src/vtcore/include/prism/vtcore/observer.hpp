// SPDX-License-Identifier: MIT
// Prism vtcore — observer callbacks delivered synchronously from feed().
#pragma once

#include <string_view>

#include "prism/vtcore/color.hpp"

namespace prism::vtcore {

/// Prompt marks from OSC 133 (semantic shell integration, PLAN.md §2).
struct PromptMark {
  enum class Kind : std::uint8_t {
    PromptStart,  ///< A — start of the prompt (PS1)
    InputStart,   ///< B — end of prompt, start of user input
    OutputStart,  ///< C — command executed, output begins
    CommandEnd,   ///< D — command finished; exit_code valid if >= 0
  };
  Kind kind = Kind::PromptStart;
  /// Exit status for CommandEnd, -1 otherwise/unknown.
  int exit_code = -1;
};

/// Receives semantic events decoded by Terminal. All methods have defaults so
/// observers only override what they need. Callbacks run on the thread calling
/// Terminal::feed(); implementations must not call back into the Terminal.
class Observer {
 public:
  virtual ~Observer() = default;

  /// OSC 0 (icon+title) or OSC 2 (title). `osc` is 0 or 2.
  virtual void on_title_changed(std::string_view title, int osc) {
    (void)title;
    (void)osc;
  }
  /// BEL (0x07) or ST-terminated string terminator as bell.
  virtual void on_bell() {}
  /// OSC 7 — working directory (`file://host/path`, percent-decoded path).
  virtual void on_cwd_changed(std::string_view cwd) { (void)cwd; }
  /// OSC 133 prompt marks.
  virtual void on_prompt_mark(const PromptMark& mark) { (void)mark; }
  /// OSC 8 hyperlink state changed (`uri` empty means hyperlink ended).
  virtual void on_hyperlink_changed(std::string_view uri, std::string_view id) {
    (void)uri;
    (void)id;
  }
  /// OSC 52 with data. `selection` is "c", "p", "s", "0".."7" etc.;
  /// `data` is the decoded payload bytes.
  virtual void on_clipboard_request(std::string_view selection, std::string_view data) {
    (void)selection;
    (void)data;
  }
  /// OSC 52 with "?" — the application asks for the clipboard contents. The
  /// app answers by feeding an OSC 52 reply or writing to the pty directly.
  virtual void on_clipboard_query(std::string_view selection) { (void)selection; }
  /// OSC 4 changed palette index `index` (0..255).
  virtual void on_palette_changed(int index, const Color& color) {
    (void)index;
    (void)color;
  }
  /// OSC 10/11/12 changed default fg/bg/cursor color.
  /// `which` is 10 (foreground), 11 (background) or 12 (cursor).
  virtual void on_default_color_changed(int which, const Color& color) {
    (void)which;
    (void)color;
  }
  /// DECSET/DECRST (or SM/RM) toggled a mode. `private_mode` is true for '?'.
  virtual void on_mode_changed(int mode, bool enabled, bool private_mode) {
    (void)mode;
    (void)enabled;
    (void)private_mode;
  }
  /// Terminal-generated reply bytes for the application (DA, DSR, OSC color
  /// queries, XTVERSION...). The session should write these to the pty.
  virtual void on_write_back(std::string_view bytes) { (void)bytes; }
};

}  // namespace prism::vtcore
