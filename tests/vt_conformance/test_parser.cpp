// SPDX-License-Identifier: MIT
// Conformance corpus A: parser, UTF-8, chunking (T1.1).
#include <catch2/catch.hpp>

#include <random>
#include <string>

#include "prism/vtcore/parser.hpp"
#include "test_helpers.hpp"

using namespace prism::vtcore;
using testutil::check_chunk_invariance;
using testutil::feed;
using testutil::line;
using testutil::lines;

namespace {

struct SinkRecorder final : ParserSink {
  std::string printed;  // UTF-8 of all printed code points
  std::vector<std::uint8_t> executed;
  std::vector<std::string> escapes;
  struct Csi {
    std::uint8_t marker = 0;
    std::string intermediates;
    std::vector<CsiParam> params;
    std::uint8_t final = 0;
  };
  std::vector<Csi> csis;
  std::vector<std::string> oscs;
  std::vector<std::string> dcs_hooks;
  std::string dcs_data;
  int unhooks = 0;

  void print(char32_t cp) override { append_utf8(printed, cp); }
  void execute(std::uint8_t b) override { executed.push_back(b); }
  void esc_dispatch(std::uint8_t final, std::string_view inter) override {
    escapes.push_back(std::string(inter) + static_cast<char>(final));
  }
  void csi_dispatch(std::uint8_t marker, std::string_view inter,
                    const std::vector<CsiParam>& params, std::uint8_t final) override {
    csis.push_back({marker, std::string(inter), params, final});
  }
  void osc_dispatch(std::string_view data) override { oscs.emplace_back(data); }
  void dcs_hook(std::uint8_t marker, std::string_view inter, const std::vector<CsiParam>& params,
                std::uint8_t final) override {
    std::string s;
    s.push_back(static_cast<char>(marker));
    s += inter;
    s += '|';
    for (const auto& p : params) {
      s += std::to_string(p.value);
      s += ';';
    }
    s.push_back(static_cast<char>(final));
    dcs_hooks.push_back(s);
  }
  void dcs_put(std::uint8_t b) override { dcs_data.push_back(static_cast<char>(b)); }
  void dcs_unhook() override { ++unhooks; }
};

}  // namespace

TEST_CASE("Parser: printable ASCII and C0 controls", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(
      std::string_view("ab\x07"
                       "cd\x1b[31m"
                       "e"));
  REQUIRE(sink.printed == "abcde");
  REQUIRE(sink.executed == std::vector<std::uint8_t>{0x07});
  REQUIRE(sink.csis.size() == 1);
  REQUIRE(sink.csis[0].final == 'm');
  REQUIRE(sink.csis[0].params.size() == 1);
  REQUIRE(sink.csis[0].params[0].value == 31);
  REQUIRE(p.at_ground());
}

TEST_CASE("Parser: CSI parameters, subparameters, markers, intermediates", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(std::string_view("\x1b[4:3;38:2::1:2:3m"));
  REQUIRE(sink.csis.size() == 1);
  const auto& c1 = sink.csis[0];
  REQUIRE(c1.final == 'm');
  REQUIRE(c1.marker == 0);
  REQUIRE(c1.params.size() == 2);
  REQUIRE(c1.params[0].value == 3);
  REQUIRE(c1.params[0].sub == std::vector<std::int32_t>{4});
  REQUIRE(c1.params[1].value == 3);
  REQUIRE(c1.params[1].sub == std::vector<std::int32_t>{38, 2, -1, 1, 2});

  p.feed(std::string_view("\x1b[?25h"));
  REQUIRE(sink.csis.back().marker == '?');
  REQUIRE(sink.csis.back().params[0].value == 25);
  REQUIRE(sink.csis.back().final == 'h');

  p.feed(std::string_view("\x1b[>4;2m"));
  REQUIRE(sink.csis.back().marker == '>');
  REQUIRE(sink.csis.back().params.size() == 2);
  REQUIRE(sink.csis.back().params[0].value == 4);
  REQUIRE(sink.csis.back().params[1].value == 2);

  p.feed(std::string_view("\x1b[2 q"));  // DECSCUSR with intermediate
  REQUIRE(sink.csis.back().intermediates == " ");
  REQUIRE(sink.csis.back().final == 'q');

  p.feed(std::string_view("\x1b[!p"));  // DECSTR
  REQUIRE(sink.csis.back().intermediates == "!");
  REQUIRE(sink.csis.back().final == 'p');

  // Omitted params
  p.feed(std::string_view("\x1b[;5H"));
  REQUIRE(sink.csis.back().params.size() == 2);
  REQUIRE(sink.csis.back().params[0].value == -1);
  REQUIRE(sink.csis.back().params[1].value == 5);

  p.feed(std::string_view("\x1b[H"));
  REQUIRE(sink.csis.back().params.empty());
  p.feed(std::string_view("\x1b[5;H"));
  REQUIRE(sink.csis.back().params.size() == 2);
  REQUIRE(sink.csis.back().params[0].value == 5);
  REQUIRE(sink.csis.back().params[1].value == -1);
  REQUIRE(sink.csis.size() == 8);
}

TEST_CASE("Parser: invalid CSI characters enter ignore state", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(std::string_view("\x1b[1?2m"));
  REQUIRE(sink.csis.empty());
  REQUIRE(sink.printed.empty());
  p.feed(std::string_view("ok"));
  REQUIRE(sink.printed == "ok");
  REQUIRE(p.at_ground());
}

TEST_CASE("Parser: C0 executes inside CSI without breaking it", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(std::string_view("\x1b[3\r;4m"));
  REQUIRE(sink.executed == std::vector<std::uint8_t>{0x0D});
  REQUIRE(sink.csis.size() == 1);
  REQUIRE(sink.csis[0].params[0].value == 3);
  REQUIRE(sink.csis[0].params[1].value == 4);
}

TEST_CASE("Parser: CAN/SUB abort sequences and ESC restarts", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(
      std::string_view("\x1b[12\x18"
                       "3m"));
  REQUIRE(sink.csis.empty());
  REQUIRE(sink.printed == "3m");
  p.feed(
      std::string_view("\x1b"
                       "\x1b[31m"));
  REQUIRE(sink.csis.size() == 1);
  REQUIRE(sink.csis.back().params[0].value == 31);
  p.feed(
      std::string_view("\x1b[12\x1a"
                       "x"));
  REQUIRE(sink.printed == "3mx");
}

TEST_CASE("Parser: OSC terminated by BEL and ST, and UTF-8 preserved", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(std::string_view("\x1b]0;h\xc3\xa9llo\x07"));
  REQUIRE(sink.oscs.size() == 1);
  REQUIRE(sink.oscs[0] == "0;h\xc3\xa9llo");
  p.feed(std::string_view("\x1b]2;title\x1b\\"));
  REQUIRE(sink.oscs.size() == 2);
  REQUIRE(sink.oscs[1] == "2;title");
  // ESC inside OSC not followed by '\' cancels the OSC and starts an escape.
  p.feed(
      std::string_view("\x1b]2;partial\x1b"
                       "7"));
  REQUIRE(sink.oscs.size() == 2);
  REQUIRE(sink.escapes.back() == "7");
  // CAN cancels OSC without dispatching.
  p.feed(
      std::string_view("\x1b]2;drop\x18"
                       "!"));
  REQUIRE(sink.oscs.size() == 2);
  REQUIRE(sink.printed == "!");
  REQUIRE(p.at_ground());
}

TEST_CASE("Parser: DCS pass-through with ST", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(std::string_view("\x1bP>|Prism\x1b\\"));
  REQUIRE(sink.dcs_hooks.size() == 1);
  REQUIRE(sink.dcs_hooks[0] == ">||");
  REQUIRE(sink.dcs_data == "Prism");
  REQUIRE(sink.unhooks == 1);
  REQUIRE(p.at_ground());
}

TEST_CASE("Parser: SOS/PM/APC strings are swallowed", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(std::string_view("\x1b_ignored\x1b\\visible\x1b^ignored\x1b\\!"));
  REQUIRE(sink.printed == "visible!");
  REQUIRE(p.at_ground());
}

TEST_CASE("Parser: raw 8-bit C1 CSI and OSC", "[parser]") {
  SinkRecorder sink;
  Parser p(sink);
  p.feed(
      std::string_view("\x9b"
                       "31m"));
  REQUIRE(sink.csis.size() == 1);
  REQUIRE(sink.csis[0].params[0].value == 31);
  p.feed(
      std::string_view("\x9d"
                       "2;hi\x07"));
  REQUIRE(sink.oscs.size() == 1);
  REQUIRE(sink.oscs[0] == "2;hi");
}

TEST_CASE("Terminal: UTF-8 sequences incl. split across feeds", "[parser][utf8]") {
  Terminal t({.rows = 4, .cols = 20});
  // "é" (2), "€" (3), "😀" (4), "中" (3)
  const std::string s = "é€😀中";
  for (char c : s) t.feed(std::string_view(&c, 1));
  REQUIRE(line(t, 0) == "é€😀中");
  REQUIRE(t.cursor().col == 1 + 1 + 2 + 2);  // emoji and 中 are wide (2 cells)
}

TEST_CASE("Terminal: invalid UTF-8 becomes U+FFFD", "[parser][utf8]") {
  Terminal t({.rows = 2, .cols = 20});
  t.feed(
      std::string_view("a\xff"
                       "b\xc3"));  // invalid lead, truncated seq
  t.feed(std::string_view("d"));
  REQUIRE(line(t, 0) == "a\uFFFDb\uFFFDd");

  Terminal t2({.rows = 2, .cols = 20});
  t2.feed(std::string_view("\xc0\xaf"));  // overlong '/'
  REQUIRE(line(t2, 0) == "\uFFFD\uFFFD");
}

TEST_CASE("Terminal: UTF-8 replacement byte is reprocessed as control/escape", "[parser][utf8]") {
  Terminal t({.rows = 2, .cols = 20});
  // Truncated 2-byte sequence followed by ESC [ 2 J: ESC must still work.
  t.feed(std::string_view("x\xc3\x1b[2J"));
  REQUIRE(t.grid().text().find('x') == std::string::npos);
}

TEST_CASE("Parser: chunk invariance over an escape-heavy stream", "[parser][chunk]") {
  const std::string stream =
      "hello \x1b[1;31mred\x1b[0m\r\n"
      "\x1b]0;Title é😀\x07\x1b]2;second\x1b\\"
      "\x1b[?1049h\x1b[2J\x1b[Halt screen 中\x1b[?1049l"
      "\x1b[2;3H\x1b[4:3;38;5;196mX\x1b[0m\x1b[?25l"
      "line1\r\nline2\r\nline3\r\n\x1b[1;1H\x1b[4hZ\x1b[4l"
      "\x1bP>|payload\x1b\\"
      "\x1b(0lqk\x1b(B";
  const Terminal::Options opts{.rows = 5, .cols = 12, .scrollback_limit = 100};
  check_chunk_invariance(opts, stream, 1);
  check_chunk_invariance(opts, stream, 2);
  check_chunk_invariance(opts, stream, 3);
  check_chunk_invariance(opts, stream, 7);
  check_chunk_invariance(opts, stream, stream.size());
}

TEST_CASE("Parser: chunk invariance with random bytes (property test)",
          "[parser][chunk][property]") {
  std::mt19937 rng(12345);
  std::uniform_int_distribution<int> dist(0, 255);
  const Terminal::Options opts{.rows = 6, .cols = 10, .scrollback_limit = 50};
  for (int iter = 0; iter < 200; ++iter) {
    std::string s;
    const int len = static_cast<int>(rng() % 120);
    s.reserve(static_cast<std::size_t>(len));
    for (int i = 0; i < len; ++i) s.push_back(static_cast<char>(dist(rng)));
    // Feed whole vs one-byte chunks; compare grid and cursor only (random
    // bytes can include OSC without terminator, which is still chunk-safe).
    testutil::RecordingObserver o1;
    Terminal a(opts);
    a.set_observer(&o1);
    a.feed(s);
    testutil::RecordingObserver o2;
    Terminal b(opts);
    b.set_observer(&o2);
    for (char c : s) b.feed(std::string_view(&c, 1));
    REQUIRE(a.grid().text() == b.grid().text());
    REQUIRE(a.cursor() == b.cursor());
    REQUIRE(a.title() == b.title());
    REQUIRE(o1.replies == o2.replies);
    REQUIRE(o1.titles.size() == o2.titles.size());
  }
}

TEST_CASE("Terminal: feed(std::span<const std::byte>)", "[parser]") {
  Terminal t({.rows = 2, .cols = 10});
  const std::string s = "bytes";
  t.feed(std::span<const std::byte>(reinterpret_cast<const std::byte*>(s.data()), s.size()));
  REQUIRE(line(t, 0) == "bytes");
}
