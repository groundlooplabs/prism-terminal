// SPDX-License-Identifier: MIT
// Conformance corpus D: OSC handlers and observer events (T1.5).
#include <catch2/catch.hpp>

#include "test_helpers.hpp"

using namespace prism::vtcore;
using testutil::RecordingObserver;

TEST_CASE("OSC 0 and 2: window title", "[osc]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  t.feed("\x1b]0;hello world\x07");
  REQUIRE(t.title() == "hello world");
  REQUIRE(obs.titles.size() == 1);
  REQUIRE(obs.titles[0].text == "hello world");
  REQUIRE(obs.titles[0].osc == 0);

  t.feed("\x1b]2;caf\xc3\xa9 \xe4\xb8\xad\x1b\\");
  REQUIRE(t.title() == "café 中");
  REQUIRE(obs.titles.size() == 2);
  REQUIRE(obs.titles[1].osc == 2);
  REQUIRE(obs.titles[1].text == "café 中");

  // Empty title is valid.
  t.feed("\x1b]2;\x07");
  REQUIRE(t.title().empty());
  REQUIRE(obs.titles.size() == 3);
}

TEST_CASE("OSC 4: palette set and query", "[osc]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  const Rgb default1 = t.palette_color(1);
  REQUIRE(default1 == Rgb{0xcd, 0x00, 0x00});

  t.feed("\x1b]4;1;rgb:ff/00/00\x07");
  REQUIRE(t.palette_color(1) == Rgb{0xff, 0x00, 0x00});
  REQUIRE(obs.palette_changes.size() == 1);
  REQUIRE(obs.palette_changes[0].first == 1);
  REQUIRE(obs.palette_changes[0].second == Color::rgb(255, 0, 0));

  // Multiple pairs, hex spec forms.
  t.feed("\x1b]4;2;#00ff00;200;#123456;232;rgb:1/2/3\x1b\\");
  REQUIRE(t.palette_color(2) == Rgb{0x00, 0xff, 0x00});
  REQUIRE(t.palette_color(200) == Rgb{0x12, 0x34, 0x56});
  REQUIRE(t.palette_color(232) == Rgb{0x11, 0x22, 0x33});

  // Query replies with the current RGB.
  obs.clear();
  t.feed("\x1b]4;1;?\x07");
  REQUIRE(obs.last_reply() == "\x1b]4;1;rgb:ffff/0000/0000\x1b\\");
  t.feed("\x1b]4;232;?\x1b\\");
  REQUIRE(obs.last_reply() == "\x1b]4;232;rgb:1111/2222/3333\x1b\\");

  // Invalid index / spec ignored.
  obs.clear();
  t.feed("\x1b]4;999;rgb:ff/ff/ff;3;notacolor\x07");
  REQUIRE(obs.palette_changes.empty());

  // OSC 104 resets entries.
  t.feed("\x1b]104;1\x07");
  REQUIRE(t.palette_color(1) == default1);
  t.feed("\x1b]104\x07");
  REQUIRE(t.palette_color(2) == Rgb{0x00, 0xcd, 0x00});
}

TEST_CASE("OSC 10/11/12: default fg, bg, cursor colors", "[osc]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  const Rgb fg0 = t.default_color(10);
  const Rgb bg0 = t.default_color(11);
  const Rgb cur0 = t.default_color(12);

  t.feed("\x1b]10;rgb:12/34/56\x07");
  REQUIRE(t.default_color(10) == Rgb{0x12, 0x34, 0x56});
  t.feed("\x1b]11;#abcdef\x07");
  REQUIRE(t.default_color(11) == Rgb{0xab, 0xcd, 0xef});
  t.feed("\x1b]12;rgb:f/0/a\x1b\\");
  REQUIRE(t.default_color(12) == Rgb{0xff, 0x00, 0xaa});
  REQUIRE(obs.default_color_changes.size() == 3);
  REQUIRE(obs.default_color_changes[0].first == 10);
  REQUIRE(obs.default_color_changes[1].first == 11);
  REQUIRE(obs.default_color_changes[2].first == 12);

  obs.clear();
  t.feed("\x1b]10;?\x07");
  REQUIRE(obs.last_reply() == "\x1b]10;rgb:1212/3434/5656\x1b\\");
  t.feed("\x1b]11;?\x07");
  REQUIRE(obs.last_reply() == "\x1b]11;rgb:abab/cdcd/efef\x1b\\");
  t.feed("\x1b]12;?\x07");
  REQUIRE(obs.last_reply() == "\x1b]12;rgb:ffff/0000/aaaa\x1b\\");

  t.feed("\x1b]110\x07\x1b]111\x07\x1b]112\x07");
  REQUIRE(t.default_color(10) == fg0);
  REQUIRE(t.default_color(11) == bg0);
  REQUIRE(t.default_color(12) == cur0);
}

TEST_CASE("OSC 7: working directory", "[osc]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  // A path reported by another host (e.g. over ssh) is ignored.
  t.feed("\x1b]7;file://some-remote-host.invalid/home/user/My%20Docs\x07");
  REQUIRE(obs.cwds.empty());

  t.feed("\x1b]7;file:///tmp/My%20Docs\x07");
  REQUIRE(obs.cwds.size() == 1);
  REQUIRE(obs.cwds[0] == "/tmp/My Docs");

  t.feed("\x1b]7;file:///tmp/a%2Fb\x1b\\");
  REQUIRE(obs.cwds.back() == "/tmp/a/b");

  // Control characters in the path are rejected.
  t.feed("\x1b]7;file:///tmp/%1b%5b2J\x07");
  REQUIRE(obs.cwds.back() == "/tmp/a/b");

  t.feed("\x1b]7;file://localhost/var/log\x07");
  REQUIRE(obs.cwds.back() == "/var/log");
}

TEST_CASE("OSC 0/2: titles are stripped of control characters", "[osc][security]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  t.feed(
      "\x1b]2;ev\x01il\x7f\xc2\x9b"
      "title\x07");
  REQUIRE(t.title() == "eviltitle");
}

TEST_CASE("OSC 8: hyperlinks", "[osc]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  t.feed("before \x1b]8;id=abc;https://example.com/x\x1b\\link");
  REQUIRE(t.hyperlink_uri() == "https://example.com/x");
  REQUIRE(t.hyperlink_id() == "id=abc");
  REQUIRE(obs.hyperlinks.size() == 1);
  REQUIRE(obs.hyperlinks[0].first == "https://example.com/x");
  REQUIRE(obs.hyperlinks[0].second == "id=abc");

  t.feed(
      "\x1b]8;;\x1b\\"
      " after");
  REQUIRE(t.hyperlink_uri().empty());
  REQUIRE(t.hyperlink_id().empty());
  REQUIRE(obs.hyperlinks.size() == 2);
  REQUIRE(obs.hyperlinks[1].first.empty());

  // Cells keep their link after the sequence is closed.
  const auto& cells = t.grid().row(0).cells;
  REQUIRE(cells[0].link == 0);
  REQUIRE(t.link_uri(cells[7].link) == "https://example.com/x");
  REQUIRE(cells[10].link == cells[7].link);
  REQUIRE(cells[12].link == 0);
}

TEST_CASE("OSC 8: unreferenced links are recycled, visible ones survive", "[osc]") {
  Terminal t;
  t.feed("\x1b]8;;https://keep.example/\x1b\\K\x1b]8;;\x1b\\");
  for (int i = 0; i < 70000; ++i) {
    t.feed("\x1b[2;1H\x1b]8;;https://example.com/" + std::to_string(i) + "\x1b\\x");
  }
  REQUIRE(t.link_uri(t.grid().row(0).cells[0].link) == "https://keep.example/");
  REQUIRE(t.link_uri(t.grid().row(1).cells[0].link) == "https://example.com/69999");
}

TEST_CASE("OSC 52: clipboard set and query", "[osc][clipboard]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);

  t.feed("\x1b]52;c;aGVsbG8gd29ybGQ=\x07");  // "hello world"
  REQUIRE(obs.clipboards.size() == 1);
  REQUIRE(obs.clipboards[0].first == "c");
  REQUIRE(obs.clipboards[0].second == "hello world");

  // Empty selection defaults to "c".
  t.feed("\x1b]52;;YWJj\x1b\\");  // "abc"
  REQUIRE(obs.clipboards.back().first == "c");
  REQUIRE(obs.clipboards.back().second == "abc");

  t.feed("\x1b]52;p;cHJpbWFyeQ==\x07");  // "primary"
  REQUIRE(obs.clipboards.back().first == "p");
  REQUIRE(obs.clipboards.back().second == "primary");

  // Binary payload round-trips through base64.
  t.feed("\x1b]52;c;AP8A\x07");  // bytes 0x00 0xff 0x00
  REQUIRE(obs.clipboards.back().second == std::string("\x00\xff\x00", 3));

  // Query.
  t.feed("\x1b]52;c;?\x07");
  REQUIRE(obs.clipboard_queries == std::vector<std::string>{"c"});
  REQUIRE(obs.clipboards.size() == 4);

  // Invalid base64 is ignored.
  t.feed("\x1b]52;c;!!!notbase64\x07");
  REQUIRE(obs.clipboards.size() == 4);
}

TEST_CASE("OSC 133: prompt marks", "[osc][shellint]") {
  RecordingObserver obs;
  Terminal t;
  t.set_observer(&obs);
  t.feed("\x1b]133;A\x07");
  t.feed("\x1b]133;B\x1b\\");
  t.feed("\x1b]133;C\x07");
  t.feed("\x1b]133;D;3\x07");
  t.feed("\x1b]133;D\x07");
  t.feed("\x1b]133;A;aid=42\x07");
  t.feed("\x1b]133;D;0\x1b\\");

  REQUIRE(obs.marks.size() == 7);
  REQUIRE(obs.marks[0].kind == PromptMark::Kind::PromptStart);
  REQUIRE(obs.marks[0].exit_code == -1);
  REQUIRE(obs.marks[1].kind == PromptMark::Kind::InputStart);
  REQUIRE(obs.marks[2].kind == PromptMark::Kind::OutputStart);
  REQUIRE(obs.marks[3].kind == PromptMark::Kind::CommandEnd);
  REQUIRE(obs.marks[3].exit_code == 3);
  REQUIRE(obs.marks[4].kind == PromptMark::Kind::CommandEnd);
  REQUIRE(obs.marks[4].exit_code == -1);
  REQUIRE(obs.marks[5].kind == PromptMark::Kind::PromptStart);
  REQUIRE(obs.marks[6].exit_code == 0);

  // Marks survive surrounding text and do not print.
  t.feed("ok");
  REQUIRE(t.grid().row_text(0) == "ok");
}

TEST_CASE("OSC: unknown codes and bell are harmless", "[osc]") {
  RecordingObserver obs;
  Terminal t({.rows = 2, .cols = 10});
  t.set_observer(&obs);
  t.feed("\x1b]999;whatever\x07");
  t.feed("text\x07");
  REQUIRE(t.grid().row_text(0) == "text");
  REQUIRE(obs.bells == 1);
  REQUIRE(obs.titles.empty());
  REQUIRE(obs.replies.empty());
}
