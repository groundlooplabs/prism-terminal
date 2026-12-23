// SPDX-License-Identifier: MIT
#include "prism/vtcore/parser.hpp"

#include <array>

namespace prism::vtcore {

namespace {

constexpr std::size_t kMaxStringBytes = 16 * 1024 * 1024;
constexpr std::int32_t kMaxParamValue = 999999;

bool is_intermediate(std::uint8_t b) { return b >= 0x20 && b <= 0x2F; }
bool is_digit(std::uint8_t b) { return b >= 0x30 && b <= 0x39; }
bool is_csi_final(std::uint8_t b) { return b >= 0x40 && b <= 0x7E; }

}  // namespace

Parser::Parser(ParserSink& sink) : sink_(sink) {}

bool Parser::at_ground() const noexcept { return state_ == State::Ground && utf8_remaining_ == 0; }

void Parser::reset() {
  state_ = State::Ground;
  utf8_cp_ = 0;
  utf8_remaining_ = 0;
  utf8_min_ = 0x80;
  utf8_max_ = 0xBF;
  have_pending_byte_ = false;
  pending_byte_ = 0;
  clear_sequence();
}

void Parser::clear_sequence() {
  intermediates_.clear();
  string_buf_.clear();
  params_.clear();
  any_param_ = false;
  cur_ = {};
  private_marker_ = 0;
  string_overflow_ = false;
  osc_esc_ = false;
  dcs_esc_ = false;
}

void Parser::collect(std::uint8_t b) { intermediates_.push_back(static_cast<char>(b)); }

void Parser::append_utf8(std::string& out, char32_t cp) {
  const auto v = static_cast<std::uint32_t>(cp);
  if (v < 0x80) {
    out.push_back(static_cast<char>(v));
  } else if (v < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (v >> 6)));
    out.push_back(static_cast<char>(0x80 | (v & 0x3F)));
  } else if (v < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (v >> 12)));
    out.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (v & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (v >> 18)));
    out.push_back(static_cast<char>(0x80 | ((v >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (v & 0x3F)));
  }
}

void Parser::enter_csi() {
  clear_sequence();
  state_ = State::CsiEntry;
}

void Parser::enter_dcs() {
  clear_sequence();
  state_ = State::DcsEntry;
}

void Parser::enter_osc() {
  clear_sequence();
  state_ = State::OscString;
}

void Parser::feed(std::span<const std::byte> bytes) {
  for (const std::byte raw : bytes) {
    auto b = static_cast<std::uint8_t>(raw);
    // Re-process loop: a byte rejected as an invalid UTF-8 continuation is
    // re-examined as a fresh ground-state byte.
    for (;;) {
      if (have_pending_byte_) {
        have_pending_byte_ = false;
        b = pending_byte_;
      }
      step(b);
      if (!have_pending_byte_) break;
    }
  }
}

void Parser::handle_codepoint(char32_t cp) {
  if (cp <= 0x9F) {
    const auto b = static_cast<std::uint8_t>(cp);
    if (b == 0x90) {
      enter_dcs();
    } else if (b == 0x9B) {
      enter_csi();
    } else if (b == 0x9D) {
      enter_osc();
    } else if (b == 0x9C) {
      // ST alone: ignore.
    } else if (b == 0x98 || b == 0x9E || b == 0x9F) {
      clear_sequence();
      state_ = State::SosPmApcString;
    } else if (b >= 0x80) {
      sink_.execute(b);
    } else {
      sink_.print(cp);
    }
    return;
  }
  sink_.print(cp);
}

void Parser::step_ground(std::uint8_t b) {
  if (b < 0x80) {
    if (utf8_remaining_ != 0) {
      // An ASCII byte interrupted a multi-byte UTF-8 sequence.
      utf8_remaining_ = 0;
      utf8_cp_ = 0;
      utf8_min_ = 0x80;
      utf8_max_ = 0xBF;
      sink_.print(0xFFFD);
    }
    if (b == 0x1B) {
      clear_sequence();
      state_ = State::Escape;
    } else if (b < 0x20) {
      sink_.execute(b);
    } else if (b != 0x7F) {
      sink_.print(b);
    }
    return;
  }

  // b >= 0x80: UTF-8 decode. A raw C1 byte at a character boundary is
  // treated as a C1 control for compatibility with 8-bit streams.
  if (utf8_remaining_ == 0) {
    if (b >= 0x80 && b <= 0x9F) {
      handle_codepoint(b);
      return;
    }
    if (b >= 0xC2 && b <= 0xDF) {
      utf8_cp_ = b & 0x1Fu;
      utf8_remaining_ = 1;
      utf8_min_ = 0x80;
      utf8_max_ = 0xBF;
    } else if (b >= 0xE0 && b <= 0xEF) {
      utf8_cp_ = b & 0x0Fu;
      utf8_remaining_ = 2;
      if (b == 0xE0) {
        utf8_min_ = 0xA0;
        utf8_max_ = 0xBF;
      } else if (b == 0xED) {
        utf8_min_ = 0x80;
        utf8_max_ = 0x9F;
      } else {
        utf8_min_ = 0x80;
        utf8_max_ = 0xBF;
      }
    } else if (b >= 0xF0 && b <= 0xF4) {
      utf8_cp_ = b & 0x07u;
      utf8_remaining_ = 3;
      if (b == 0xF0) {
        utf8_min_ = 0x90;
        utf8_max_ = 0xBF;
      } else if (b == 0xF4) {
        utf8_min_ = 0x80;
        utf8_max_ = 0x8F;
      } else {
        utf8_min_ = 0x80;
        utf8_max_ = 0xBF;
      }
    } else {
      // Invalid lead byte (stray continuation, overlong C0/C1, F5..FF).
      sink_.print(0xFFFD);
    }
    return;
  }

  if (b < utf8_min_ || b > utf8_max_) {
    // Invalid continuation: emit replacement, then reprocess this byte.
    utf8_remaining_ = 0;
    utf8_cp_ = 0;
    utf8_min_ = 0x80;
    utf8_max_ = 0xBF;
    sink_.print(0xFFFD);
    have_pending_byte_ = true;
    pending_byte_ = b;
    return;
  }

  utf8_cp_ = (utf8_cp_ << 6) | (b & 0x3Fu);
  utf8_min_ = 0x80;
  utf8_max_ = 0xBF;
  if (--utf8_remaining_ == 0) {
    const auto cp = static_cast<char32_t>(utf8_cp_);
    utf8_cp_ = 0;
    handle_codepoint(cp);
  }
}

void Parser::esc_dispatch(std::uint8_t final) {
  sink_.esc_dispatch(final, intermediates_);
  clear_sequence();
  state_ = State::Ground;
}

void Parser::csi_dispatch(std::uint8_t final) {
  if (any_param_) {
    params_.push_back(cur_);
  }
  // Copy: the sink may re-enter the parser, so clear our state first.
  std::vector<CsiParam> params = std::move(params_);
  const std::string intermediates = intermediates_;
  const std::uint8_t marker = private_marker_;
  params_.clear();
  cur_ = {};
  any_param_ = false;
  intermediates_.clear();
  private_marker_ = 0;
  state_ = State::Ground;
  sink_.csi_dispatch(marker, intermediates, params, final);
}

void Parser::osc_end() {
  std::string payload = std::move(string_buf_);
  string_buf_.clear();
  const bool overflow = string_overflow_;
  string_overflow_ = false;
  osc_esc_ = false;
  state_ = State::Ground;
  if (!overflow) {
    sink_.osc_dispatch(payload);
  }
}

void Parser::dcs_hook(std::uint8_t final) {
  if (any_param_) {
    params_.push_back(cur_);
  }
  state_ = State::DcsPassthrough;
  string_overflow_ = false;
  dcs_esc_ = false;
  sink_.dcs_hook(private_marker_, intermediates_, params_, final);
}

void Parser::dcs_unhook() {
  dcs_esc_ = false;
  sink_.dcs_unhook();
}

void Parser::step(std::uint8_t b) {
  switch (state_) {
    case State::Ground:
      step_ground(b);
      return;

    case State::OscString: {
      if (osc_esc_) {
        if (b == '\\') {
          osc_end();
          return;
        }
        // ESC followed by anything else cancels the OSC and starts an escape.
        string_buf_.clear();
        string_overflow_ = false;
        osc_esc_ = false;
        clear_sequence();
        state_ = State::Escape;
        step(b);
        return;
      }
      if (b == 0x07) {
        osc_end();
        return;
      }
      if (b == 0x1B) {
        osc_esc_ = true;
        return;
      }
      if (b == 0x18 || b == 0x1A) {
        string_buf_.clear();
        string_overflow_ = false;
        state_ = State::Ground;
        return;
      }
      if (b == 0x9C) {
        // Raw 8-bit ST, but only when it is not part of a UTF-8 sequence.
        const bool valid_tail = string_buf_.empty() ||
                                ((static_cast<unsigned char>(string_buf_.back()) & 0x80) == 0);
        if (valid_tail) {
          osc_end();
          return;
        }
      }
      if (b < 0x20) return;  // other C0 ignored inside OSC
      if (!string_overflow_) {
        if (string_buf_.size() >= kMaxStringBytes) {
          string_overflow_ = true;
          string_buf_.clear();
          string_buf_.shrink_to_fit();
        } else {
          string_buf_.push_back(static_cast<char>(b));
        }
      }
      return;
    }

    case State::SosPmApcString:
      if (b == 0x1B) {
        clear_sequence();
        state_ = State::Escape;
      } else if (b == 0x18 || b == 0x1A || b == 0x9C) {
        state_ = State::Ground;
      }
      return;

    case State::Escape:
      if (b == 0x1B) {
        clear_sequence();
        state_ = State::Escape;
      } else if (b == 0x18 || b == 0x1A) {
        sink_.execute(b);
        clear_sequence();
        state_ = State::Ground;
      } else if (b < 0x20) {
        sink_.execute(b);
      } else if (b == 0x7F) {
        // ignore
      } else if (is_intermediate(b)) {
        collect(b);
        state_ = State::EscapeIntermediate;
      } else if (b == '[') {
        enter_csi();
      } else if (b == ']') {
        enter_osc();
      } else if (b == 'P') {
        enter_dcs();
      } else if (b == 'X' || b == '^' || b == '_') {
        clear_sequence();
        state_ = State::SosPmApcString;
      } else if (b >= 0x30 && b <= 0x7E) {
        esc_dispatch(b);
      } else if (b == 0x90) {
        enter_dcs();
      } else if (b == 0x9B) {
        enter_csi();
      } else if (b == 0x9D) {
        enter_osc();
      } else if (b == 0x9C) {
        clear_sequence();
        state_ = State::Ground;
      } else if (b >= 0x80 && b <= 0x9F) {
        sink_.execute(b);
      }
      return;

    case State::EscapeIntermediate:
      if (b == 0x1B) {
        clear_sequence();
        state_ = State::Escape;
      } else if (b == 0x18 || b == 0x1A) {
        sink_.execute(b);
        clear_sequence();
        state_ = State::Ground;
      } else if (b < 0x20) {
        sink_.execute(b);
      } else if (b == 0x7F) {
        // ignore
      } else if (is_intermediate(b)) {
        collect(b);
      } else if (b >= 0x30 && b <= 0x7E) {
        esc_dispatch(b);
      }
      return;

    case State::CsiEntry:
    case State::CsiParam:
    case State::CsiIntermediate:
    case State::CsiIgnore:
      if (b == 0x1B) {
        clear_sequence();
        state_ = State::Escape;
        return;
      }
      if (b == 0x18 || b == 0x1A) {
        sink_.execute(b);
        clear_sequence();
        state_ = State::Ground;
        return;
      }
      if (b < 0x20) {
        sink_.execute(b);
        return;
      }
      if (b == 0x7F) return;
      if (b >= 0x80) {
        if (b == 0x9B) {
          enter_csi();
        } else if (b == 0x9D) {
          enter_osc();
        } else if (b == 0x90) {
          enter_dcs();
        } else if (b == 0x9C) {
          clear_sequence();
          state_ = State::Ground;
        } else if (b >= 0x98 && b <= 0x9F) {
          clear_sequence();
          state_ = State::SosPmApcString;
        } else if (b >= 0x80 && b <= 0x8F) {
          sink_.execute(b);
        }
        return;
      }

      if (state_ == State::CsiEntry) {
        if (is_digit(b) || b == ':' || b == ';') {
          any_param_ = true;
          if (b == ':') {
            cur_.sub.push_back(cur_.value);
            cur_.value = -1;
          } else if (b == ';') {
            params_.push_back(cur_);
            cur_ = {};
          } else {
            cur_.value = (cur_.value < 0 ? 0 : cur_.value) * 10 + (b - '0');
            if (cur_.value > kMaxParamValue) cur_.value = kMaxParamValue;
          }
          state_ = State::CsiParam;
        } else if (b >= 0x3C && b <= 0x3F) {
          private_marker_ = b;
          state_ = State::CsiParam;
        } else if (is_intermediate(b)) {
          collect(b);
          state_ = State::CsiIntermediate;
        } else if (is_csi_final(b)) {
          csi_dispatch(b);
        }
      } else if (state_ == State::CsiParam) {
        if (is_digit(b)) {
          any_param_ = true;
          cur_.value = (cur_.value < 0 ? 0 : cur_.value) * 10 + (b - '0');
          if (cur_.value > kMaxParamValue) cur_.value = kMaxParamValue;
        } else if (b == ':') {
          cur_.sub.push_back(cur_.value);
          cur_.value = -1;
        } else if (b == ';') {
          params_.push_back(cur_);
          cur_ = {};
        } else if (b >= 0x3C && b <= 0x3F) {
          state_ = State::CsiIgnore;
        } else if (is_intermediate(b)) {
          collect(b);
          state_ = State::CsiIntermediate;
        } else if (is_csi_final(b)) {
          csi_dispatch(b);
        }
      } else if (state_ == State::CsiIntermediate) {
        if (is_intermediate(b)) {
          collect(b);
        } else if (b >= 0x30 && b <= 0x3F) {
          state_ = State::CsiIgnore;
        } else if (is_csi_final(b)) {
          csi_dispatch(b);
        }
      } else {  // CsiIgnore
        if (is_csi_final(b)) {
          clear_sequence();
          state_ = State::Ground;
        }
      }
      return;

    case State::DcsEntry:
    case State::DcsParam:
    case State::DcsIntermediate:
    case State::DcsIgnore:
      if (b == 0x1B) {
        clear_sequence();
        state_ = State::Escape;
        return;
      }
      if (b == 0x18 || b == 0x1A) {
        clear_sequence();
        state_ = State::Ground;
        return;
      }
      if (b < 0x20 || b == 0x7F) return;
      if (state_ == State::DcsEntry) {
        if (b == ':') {
          cur_.sub.push_back(cur_.value);
          cur_.value = -1;
          state_ = State::DcsParam;
        } else if (b == ';') {
          any_param_ = true;
          params_.push_back(cur_);
          cur_ = {};
          state_ = State::DcsParam;
        } else if (is_digit(b)) {
          any_param_ = true;
          cur_.value = (cur_.value < 0 ? 0 : cur_.value) * 10 + (b - '0');
          if (cur_.value > kMaxParamValue) cur_.value = kMaxParamValue;
          state_ = State::DcsParam;
        } else if (b >= 0x3C && b <= 0x3F) {
          private_marker_ = b;
          state_ = State::DcsParam;
        } else if (is_intermediate(b)) {
          collect(b);
          state_ = State::DcsIntermediate;
        } else if (is_csi_final(b)) {
          dcs_hook(b);
        }
      } else if (state_ == State::DcsParam) {
        if (is_digit(b)) {
          any_param_ = true;
          cur_.value = (cur_.value < 0 ? 0 : cur_.value) * 10 + (b - '0');
          if (cur_.value > kMaxParamValue) cur_.value = kMaxParamValue;
        } else if (b == ':') {
          cur_.sub.push_back(cur_.value);
          cur_.value = -1;
        } else if (b == ';') {
          params_.push_back(cur_);
          cur_ = {};
        } else if (b >= 0x3C && b <= 0x3F) {
          state_ = State::DcsIgnore;
        } else if (is_intermediate(b)) {
          collect(b);
          state_ = State::DcsIntermediate;
        } else if (is_csi_final(b)) {
          dcs_hook(b);
        }
      } else if (state_ == State::DcsIntermediate) {
        if (is_intermediate(b)) {
          collect(b);
        } else if (b >= 0x30 && b <= 0x3F) {
          state_ = State::DcsIgnore;
        } else if (is_csi_final(b)) {
          dcs_hook(b);
        }
      } else {  // DcsIgnore
        if (is_csi_final(b)) {
          clear_sequence();
          state_ = State::Ground;
        }
      }
      return;

    case State::DcsPassthrough:
      if (b == 0x1B) {
        dcs_unhook();
        clear_sequence();
        state_ = State::Escape;
        return;
      }
      if (b == 0x18 || b == 0x1A || b == 0x9C) {
        dcs_unhook();
        clear_sequence();
        state_ = State::Ground;
        return;
      }
      if (b == 0x7F) return;
      sink_.dcs_put(b);
      return;
  }
}

}  // namespace prism::vtcore
