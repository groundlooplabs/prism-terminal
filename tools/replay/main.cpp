// SPDX-License-Identifier: MIT
// Differential replay harness (T1.7 skeleton).
//
// Replays a recorded pty byte log through prism::vtcore::Terminal and prints a
// deterministic snapshot (grid text, cursor, modes, scrollback size). The same
// snapshot can be produced by a reference terminal (libvterm/alacritty_terminal)
// and diffed in CI; `--json` emits machine-readable output for that purpose.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "prism/vtcore/terminal.hpp"

namespace {

using namespace prism::vtcore;

std::string json_escape(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  return out;
}

void usage(const char* argv0) {
  std::fprintf(stderr,
               "usage: %s [--rows N] [--cols M] [--scrollback K] [--chunk C] [--json] FILE\n"
               "Replays a raw pty capture through Prism's vtcore and prints a snapshot.\n",
               argv0);
}

}  // namespace

int main(int argc, char** argv) {
  int rows = 24;
  int cols = 80;
  int scrollback = 10000;
  std::size_t chunk = 65536;
  bool json = false;
  const char* path = nullptr;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto next_int = [&](int& target) -> bool {
      if (i + 1 >= argc) return false;
      target = std::atoi(argv[++i]);
      return true;
    };
    if (arg == "--help" || arg == "-h") {
      usage(argv[0]);
      return 0;
    } else if (arg == "--rows") {
      if (!next_int(rows)) { usage(argv[0]); return 2; }
    } else if (arg == "--cols") {
      if (!next_int(cols)) { usage(argv[0]); return 2; }
    } else if (arg == "--scrollback") {
      if (!next_int(scrollback)) { usage(argv[0]); return 2; }
    } else if (arg == "--chunk") {
      int c = 0;
      if (!next_int(c) || c <= 0) { usage(argv[0]); return 2; }
      chunk = static_cast<std::size_t>(c);
    } else if (arg == "--json") {
      json = true;
    } else if (path == nullptr) {
      path = argv[i];
    } else {
      usage(argv[0]);
      return 2;
    }
  }
  if (path == nullptr) {
    usage(argv[0]);
    return 2;
  }

  std::ifstream in(path, std::ios::binary);
  if (!in) {
    std::perror(path);
    return 1;
  }
  const std::vector<char> data((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());

  Terminal term(Terminal::Options{rows, cols, static_cast<std::size_t>(scrollback < 0 ? 0 : scrollback)});
  for (std::size_t pos = 0; pos < data.size(); pos += chunk) {
    const std::size_t n = std::min(chunk, data.size() - pos);
    term.feed(std::string_view(data.data() + pos, n));
  }

  const std::string text = term.grid().text();
  if (json) {
    std::cout << "{\n";
    std::cout << "  \"rows\": " << term.rows() << ",\n";
    std::cout << "  \"cols\": " << term.cols() << ",\n";
    std::cout << "  \"cursor\": {\"row\": " << term.cursor().row << ", \"col\": "
              << term.cursor().col << ", \"pending_wrap\": "
              << (term.cursor().pending_wrap ? "true" : "false") << "},\n";
    std::cout << "  \"alt_screen\": " << (term.modes().alt_screen ? "true" : "false") << ",\n";
    std::cout << "  \"scrollback_lines\": " << term.scrollback().size() << ",\n";
    std::cout << "  \"title\": \"" << json_escape(term.title()) << "\",\n";
    std::cout << "  \"text\": \"" << json_escape(text) << "\"\n";
    std::cout << "}\n";
  } else {
    std::cout << "size=" << term.rows() << "x" << term.cols() << " cursor="
              << term.cursor().row << "," << term.cursor().col
              << " alt=" << (term.modes().alt_screen ? 1 : 0)
              << " scrollback=" << term.scrollback().size() << " title=\"" << term.title()
              << "\"\n";
    std::cout << text << "\n";
  }
  return 0;
}
