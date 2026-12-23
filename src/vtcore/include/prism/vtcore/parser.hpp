// SPDX-License-Identifier: MIT
// Prism vtcore — Paul Williams compatible VT parser state machine.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prism::vtcore {

/// One CSI parameter. `value` is -1 when omitted. Colon-separated sub-
/// parameters are stored in `sub` (the final value lives in `value`), e.g.
/// `38:2::1:2:3` → {sub={38,2,-1,1,2}, value=3}.
struct CsiParam {
  std::int32_t value = -1;
  std::vector<std::int32_t> sub;
};

/// Sink receiving decoded parser actions. Implemented by Terminal.
class ParserSink {
 public:
  virtual ~ParserSink() = default;
  /// A printable code point (UTF-8 already decoded; invalid input is
  /// reported as U+FFFD).
  virtual void print(char32_t codepoint) = 0;
  /// A C0/C1 control character (0x00..0x1F, 0x7F is ignored, 0x80..0x9F).
  virtual void execute(std::uint8_t byte) = 0;
  virtual void esc_dispatch(std::uint8_t final,
                            std::string_view intermediates) = 0;
  virtual void csi_dispatch(std::uint8_t private_marker,
                            std::string_view intermediates,
                            const std::vector<CsiParam>& params,
                            std::uint8_t final) = 0;
  /// OSC payload without the introducer/terminator (raw bytes).
  virtual void osc_dispatch(std::string_view data) = 0;
  virtual void dcs_hook(std::uint8_t private_marker,
                        std::string_view intermediates,
                        const std::vector<CsiParam>& params,
                        std::uint8_t final) = 0;
  virtual void dcs_put(std::uint8_t byte) = 0;
  virtual void dcs_unhook() = 0;
};

/// Incremental VT parser: chunk-safe (state carries across feed() calls),
/// handles UTF-8 split across chunks, supports BEL- and ST-terminated OSC,
/// DCS pass-through, and C1 controls.
class Parser {
 public:
  explicit Parser(ParserSink& sink);

  /// Feed bytes. Any byte count is allowed, including zero and one-byte chunks.
  void feed(std::span<const std::byte> bytes);
  void feed(std::string_view bytes) {
    feed(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                    bytes.size()));
  }
  /// Abort any in-progress sequence and return to ground (does not reset the
  /// sink). Called by Terminal::reset().
  void reset();

  /// True when no escape/control string is in progress.
  bool at_ground() const noexcept;

 private:
  enum class State : std::uint8_t {
    Ground,
    Escape,
    EscapeIntermediate,
    CsiEntry,
    CsiParam,
    CsiIntermediate,
    CsiIgnore,
    DcsEntry,
    DcsParam,
    DcsIntermediate,
    DcsPassthrough,
    DcsIgnore,
    OscString,
    SosPmApcString,
  };

  void step(std::uint8_t b);
  void step_ground(std::uint8_t b);
  void dispatch_print_bytes(std::span<const std::uint8_t> bytes);
  void handle_codepoint(char32_t cp);
  void clear_sequence();
  void enter_csi();
  void enter_dcs();
  void enter_osc();
  void collect(std::uint8_t b);
  void param(std::uint8_t b, bool is_separator);
  void esc_dispatch(std::uint8_t final);
  void csi_dispatch(std::uint8_t final);
  void osc_end();
  void dcs_hook(std::uint8_t final);
  void dcs_unhook();

  ParserSink& sink_;
  State state_ = State::Ground;

  // UTF-8 incremental decoder.
  std::uint32_t utf8_cp_ = 0;
  std::uint8_t utf8_remaining_ = 0;
  std::uint8_t utf8_min_ = 0x80;
  std::uint8_t utf8_max_ = 0xBF;
  std::uint8_t pending_byte_ = 0;
  bool have_pending_byte_ = false;

  // Escape / CSI collection.
  std::string intermediates_;
  std::string string_buf_;
  std::vector<CsiParam> params_;
  bool any_param_ = false;
  CsiParam cur_;
  std::uint8_t private_marker_ = 0;
  bool osc_esc_ = false;         // ESC seen inside OSC: waiting for '\'
  bool dcs_esc_ = false;         // ESC seen inside DCS
  bool string_overflow_ = false;

  static void append_utf8(std::string& out, char32_t cp);
};

}  // namespace prism::vtcore
