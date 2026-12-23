// SPDX-License-Identifier: MIT
#include "prism/vtcore/terminal.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "prism/vtcore/parser.hpp"
#include "util.hpp"

namespace prism::vtcore {

namespace {

constexpr int clamp_int(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
constexpr std::uint8_t clamp8(int v) {
  return static_cast<std::uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

std::array<Rgb, 256> make_default_palette() {
  std::array<Rgb, 256> p{};
  const Rgb ansi[16] = {
      {0x00, 0x00, 0x00}, {0xcd, 0x00, 0x00}, {0x00, 0xcd, 0x00}, {0xcd, 0xcd, 0x00},
      {0x00, 0x00, 0xee}, {0xcd, 0x00, 0xcd}, {0x00, 0xcd, 0xcd}, {0xe5, 0xe5, 0xe5},
      {0x7f, 0x7f, 0x7f}, {0xff, 0x00, 0x00}, {0x00, 0xff, 0x00}, {0xff, 0xff, 0x00},
      {0x5c, 0x5c, 0xff}, {0xff, 0x00, 0xff}, {0x00, 0xff, 0xff}, {0xff, 0xff, 0xff},
  };
  for (int i = 0; i < 16; ++i) p[static_cast<std::size_t>(i)] = ansi[i];
  const std::uint8_t levels[6] = {0, 95, 135, 175, 215, 255};
  for (int r = 0; r < 6; ++r) {
    for (int g = 0; g < 6; ++g) {
      for (int b = 0; b < 6; ++b) {
        const auto idx = 16 + r * 36 + g * 6 + b;
        p[static_cast<std::size_t>(idx)] = Rgb{levels[r], levels[g], levels[b]};
      }
    }
  }
  for (int i = 0; i < 24; ++i) {
    const auto v = static_cast<std::uint8_t>(8 + i * 10);
    p[static_cast<std::size_t>(232 + i)] = Rgb{v, v, v};
  }
  return p;
}

/// Longer OSC 8 URIs are ignored (same limit as VTE and iTerm2).
constexpr std::size_t kMaxLinkUri = 2083;
constexpr std::size_t kMaxLinks = 0xffff;
constexpr std::size_t kLinkGcInterval = 1024;

constexpr Rgb kDefaultFg{0xe5, 0xe5, 0xe5};
constexpr Rgb kDefaultBg{0x00, 0x00, 0x00};
constexpr Rgb kDefaultCursor{0xff, 0xff, 0xff};

Cell make_blank(char32_t cp = ' ', std::uint8_t width = 1) {
  Cell c;
  c.codepoint = cp;
  c.width = width;
  return c;
}

Cell make_erase_blank(const Attributes& a) {
  Cell c;
  c.codepoint = ' ';
  c.width = 1;
  c.attrs = a;
  return c;
}

bool is_default_blank(const Cell& c) {
  return c.codepoint == ' ' && c.width == 1 && c.combining == 0 && c.attrs == Attributes{};
}

/// Repair wide-character pairs after arbitrary cell edits.
void sanitize_row(Row& row, const Attributes& fill) {
  const int n = static_cast<int>(row.cells.size());
  for (int c = 0; c < n; ++c) {
    Cell& cell = row.cells[static_cast<std::size_t>(c)];
    if (cell.width == 0) {
      // Orphan continuation (the lead was overwritten or is before a gap).
      cell = make_erase_blank(fill);
    } else if (cell.width == 2) {
      if (c + 1 < n && row.cells[static_cast<std::size_t>(c + 1)].is_continuation()) {
        ++c;
      } else {
        cell = make_erase_blank(fill);
      }
    } else if (cell.width != 1) {
      cell.width = 1;
    }
  }
}

int parse_uint(std::string_view s, int fallback = -1) {
  if (s.empty()) return fallback;
  int v = 0;
  for (char ch : s) {
    if (ch < '0' || ch > '9') return fallback;
    v = v * 10 + (ch - '0');
    if (v > 100000000) v = 100000000;
  }
  return v;
}

const char* dec_graphics(char32_t cp) {
  // DEC Special Graphics (ESC ( 0), mapping 0x60..0x7E.
  switch (cp) {
    case 0x60: return "\u25C6";
    case 0x61: return "\u2592";
    case 0x62: return "\u2409";
    case 0x63: return "\u240C";
    case 0x64: return "\u240D";
    case 0x65: return "\u240A";
    case 0x66: return "\u00B0";
    case 0x67: return "\u00B1";
    case 0x68: return "\u2424";
    case 0x69: return "\u240B";
    case 0x6A: return "\u2518";
    case 0x6B: return "\u2510";
    case 0x6C: return "\u250C";
    case 0x6D: return "\u2514";
    case 0x6E: return "\u253C";
    case 0x6F: return "\u23BA";
    case 0x70: return "\u23BB";
    case 0x71: return "\u2500";
    case 0x72: return "\u23BC";
    case 0x73: return "\u23BD";
    case 0x74: return "\u251C";
    case 0x75: return "\u2524";
    case 0x76: return "\u2534";
    case 0x77: return "\u252C";
    case 0x78: return "\u2502";
    case 0x79: return "\u2264";
    case 0x7A: return "\u2265";
    case 0x7B: return "\u03C0";
    case 0x7C: return "\u2260";
    case 0x7D: return "\u00A3";
    case 0x7E: return "\u00B7";
    default: return nullptr;
  }
}

std::vector<std::string_view> split_semicolons(std::string_view s) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  for (;;) {
    const auto pos = s.find(';', start);
    if (pos == std::string_view::npos) {
      out.push_back(s.substr(start));
      break;
    }
    out.push_back(s.substr(start, pos - start));
    start = pos + 1;
  }
  return out;
}

}  // namespace

// ===========================================================================
// Implementation
// ===========================================================================

struct Terminal::Impl final : ParserSink {
  struct Screen {
    std::vector<Row> lines;
    int rows = 0;
    int cols = 0;
  };

  struct SavedCursor {
    int row = 0;
    int col = 0;
    bool pending_wrap = false;
    Attributes attrs;
    bool origin_mode = false;
    bool auto_wrap = true;
    char g0 = 'B';
    char g1 = 'B';
    bool use_g1 = false;
  };

  explicit Impl(Options o)
      : opts(o),
        rows(o.rows < 1 ? 1 : o.rows),
        cols(o.cols < 1 ? 1 : o.cols),
        parser(*this),
        tabs(static_cast<std::size_t>(cols), false),
        scrollback(o.scrollback_limit),
        palette(make_default_palette()),
        default_fg(kDefaultFg),
        default_bg(kDefaultBg),
        default_cursor(kDefaultCursor) {
    scroll_bottom = rows - 1;
    init_screen(primary, rows, cols);
    init_screen(alt, rows, cols);
    for (int c = 0; c < cols; ++c) tabs[static_cast<std::size_t>(c)] = (c % 8 == 0);
  }

  Options opts;
  int rows;
  int cols;
  Parser parser;
  Observer* observer = nullptr;

  Screen primary;
  Screen alt;
  Grid primary_grid_view{&primary.lines};
  Grid alt_grid_view{&alt.lines};
  Cursor primary_cursor;
  Cursor alt_cursor;
  SavedCursor saved_primary;
  SavedCursor saved_alt;

  Attributes attr;
  Modes modes;
  int scroll_top = 0;
  int scroll_bottom = 0;
  std::vector<bool> tabs;
  Scrollback scrollback;
  std::array<Rgb, 256> palette;
  Rgb default_fg;
  Rgb default_bg;
  Rgb default_cursor;
  std::string title;
  std::string hyperlink_uri;
  std::string hyperlink_id;
  /// OSC 8 URIs referenced by cells. Index = Cell::link; slot 0 is "no link".
  std::vector<std::string> links{std::string{}};
  std::vector<std::uint16_t> free_links;
  std::unordered_map<std::string, std::uint16_t> link_ids;
  std::uint16_t current_link = 0;
  std::size_t links_until_gc = kLinkGcInterval;
  char32_t last_printed = 0;
  char g0 = 'B';
  char g1 = 'B';
  bool use_g1 = false;
  CursorShape cursor_shape = CursorShape::Block;
  bool cursor_blink = true;
  bool cursor_dirty_flag = true;
  bool dirty_flag = true;

  // ------------------------------------------------------------- utilities

  static void init_screen(Screen& s, int r, int c) {
    s.rows = r;
    s.cols = c;
    s.lines.clear();
    s.lines.reserve(static_cast<std::size_t>(r));
    for (int i = 0; i < r; ++i) s.lines.push_back(Row::blank(c));
  }

  Grid& active_grid_view() { return modes.alt_screen ? alt_grid_view : primary_grid_view; }
  const Grid& active_grid_view() const {
    return modes.alt_screen ? alt_grid_view : primary_grid_view;
  }
  Screen& active() { return modes.alt_screen ? alt : primary; }
  const Screen& active() const { return modes.alt_screen ? alt : primary; }
  Cursor& cur() { return modes.alt_screen ? alt_cursor : primary_cursor; }
  const Cursor& cur() const { return modes.alt_screen ? alt_cursor : primary_cursor; }
  SavedCursor& saved() { return modes.alt_screen ? saved_alt : saved_primary; }

  Attributes erase_attr() const {
    Attributes a;
    a.bg = attr.bg;
    return a;
  }

  void touch() {
    cursor_dirty_flag = true;
    dirty_flag = true;
  }

  void mark_row(int r) {
    Screen& s = active();
    if (r >= 0 && r < s.rows) s.lines[static_cast<std::size_t>(r)].dirty = true;
    dirty_flag = true;
  }

  void mark_all_rows(Screen& s) {
    for (auto& row : s.lines) row.dirty = true;
    dirty_flag = true;
  }

  void reply(std::string_view s) {
    if (observer != nullptr) observer->on_write_back(s);
  }

  void clear_screen(Screen& s) {
    for (auto& row : s.lines) row = Row::blank(s.cols);
    dirty_flag = true;
  }

  // ------------------------------------------------------------- hyperlinks

  std::uint16_t intern_link(const std::string& uri) {
    if (uri.empty() || uri.size() > kMaxLinkUri) return 0;
    if (const auto it = link_ids.find(uri); it != link_ids.end()) return it->second;
    if (--links_until_gc == 0) collect_links();
    std::uint16_t id = 0;
    if (!free_links.empty()) {
      id = free_links.back();
      free_links.pop_back();
      links[id] = uri;
    } else if (links.size() <= kMaxLinks) {
      id = static_cast<std::uint16_t>(links.size());
      links.push_back(uri);
    } else {
      return 0;
    }
    link_ids.emplace(uri, id);
    return id;
  }

  /// Drop URIs no longer referenced by any cell. The next pass is scheduled in
  /// proportion to the surviving links so the scan cost stays amortized.
  void collect_links() {
    std::vector<bool> used(links.size(), false);
    const auto mark = [&used](const Row& row) {
      for (const Cell& cell : row.cells) used[cell.link] = true;
    };
    for (const Row& row : primary.lines) mark(row);
    for (const Row& row : alt.lines) mark(row);
    for (std::size_t i = 0; i < scrollback.size(); ++i) mark(scrollback.at(i));
    for (std::size_t i = 1; i < links.size(); ++i) {
      if (used[i] || links[i].empty()) continue;
      link_ids.erase(links[i]);
      links[i] = std::string{};
      free_links.push_back(static_cast<std::uint16_t>(i));
    }
    links_until_gc = std::max(kLinkGcInterval, link_ids.size());
  }

  // -------------------------------------------------------------- scrolling

  void scroll_up(int n, bool allow_scrollback) {
    Screen& s = active();
    const int top = scroll_top;
    const int bottom = scroll_bottom;
    if (top < 0 || bottom >= s.rows || top > bottom) return;
    const int region = bottom - top + 1;
    n = clamp_int(n, 0, region);
    if (n == 0) return;

    const bool full = (top == 0 && bottom == s.rows - 1);
    if (full && !modes.alt_screen && allow_scrollback) {
      for (int i = 0; i < n; ++i) {
        scrollback.push(std::move(s.lines[static_cast<std::size_t>(top + i)]));
      }
    }
    for (int r = top; r <= bottom - n; ++r) {
      s.lines[static_cast<std::size_t>(r)] = std::move(s.lines[static_cast<std::size_t>(r + n)]);
      s.lines[static_cast<std::size_t>(r)].dirty = true;
    }
    for (int r = bottom - n + 1; r <= bottom; ++r) {
      s.lines[static_cast<std::size_t>(r)] = Row::blank(s.cols);
    }
    dirty_flag = true;
  }

  void scroll_down(int n) {
    Screen& s = active();
    const int top = scroll_top;
    const int bottom = scroll_bottom;
    if (top < 0 || bottom >= s.rows || top > bottom) return;
    const int region = bottom - top + 1;
    n = clamp_int(n, 0, region);
    if (n == 0) return;
    for (int r = bottom; r >= top + n; --r) {
      s.lines[static_cast<std::size_t>(r)] = std::move(s.lines[static_cast<std::size_t>(r - n)]);
      s.lines[static_cast<std::size_t>(r)].dirty = true;
    }
    for (int r = top; r < top + n; ++r) {
      s.lines[static_cast<std::size_t>(r)] = Row::blank(s.cols);
    }
    dirty_flag = true;
  }

  // Returns true when at the bottom margin, signalling a scroll.
  void index_down() {
    Cursor& c = cur();
    if (c.row == scroll_bottom) {
      scroll_up(1, true);
    } else if (c.row < rows - 1) {
      ++c.row;
    }
    touch();
  }

  void reverse_index() {
    Cursor& c = cur();
    if (c.row == scroll_top) {
      scroll_down(1);
    } else if (c.row > 0) {
      --c.row;
    }
    touch();
  }

  // ------------------------------------------------------------------ print

  void print(char32_t cp) override {
    const char charset = use_g1 ? g1 : g0;
    if (charset == '0') {
      if (const char* mapped = dec_graphics(cp); mapped != nullptr) {
        // `mapped` is a 3-byte UTF-8 literal (all entries are U+00B0..U+25C6).
        const auto b0 = static_cast<unsigned char>(mapped[0]);
        const auto b1 = static_cast<unsigned char>(mapped[1]);
        const auto b2 = static_cast<unsigned char>(mapped[2]);
        cp = static_cast<char32_t>(((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu));
      }
    }

    int width = detail::codepoint_width(cp);
    if (width < 0) return;
    if (width == 0) {
      attach_combining(cp);
      return;
    }
    if (width == 2 && cols == 1) width = 1;

    Cursor& c = cur();
    Screen& s = active();

    if (c.pending_wrap) {
      if (modes.auto_wrap) {
        s.lines[static_cast<std::size_t>(c.row)].wrapped = true;
        c.col = 0;
        c.pending_wrap = false;
        mark_row(c.row);
        index_down();
      } else {
        c.pending_wrap = false;
      }
    }

    if (width == 2 && c.col == cols - 1) {
      if (modes.auto_wrap) {
        Row& row = s.lines[static_cast<std::size_t>(c.row)];
        row.cells[static_cast<std::size_t>(c.col)] = make_erase_blank(erase_attr());
        row.wrapped = true;
        row.dirty = true;
        c.col = 0;
        c.pending_wrap = false;
        index_down();
      } else {
        c.col = cols - 1;
      }
    }

    Row& row = s.lines[static_cast<std::size_t>(c.row)];
    if (modes.insert_mode) {
      // Shift right by `width`, dropping cells off the right edge.
      for (int col = cols - 1; col >= c.col + width; --col) {
        row.cells[static_cast<std::size_t>(col)] =
            std::move(row.cells[static_cast<std::size_t>(col - width)]);
      }
      for (int col = c.col; col < std::min(cols, c.col + width); ++col) {
        row.cells[static_cast<std::size_t>(col)] = make_erase_blank(erase_attr());
      }
      sanitize_row(row, erase_attr());
    }

    // If we are overwriting half of an existing wide character, clear the
    // orphaned other half first.
    for (int i = 0; i < width; ++i) {
      const int col = c.col + i;
      if (col >= cols) break;
      Cell& cell = row.cells[static_cast<std::size_t>(col)];
      if (cell.is_wide() && col + 1 < cols &&
          row.cells[static_cast<std::size_t>(col + 1)].is_continuation()) {
        row.cells[static_cast<std::size_t>(col + 1)] = make_erase_blank(erase_attr());
      }
      if (cell.is_continuation() && col > 0 &&
          row.cells[static_cast<std::size_t>(col - 1)].is_wide()) {
        row.cells[static_cast<std::size_t>(col - 1)] = make_erase_blank(erase_attr());
      }
    }

    Cell lead = make_blank(cp, static_cast<std::uint8_t>(width));
    lead.attrs = attr;
    lead.link = current_link;
    row.cells[static_cast<std::size_t>(c.col)] = lead;
    if (width == 2) {
      Cell cont = make_blank(' ', 0);
      cont.attrs = attr;
      cont.link = current_link;
      row.cells[static_cast<std::size_t>(c.col + 1)] = cont;
    }
    row.dirty = true;
    last_printed = cp;

    const int next = c.col + width;
    if (next >= cols) {
      c.col = cols - 1;
      c.pending_wrap = true;
    } else {
      c.col = next;
    }
    touch();
  }

  void attach_combining(char32_t cp) {
    Cursor& c = cur();
    Screen& s = active();
    Row& row = s.lines[static_cast<std::size_t>(c.row)];
    int col = c.pending_wrap ? cols - 1 : c.col - 1;
    if (col < 0) return;
    if (row.cells[static_cast<std::size_t>(col)].is_continuation() && col > 0) --col;
    Cell& cell = row.cells[static_cast<std::size_t>(col)];
    if (cell.codepoint == ' ' && cell.width == 1) return;
    if (cell.combining == 0) cell.combining = cp;
    row.dirty = true;
    touch();
  }

  // -------------------------------------------------------------- erasing

  void erase_cells(Row& row, int from, int to) {
    from = clamp_int(from, 0, cols);
    to = clamp_int(to, 0, cols);
    if (from >= to) return;
    const Attributes fill = erase_attr();
    for (int col = from; col < to; ++col) {
      row.cells[static_cast<std::size_t>(col)] = make_erase_blank(fill);
    }
    sanitize_row(row, fill);
    row.dirty = true;
    dirty_flag = true;
  }

  void erase_in_line(int mode) {
    Cursor& c = cur();
    Row& row = active().lines[static_cast<std::size_t>(c.row)];
    int from = 0;
    int to = cols;
    if (mode == 0) {
      from = c.col;
    } else if (mode == 1) {
      to = c.col + 1;
    } else if (mode == 2) {
      from = 0;
      to = cols;
    } else {
      return;
    }
    erase_cells(row, from, to);
  }

  void erase_in_display(int mode) {
    Screen& s = active();
    Cursor& c = cur();
    if (mode == 0) {
      erase_cells(s.lines[static_cast<std::size_t>(c.row)], c.col, cols);
      for (int r = c.row + 1; r < s.rows; ++r) {
        s.lines[static_cast<std::size_t>(r)] = Row::blank(s.cols);
      }
    } else if (mode == 1) {
      for (int r = 0; r < c.row; ++r) {
        s.lines[static_cast<std::size_t>(r)] = Row::blank(s.cols);
      }
      erase_cells(s.lines[static_cast<std::size_t>(c.row)], 0, c.col + 1);
    } else if (mode == 2) {
      clear_screen(s);
    } else if (mode == 3) {
      scrollback.clear();
      clear_screen(s);
    } else {
      return;
    }
    dirty_flag = true;
  }

  void insert_chars(int n) {
    if (n <= 0) return;
    n = std::min(n, cols);
    Cursor& c = cur();
    Row& row = active().lines[static_cast<std::size_t>(c.row)];
    for (int col = cols - 1; col >= c.col + n; --col) {
      row.cells[static_cast<std::size_t>(col)] =
          std::move(row.cells[static_cast<std::size_t>(col - n)]);
    }
    const Attributes fill = erase_attr();
    for (int col = c.col; col < std::min(cols, c.col + n); ++col) {
      row.cells[static_cast<std::size_t>(col)] = make_erase_blank(fill);
    }
    sanitize_row(row, fill);
    row.dirty = true;
    c.pending_wrap = false;
    touch();
  }

  void delete_chars(int n) {
    if (n <= 0) return;
    n = std::min(n, cols);
    Cursor& c = cur();
    Row& row = active().lines[static_cast<std::size_t>(c.row)];
    for (int col = c.col; col < cols - n; ++col) {
      row.cells[static_cast<std::size_t>(col)] =
          std::move(row.cells[static_cast<std::size_t>(col + n)]);
    }
    const Attributes fill = erase_attr();
    for (int col = std::max(c.col, cols - n); col < cols; ++col) {
      row.cells[static_cast<std::size_t>(col)] = make_erase_blank(fill);
    }
    sanitize_row(row, fill);
    row.dirty = true;
    c.pending_wrap = false;
    touch();
  }

  void erase_chars(int n) {
    if (n <= 0) return;
    Cursor& c = cur();
    Row& row = active().lines[static_cast<std::size_t>(c.row)];
    erase_cells(row, c.col, c.col + n);
    c.pending_wrap = false;
    touch();
  }

  void insert_lines(int n) {
    if (n <= 0) return;
    Cursor& c = cur();
    if (c.row < scroll_top || c.row > scroll_bottom) return;
    Screen& s = active();
    n = std::min(n, scroll_bottom - c.row + 1);
    for (int r = scroll_bottom; r >= c.row + n; --r) {
      s.lines[static_cast<std::size_t>(r)] = std::move(s.lines[static_cast<std::size_t>(r - n)]);
      s.lines[static_cast<std::size_t>(r)].dirty = true;
    }
    for (int r = c.row; r < c.row + n; ++r) {
      s.lines[static_cast<std::size_t>(r)] = Row::blank(s.cols);
    }
    c.pending_wrap = false;
    dirty_flag = true;
    touch();
  }

  void delete_lines(int n) {
    if (n <= 0) return;
    Cursor& c = cur();
    if (c.row < scroll_top || c.row > scroll_bottom) return;
    Screen& s = active();
    n = std::min(n, scroll_bottom - c.row + 1);
    for (int r = c.row; r <= scroll_bottom - n; ++r) {
      s.lines[static_cast<std::size_t>(r)] = std::move(s.lines[static_cast<std::size_t>(r + n)]);
      s.lines[static_cast<std::size_t>(r)].dirty = true;
    }
    for (int r = scroll_bottom - n + 1; r <= scroll_bottom; ++r) {
      s.lines[static_cast<std::size_t>(r)] = Row::blank(s.cols);
    }
    c.pending_wrap = false;
    dirty_flag = true;
    touch();
  }

  // ---------------------------------------------------------------- cursor

  void set_cursor_pos(int row, int col) {
    Cursor& c = cur();
    c.row = clamp_int(row, 0, rows - 1);
    c.col = clamp_int(col, 0, cols - 1);
    c.pending_wrap = false;
    touch();
  }

  void cursor_home() {
    const int row = modes.origin_mode ? scroll_top : 0;
    set_cursor_pos(row, 0);
  }

  void save_cursor() {
    SavedCursor& sv = saved();
    const Cursor& c = cur();
    sv.row = c.row;
    sv.col = c.col;
    sv.pending_wrap = c.pending_wrap;
    sv.attrs = attr;
    sv.origin_mode = modes.origin_mode;
    sv.auto_wrap = modes.auto_wrap;
    sv.g0 = g0;
    sv.g1 = g1;
    sv.use_g1 = use_g1;
  }

  void restore_cursor() {
    const SavedCursor& sv = saved();
    Cursor& c = cur();
    c.row = clamp_int(sv.row, 0, rows - 1);
    c.col = clamp_int(sv.col, 0, cols - 1);
    c.pending_wrap = false;
    attr = sv.attrs;
    modes.origin_mode = sv.origin_mode;
    modes.auto_wrap = sv.auto_wrap;
    g0 = sv.g0;
    g1 = sv.g1;
    use_g1 = sv.use_g1;
    touch();
  }

  // ------------------------------------------------------------------ tabs

  void next_tab() {
    Cursor& c = cur();
    int col = c.col + 1;
    while (col < cols - 1 && !tabs[static_cast<std::size_t>(col)]) ++col;
    c.col = clamp_int(col, 0, cols - 1);
    c.pending_wrap = false;
    touch();
  }

  void prev_tab() {
    Cursor& c = cur();
    int col = c.col - 1;
    while (col > 0 && !tabs[static_cast<std::size_t>(col)]) --col;
    c.col = clamp_int(col, 0, cols - 1);
    c.pending_wrap = false;
    touch();
  }

  void clear_all_tabs() { tabs.assign(static_cast<std::size_t>(cols), false); }

  void reset_tabs() {
    tabs.assign(static_cast<std::size_t>(cols), false);
    for (int c = 0; c < cols; c += 8) tabs[static_cast<std::size_t>(c)] = true;
  }

  // ------------------------------------------------------------------ modes

  void set_alt_screen(bool enable, bool clear_alt, bool save_restore) {
    if (enable == modes.alt_screen) return;
    if (enable) {
      if (save_restore) save_cursor();
      modes.alt_screen = true;
      scroll_top = 0;
      scroll_bottom = rows - 1;
      if (clear_alt) {
        clear_screen(alt);
        alt_cursor = Cursor{};
      }
      if (save_restore) {
        alt_cursor.row = 0;
        alt_cursor.col = 0;
        alt_cursor.pending_wrap = false;
      }
      mark_all_rows(alt);
    } else {
      if (clear_alt) {
        clear_screen(alt);
        alt_cursor = Cursor{};
      }
      modes.alt_screen = false;
      scroll_top = 0;
      scroll_bottom = rows - 1;
      if (save_restore) restore_cursor();
      mark_all_rows(primary);
    }
    touch();
  }

  void set_mouse_reporting(MouseReporting m, bool enable) {
    if (enable) {
      modes.mouse_reporting = m;
    } else if (modes.mouse_reporting == m) {
      modes.mouse_reporting = MouseReporting::None;
    }
  }

  void set_private_mode(int mode, bool enable) {
    switch (mode) {
      case 1: modes.application_cursor_keys = enable; break;
      case 5: modes.reverse_video = enable; break;
      case 6:
        modes.origin_mode = enable;
        cursor_home();
        break;
      case 7:
        modes.auto_wrap = enable;
        if (!enable) cur().pending_wrap = false;
        break;
      case 9:
        if (enable) modes.mouse_reporting = MouseReporting::X10;
        else if (modes.mouse_reporting == MouseReporting::X10)
          modes.mouse_reporting = MouseReporting::None;
        break;
      case 25: modes.cursor_visible = enable; break;
      case 47: set_alt_screen(enable, false, false); break;
      case 1000: set_mouse_reporting(MouseReporting::Normal, enable); break;
      case 1002: set_mouse_reporting(MouseReporting::ButtonEvent, enable); break;
      case 1003: set_mouse_reporting(MouseReporting::AnyEvent, enable); break;
      case 1004: modes.focus_events = enable; break;
      case 1005:
        if (enable) modes.mouse_encoding = MouseEncoding::Utf8;
        else if (modes.mouse_encoding == MouseEncoding::Utf8)
          modes.mouse_encoding = MouseEncoding::Default;
        break;
      case 1006:
        if (enable) modes.mouse_encoding = MouseEncoding::Sgr;
        else if (modes.mouse_encoding == MouseEncoding::Sgr)
          modes.mouse_encoding = MouseEncoding::Default;
        break;
      case 1047: set_alt_screen(enable, !enable, false); break;
      case 1048:
        if (enable) save_cursor();
        else restore_cursor();
        break;
      case 1049: set_alt_screen(enable, true, true); break;
      case 2004: modes.bracketed_paste = enable; break;
      case 2026: modes.synchronized_output = enable; break;
      default: break;
    }
    touch();
    if (observer != nullptr) observer->on_mode_changed(mode, enable, true);
  }

  void set_standard_mode(int mode, bool enable) {
    switch (mode) {
      case 4: modes.insert_mode = enable; break;
      case 20: modes.newline_mode = enable; break;
      default: break;
    }
    touch();
    if (observer != nullptr) observer->on_mode_changed(mode, enable, false);
  }

  // -------------------------------------------------------------- SGR (CSI m)

  void apply_sgr(const std::vector<CsiParam>& params) {
    if (params.empty()) {
      attr = Attributes{};
      touch();
      return;
    }
    // Group parameters: colon sub-parameters stay together with their final
    // value, e.g. 38:2::1:2:3 -> [38, 2, 0, 1, 2, 3]; plain semicolon params
    // become single-element groups.
    std::vector<std::vector<int>> groups;
    groups.reserve(params.size());
    for (const auto& p : params) {
      std::vector<int> g;
      if (p.sub.empty()) {
        g.push_back(p.value < 0 ? 0 : p.value);
      } else {
        g.reserve(p.sub.size() + 1);
        for (auto v : p.sub) g.push_back(v < 0 ? 0 : v);
        g.push_back(p.value < 0 ? 0 : p.value);
      }
      groups.push_back(std::move(g));
    }

    auto plain = [&](std::size_t idx, int& out) -> bool {
      if (idx >= groups.size() || groups[idx].size() != 1) return false;
      out = groups[idx][0];
      return true;
    };

    // Parses an extended color starting at group `i` (either the colon form
    // `38:5:n` / `38:2[:cs]:r:g:b` or the semicolon form `38;5;n` /
    // `38;2;r;g;b`). Advances `i` past any consumed follow-up parameters and
    // assigns the color when valid.
    auto parse_extended = [&](std::size_t& i, Color& target) {
      const auto& g = groups[i];
      if (g.size() > 1) {
        if (g[1] == 5 && g.size() >= 3) {
          target = Color::indexed(clamp8(g[2]));
        } else if (g[1] == 2 && g.size() >= 5) {
          const auto n = g.size();
          target = Color::rgb(clamp8(g[n - 3]), clamp8(g[n - 2]), clamp8(g[n - 1]));
        }
        return;
      }
      int kind = 0;
      if (!plain(i + 1, kind)) return;
      if (kind == 5) {
        int idx = 0;
        if (plain(i + 2, idx)) {
          target = Color::indexed(clamp8(idx));
          i += 2;
        } else {
          i += 1;
        }
      } else if (kind == 2) {
        int r = 0;
        int gr = 0;
        int b = 0;
        if (plain(i + 2, r) && plain(i + 3, gr) && plain(i + 4, b)) {
          target = Color::rgb(clamp8(r), clamp8(gr), clamp8(b));
          i += 4;
        } else {
          i += 1;
        }
      } else {
        i += 1;
      }
    };

    for (std::size_t i = 0; i < groups.size(); ++i) {
      const auto& g = groups[i];
      if (g.size() == 1) {
        const int v = g[0];
        switch (v) {
          case 0: attr = Attributes{}; break;
          case 1: attr.set(Attributes::kBold); break;
          case 2: attr.set(Attributes::kDim); break;
          case 3: attr.set(Attributes::kItalic); break;
          case 4: attr.underline = UnderlineStyle::Single; break;
          case 5: attr.set(Attributes::kBlink); break;
          case 6: attr.set(Attributes::kRapidBlink); break;
          case 7: attr.set(Attributes::kReverse); break;
          case 8: attr.set(Attributes::kHidden); break;
          case 9: attr.set(Attributes::kStrikethrough); break;
          case 21: attr.underline = UnderlineStyle::Double; break;
          case 22:
            attr.set(Attributes::kBold, false);
            attr.set(Attributes::kDim, false);
            break;
          case 23: attr.set(Attributes::kItalic, false); break;
          case 24: attr.underline = UnderlineStyle::None; break;
          case 25:
            attr.set(Attributes::kBlink, false);
            attr.set(Attributes::kRapidBlink, false);
            break;
          case 27: attr.set(Attributes::kReverse, false); break;
          case 28: attr.set(Attributes::kHidden, false); break;
          case 29: attr.set(Attributes::kStrikethrough, false); break;
          case 30:
          case 31:
          case 32:
          case 33:
          case 34:
          case 35:
          case 36:
          case 37: attr.fg = Color::indexed(static_cast<std::uint8_t>(v - 30)); break;
          case 38: parse_extended(i, attr.fg); break;
          case 39: attr.fg = Color{}; break;
          case 40:
          case 41:
          case 42:
          case 43:
          case 44:
          case 45:
          case 46:
          case 47: attr.bg = Color::indexed(static_cast<std::uint8_t>(v - 40)); break;
          case 48: parse_extended(i, attr.bg); break;
          case 49: attr.bg = Color{}; break;
          case 53: attr.set(Attributes::kOverline); break;
          case 55: attr.set(Attributes::kOverline, false); break;
          case 58: parse_extended(i, attr.underline_color); break;
          case 59: attr.underline_color = Color{}; break;
          case 90:
          case 91:
          case 92:
          case 93:
          case 94:
          case 95:
          case 96:
          case 97: attr.fg = Color::indexed(static_cast<std::uint8_t>(v - 90 + 8)); break;
          case 100:
          case 101:
          case 102:
          case 103:
          case 104:
          case 105:
          case 106:
          case 107: attr.bg = Color::indexed(static_cast<std::uint8_t>(v - 100 + 8)); break;
          default: break;
        }
      } else {
        const int v = g[0];
        if (v == 4 && g.size() >= 2) {
          switch (g[1]) {
            case 0: attr.underline = UnderlineStyle::None; break;
            case 1: attr.underline = UnderlineStyle::Single; break;
            case 2: attr.underline = UnderlineStyle::Double; break;
            case 3: attr.underline = UnderlineStyle::Curly; break;
            case 4: attr.underline = UnderlineStyle::Dotted; break;
            case 5: attr.underline = UnderlineStyle::Dashed; break;
            default: break;
          }
        } else if (v == 38) {
          parse_extended(i, attr.fg);
        } else if (v == 48) {
          parse_extended(i, attr.bg);
        } else if (v == 58) {
          parse_extended(i, attr.underline_color);
        }
      }
    }
    touch();
  }

  // ------------------------------------------------------ ParserSink actions

  void execute(std::uint8_t byte) override {
    Cursor& c = cur();
    switch (byte) {
      case 0x07:
        if (observer != nullptr) observer->on_bell();
        break;
      case 0x08:  // BS
        if (c.pending_wrap) {
          c.pending_wrap = false;
        } else if (c.col > 0) {
          --c.col;
        }
        touch();
        break;
      case 0x09:  // HT
        next_tab();
        break;
      case 0x0A:  // LF
      case 0x0B:  // VT
      case 0x0C:  // FF
        if (modes.newline_mode) c.col = 0;
        c.pending_wrap = false;
        index_down();
        break;
      case 0x0D:  // CR
        c.col = 0;
        c.pending_wrap = false;
        touch();
        break;
      case 0x0E:  // SO
        use_g1 = true;
        break;
      case 0x0F:  // SI
        use_g1 = false;
        break;
      default: break;
    }
  }

  void esc_dispatch(std::uint8_t final, std::string_view intermediates) override {
    if (intermediates.empty()) {
      switch (final) {
        case '7': save_cursor(); break;
        case '8': restore_cursor(); break;
        case 'D': index_down(); break;
        case 'E': {
          cur().col = 0;
          cur().pending_wrap = false;
          index_down();
          break;
        }
        case 'H': tabs[static_cast<std::size_t>(cur().col)] = true; break;
        case 'M': reverse_index(); break;
        case 'c': reset(); break;
        case '=':
          modes.application_keypad = true;
          if (observer != nullptr) observer->on_mode_changed(66, true, false);
          break;
        case '>':
          modes.application_keypad = false;
          if (observer != nullptr) observer->on_mode_changed(66, false, false);
          break;
        case '\\': break;  // ST outside a string: ignore
        default: break;
      }
      return;
    }
    if (intermediates == "(" && final >= 0x20 && final <= 0x7E) {
      g0 = static_cast<char>(final);
    } else if (intermediates == ")" && final >= 0x20 && final <= 0x7E) {
      g1 = static_cast<char>(final);
    } else if (intermediates == "#" && final == '8') {
      // DECALN: fill the screen with 'E'.
      Screen& s = active();
      for (auto& row : s.lines) {
        for (auto& cell : row.cells) cell = make_blank('E', 1);
        row.dirty = true;
      }
      scroll_top = 0;
      scroll_bottom = rows - 1;
      cur().row = 0;
      cur().col = 0;
      cur().pending_wrap = false;
      touch();
    }
  }

  void csi_dispatch(std::uint8_t marker, std::string_view intermediates,
                    const std::vector<CsiParam>& params, std::uint8_t final) override {
    auto arg = [&](std::size_t idx, int def) -> int {
      if (idx >= params.size()) return def;
      const int v = params[idx].value;
      return v < 0 ? def : v;
    };
    auto count = [&](std::size_t idx, int def_lo, int def_hi) -> int {
      const int v = arg(idx, -1);
      if (v < 0) return def_lo > 0 ? def_lo : 1;
      return clamp_int(v, def_lo, def_hi);
    };

    if (marker == '?') {
      if (final == 'h' || final == 'l') {
        for (const auto& p : params) {
          if (p.value > 0) set_private_mode(p.value, final == 'h');
        }
        return;
      }
      if (final == 'J' || final == 'K') {
        // DECSED / DECSEL: no protected cells are tracked; treat as ED/EL.
        if (final == 'J') erase_in_display(arg(0, 0));
        else erase_in_line(arg(0, 0));
        return;
      }
      if (final == 'n') {
        const int code = arg(0, 0);
        if (code == 6) {
          Cursor& c = cur();
          const int row = c.row + 1;
          const int col = c.col + 1;
          reply("\x1b[?" + std::to_string(row) + ";" + std::to_string(col) + "R");
        } else if (code == 5) {
          reply("\x1b[?0n");
        }
        return;
      }
      if (final == 'm') {
        // Query modifyOtherKeys resource: CSI ? 4 m -> CSI > 4 ; n m
        if (arg(0, 0) == 4) {
          reply("\x1b[>4;" + std::to_string(modes.modify_other_keys) + "m");
        }
        return;
      }
      if (final == 'c') {
        // Secondary DA is sent with '>' not '?'; ignore unknown private DA.
        return;
      }
      return;
    }

    if (marker == '>') {
      if (final == 'c') {
        reply("\x1b[>0;1;0c");  // DA2: VT420-compatible, version 1, ROM 0
        return;
      }
      if (final == 'q') {
        reply("\x1bP>|Prism(0.1.0)\x1b\\");  // XTVERSION
        return;
      }
      if (final == 'm') {
        if (arg(0, 0) == 4) {
          modes.modify_other_keys = clamp_int(arg(1, 0), 0, 2);
          touch();
        }
        return;
      }
      return;
    }

    if (marker != 0) return;

    if (intermediates == " " && final == 'q') {
      // DECSCUSR: CSI Ps SP q
      const int v = arg(0, 0);
      switch (v) {
        case 0:
          cursor_shape = CursorShape::Block;
          cursor_blink = true;
          break;
        case 1:
          cursor_shape = CursorShape::Block;
          cursor_blink = true;
          break;
        case 2:
          cursor_shape = CursorShape::Block;
          cursor_blink = false;
          break;
        case 3:
          cursor_shape = CursorShape::Underline;
          cursor_blink = true;
          break;
        case 4:
          cursor_shape = CursorShape::Underline;
          cursor_blink = false;
          break;
        case 5:
          cursor_shape = CursorShape::Bar;
          cursor_blink = true;
          break;
        case 6:
          cursor_shape = CursorShape::Bar;
          cursor_blink = false;
          break;
        default: break;
      }
      touch();
      return;
    }
    if (intermediates == "!" && final == 'p') {
      soft_reset();
      return;
    }
    if (!intermediates.empty()) return;

    Cursor& c = cur();
    const int top_limit = modes.origin_mode ? scroll_top : 0;
    const int bottom_limit = modes.origin_mode ? scroll_bottom : rows - 1;

    switch (final) {
      case 'A': {  // CUU
        const int n = count(0, 1, rows);
        const int lo = (c.row >= scroll_top && c.row <= scroll_bottom) ? scroll_top : 0;
        set_cursor_pos(std::max(lo, c.row - n), c.col);
        break;
      }
      case 'B':    // CUD
      case 'e': {  // VPR
        const int n = count(0, 1, rows);
        const int hi = (c.row >= scroll_top && c.row <= scroll_bottom) ? scroll_bottom : rows - 1;
        set_cursor_pos(std::min(hi, c.row + n), c.col);
        break;
      }
      case 'C':    // CUF
      case 'a': {  // HPR
        const int n = count(0, 1, cols);
        set_cursor_pos(c.row, std::min(cols - 1, c.col + n));
        break;
      }
      case 'D': {  // CUB
        const int n = count(0, 1, cols);
        set_cursor_pos(c.row, std::max(0, c.col - n));
        break;
      }
      case 'E': {  // CNL
        const int n = count(0, 1, rows);
        const int hi = (c.row >= scroll_top && c.row <= scroll_bottom) ? scroll_bottom : rows - 1;
        set_cursor_pos(std::min(hi, c.row + n), 0);
        break;
      }
      case 'F': {  // CPL
        const int n = count(0, 1, rows);
        const int lo = (c.row >= scroll_top && c.row <= scroll_bottom) ? scroll_top : 0;
        set_cursor_pos(std::max(lo, c.row - n), 0);
        break;
      }
      case 'G':    // CHA
      case '`': {  // HPA
        const int n = count(0, 1, cols);
        set_cursor_pos(c.row, clamp_int(n - 1, 0, cols - 1));
        break;
      }
      case 'd': {  // VPA
        const int n = count(0, 1, rows);
        const int row = clamp_int(top_limit + n - 1, top_limit, bottom_limit);
        set_cursor_pos(row, c.col);
        break;
      }
      case 'H':    // CUP
      case 'f': {  // HVP
        const int r = count(0, 1, rows);
        const int col = count(1, 1, cols);
        const int row = clamp_int(top_limit + r - 1, top_limit, bottom_limit);
        set_cursor_pos(row, clamp_int(col - 1, 0, cols - 1));
        break;
      }
      case 'I': {  // CHT
        const int n = count(0, 1, cols);
        for (int i = 0; i < n; ++i) next_tab();
        break;
      }
      case 'Z': {  // CBT
        const int n = count(0, 1, cols);
        for (int i = 0; i < n; ++i) prev_tab();
        break;
      }
      case 'J': erase_in_display(arg(0, 0)); break;
      case 'K': erase_in_line(arg(0, 0)); break;
      case 'L': insert_lines(count(0, 1, rows)); break;
      case 'M': delete_lines(count(0, 1, rows)); break;
      case 'P': delete_chars(count(0, 1, cols)); break;
      case '@': insert_chars(count(0, 1, cols)); break;
      case 'X': erase_chars(count(0, 1, cols)); break;
      case 'S': scroll_up(count(0, 1, rows), true); break;
      case 'T': {
        if (params.size() <= 1) scroll_down(count(0, 1, rows));
        break;
      }
      case 'b': {  // REP
        if (last_printed == 0) break;
        const int n = count(0, 1, 65535);
        for (int i = 0; i < n; ++i) print(last_printed);
        break;
      }
      case 'c': {  // DA1
        const int v = arg(0, 0);
        if (v == 0) reply("\x1b[?62;1;22c");
        break;
      }
      case 'n': {  // DSR
        const int v = arg(0, 0);
        if (v == 5) {
          reply("\x1b[0n");
        } else if (v == 6) {
          const int row = c.row + 1;
          const int col = c.col + 1;
          reply("\x1b[" + std::to_string(row) + ";" + std::to_string(col) + "R");
        }
        break;
      }
      case 'g': {  // TBC
        const int v = arg(0, 0);
        if (v == 0) tabs[static_cast<std::size_t>(c.col)] = false;
        else if (v == 3) clear_all_tabs();
        break;
      }
      case 'h':
        for (const auto& p : params) {
          if (p.value > 0) set_standard_mode(p.value, true);
        }
        break;
      case 'l':
        for (const auto& p : params) {
          if (p.value > 0) set_standard_mode(p.value, false);
        }
        break;
      case 'm': apply_sgr(params); break;
      case 'r': {  // DECSTBM
        int top = arg(0, 1);
        int bottom = arg(1, rows);
        if (top < 1) top = 1;
        if (bottom > rows || bottom < 1) bottom = rows;
        if (top >= bottom) break;
        scroll_top = top - 1;
        scroll_bottom = bottom - 1;
        cursor_home();
        break;
      }
      case 's': {  // SCOSC
        if (params.empty()) save_cursor();
        break;
      }
      case 'u': restore_cursor(); break;  // SCORC
      case 't': {                         // Window manipulation (minimal)
        const int op = arg(0, 0);
        if (op == 18) {
          reply("\x1b[8;" + std::to_string(rows) + ";" + std::to_string(cols) + "t");
        }
        // CSI 21 t (report title) is deliberately unsupported: a remote host
        // could set the title to a command line and read it back as input.
        break;
      }
      case 'x': {  // DECREQTPARM
        const int v = arg(0, 0);
        if (v == 0 || v == 1) {
          reply("\x1b[" + std::to_string(v + 2) + ";1;1;1;1;1;1x");
        }
        break;
      }
      default: break;
    }
  }

  void osc_dispatch(std::string_view data) override {
    const auto sep = data.find(';');
    const std::string_view code = data.substr(0, sep == std::string_view::npos ? data.size() : sep);
    const std::string_view rest =
        sep == std::string_view::npos ? std::string_view{} : data.substr(sep + 1);

    if (code == "0" || code == "2") {
      title = detail::sanitize_title(rest);
      if (observer != nullptr) observer->on_title_changed(title, parse_uint(code, 0));
      return;
    }
    if (code == "1") return;  // icon name

    if (code == "4") {
      const auto tokens = split_semicolons(rest);
      for (std::size_t i = 0; i + 1 < tokens.size(); i += 2) {
        const int idx = parse_uint(tokens[i], -1);
        if (idx < 0 || idx > 255) continue;
        const std::string_view spec = tokens[i + 1];
        if (spec == "?") {
          reply("\x1b]4;" + std::to_string(idx) + ";" +
                detail::format_osc_rgb(palette[static_cast<std::size_t>(idx)]) + "\x1b\\");
        } else if (const auto rgb = detail::parse_color_spec(spec)) {
          palette[static_cast<std::size_t>(idx)] = *rgb;
          if (observer != nullptr) {
            observer->on_palette_changed(idx, Color::rgb(*rgb));
          }
        }
      }
      return;
    }

    if (code == "10" || code == "11" || code == "12") {
      const int which = parse_uint(code, 10);
      Rgb* target = which == 10 ? &default_fg : (which == 11 ? &default_bg : &default_cursor);
      if (rest == "?") {
        reply("\x1b]" + std::to_string(which) + ";" + detail::format_osc_rgb(*target) + "\x1b\\");
      } else if (const auto rgb = detail::parse_color_spec(rest)) {
        *target = *rgb;
        if (observer != nullptr) observer->on_default_color_changed(which, Color::rgb(*rgb));
      }
      return;
    }

    if (code == "104") {
      if (rest.empty()) {
        palette = make_default_palette();
      } else {
        for (auto tok : split_semicolons(rest)) {
          const int idx = parse_uint(tok, -1);
          if (idx >= 0 && idx <= 255) {
            palette[static_cast<std::size_t>(idx)] =
                make_default_palette()[static_cast<std::size_t>(idx)];
            if (observer != nullptr) {
              observer->on_palette_changed(idx, Color::rgb(palette[static_cast<std::size_t>(idx)]));
            }
          }
        }
      }
      return;
    }

    if (code == "110") {
      default_fg = kDefaultFg;
      if (observer != nullptr) observer->on_default_color_changed(10, Color::rgb(default_fg));
      return;
    }
    if (code == "111") {
      default_bg = kDefaultBg;
      if (observer != nullptr) observer->on_default_color_changed(11, Color::rgb(default_bg));
      return;
    }
    if (code == "112") {
      default_cursor = kDefaultCursor;
      if (observer != nullptr) observer->on_default_color_changed(12, Color::rgb(default_cursor));
      return;
    }

    if (code == "7") {
      // Only trust directories on this machine: over ssh the remote shell
      // emits OSC 7 too, and its paths mean nothing locally.
      std::string_view path = rest;
      if (rest.substr(0, 7) == "file://") {
        const auto after = rest.substr(7);
        const auto slash = after.find('/');
        if (slash == std::string_view::npos) return;
        if (!detail::is_local_host(after.substr(0, slash))) return;
        path = after.substr(slash);
      }
      const std::string decoded = detail::percent_decode(path);
      if (decoded.empty() || decoded.front() != '/') return;
      for (const char ch : decoded) {
        if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7f) return;
      }
      if (observer != nullptr) observer->on_cwd_changed(decoded);
      return;
    }

    if (code == "8") {
      const auto sep2 = rest.find(';');
      const std::string_view params =
          rest.substr(0, sep2 == std::string_view::npos ? rest.size() : sep2);
      const std::string_view uri =
          sep2 == std::string_view::npos ? std::string_view{} : rest.substr(sep2 + 1);
      hyperlink_uri = std::string(uri);
      hyperlink_id = std::string(params);
      current_link = intern_link(hyperlink_uri);
      if (observer != nullptr) observer->on_hyperlink_changed(hyperlink_uri, hyperlink_id);
      return;
    }

    if (code == "52") {
      const auto sep2 = rest.find(';');
      std::string_view selection =
          rest.substr(0, sep2 == std::string_view::npos ? rest.size() : sep2);
      const std::string_view payload =
          sep2 == std::string_view::npos ? std::string_view{} : rest.substr(sep2 + 1);
      if (selection.empty()) selection = "c";
      if (payload == "?") {
        if (observer != nullptr) observer->on_clipboard_query(selection);
      } else if (const auto decoded = detail::base64_decode(payload)) {
        if (observer != nullptr) observer->on_clipboard_request(selection, *decoded);
      }
      return;
    }

    if (code == "133") {
      if (rest.empty()) return;
      PromptMark mark;
      switch (rest[0]) {
        case 'A': mark.kind = PromptMark::Kind::PromptStart; break;
        case 'B': mark.kind = PromptMark::Kind::InputStart; break;
        case 'C': mark.kind = PromptMark::Kind::OutputStart; break;
        case 'D': {
          mark.kind = PromptMark::Kind::CommandEnd;
          const auto pos = rest.find(';');
          if (pos != std::string_view::npos) {
            mark.exit_code = parse_uint(rest.substr(pos + 1), -1);
          }
          break;
        }
        default: return;
      }
      if (observer != nullptr) observer->on_prompt_mark(mark);
      return;
    }
  }

  void dcs_hook(std::uint8_t, std::string_view, const std::vector<CsiParam>&,
                std::uint8_t) override {}
  void dcs_put(std::uint8_t) override {}
  void dcs_unhook() override {}

  // -------------------------------------------------------------- resets

  void soft_reset() {
    attr = Attributes{};
    scroll_top = 0;
    scroll_bottom = rows - 1;
    modes.insert_mode = false;
    modes.origin_mode = false;
    modes.auto_wrap = true;
    modes.application_cursor_keys = false;
    modes.application_keypad = false;
    modes.cursor_visible = true;
    modes.modify_other_keys = 0;
    cursor_shape = CursorShape::Block;
    cursor_blink = true;
    primary_cursor.pending_wrap = false;
    alt_cursor.pending_wrap = false;
    touch();
  }

  void reset() {
    parser.reset();
    primary = Screen{};
    alt = Screen{};
    init_screen(primary, rows, cols);
    init_screen(alt, rows, cols);
    primary_cursor = Cursor{};
    alt_cursor = Cursor{};
    saved_primary = SavedCursor{};
    saved_alt = SavedCursor{};
    attr = Attributes{};
    modes = Modes{};
    scroll_top = 0;
    scroll_bottom = rows - 1;
    reset_tabs();
    scrollback.clear();
    palette = make_default_palette();
    default_fg = kDefaultFg;
    default_bg = kDefaultBg;
    default_cursor = kDefaultCursor;
    hyperlink_uri.clear();
    hyperlink_id.clear();
    links.assign(1, std::string{});
    free_links.clear();
    link_ids.clear();
    current_link = 0;
    links_until_gc = kLinkGcInterval;
    last_printed = 0;
    g0 = 'B';
    g1 = 'B';
    use_g1 = false;
    cursor_shape = CursorShape::Block;
    cursor_blink = true;
    mark_all_rows(primary);
    mark_all_rows(alt);
    touch();
  }

  // --------------------------------------------------------------- resizing

  static void resize_screen_simple(Screen& s, int new_rows, int new_cols) {
    std::vector<Row> lines;
    lines.reserve(static_cast<std::size_t>(new_rows));
    const int copy_rows = std::min(new_rows, s.rows);
    const int copy_cols = std::min(new_cols, s.cols);
    for (int r = 0; r < new_rows; ++r) {
      Row row = Row::blank(new_cols);
      if (r < copy_rows) {
        const Row& old = s.lines[static_cast<std::size_t>(r)];
        for (int c = 0; c < copy_cols && c < static_cast<int>(old.cells.size()); ++c) {
          row.cells[static_cast<std::size_t>(c)] = old.cells[static_cast<std::size_t>(c)];
        }
        row.wrapped = old.wrapped;
      }
      sanitize_row(row, Attributes{});
      row.dirty = true;
      lines.push_back(std::move(row));
    }
    s.lines = std::move(lines);
    s.rows = new_rows;
    s.cols = new_cols;
  }

  void resize_primary_rows_only(int new_rows) {
    const int old_rows = primary.rows;
    if (new_rows == old_rows) return;
    if (new_rows < old_rows) {
      // Scroll off just enough top rows that the cursor stays on screen.
      const int shift = std::max(0, primary_cursor.row - (new_rows - 1));
      for (int i = 0; i < shift; ++i) {
        scrollback.push(std::move(primary.lines[0]));
        primary.lines.erase(primary.lines.begin());
      }
      primary_cursor.row = std::max(0, primary_cursor.row - shift);
      if (static_cast<int>(primary.lines.size()) > new_rows) {
        primary.lines.resize(static_cast<std::size_t>(new_rows));
      }
    }
    while (static_cast<int>(primary.lines.size()) < new_rows) {
      primary.lines.push_back(Row::blank(primary.cols));
    }
    primary.rows = new_rows;
    for (auto& r : primary.lines) r.dirty = true;
  }

  void reflow_primary(int new_rows, int new_cols) {
    struct LogicalLine {
      std::vector<Cell> cells;
      bool has_cursor = false;
      int cursor_offset = 0;
    };

    const int old_cols = primary.cols;
    std::vector<LogicalLine> logical;
    logical.reserve(scrollback.size() + primary.lines.size());
    bool in_progress = false;

    auto add_row = [&](const Row& row, int primary_row) {
      if (!in_progress) {
        logical.emplace_back();
        in_progress = true;
      }
      LogicalLine& line = logical.back();
      std::size_t n = row.cells.size();
      if (!row.wrapped) {
        while (n > 0 && is_default_blank(row.cells[n - 1])) --n;
      }
      const int base = static_cast<int>(line.cells.size());
      line.cells.insert(line.cells.end(), row.cells.begin(),
                        row.cells.begin() + static_cast<std::ptrdiff_t>(n));
      if (primary_row >= 0 && primary_row == primary_cursor.row) {
        line.has_cursor = true;
        line.cursor_offset = base + primary_cursor.col;
      }
      if (!row.wrapped) in_progress = false;
    };

    for (std::size_t i = 0; i < scrollback.size(); ++i) add_row(scrollback.at(i), -1);
    for (int r = 0; r < primary.rows; ++r) add_row(primary.lines[static_cast<std::size_t>(r)], r);
    (void)old_cols;

    // Blank padding rows below the content (including below the cursor) are
    // not logical lines: dropping them prevents a reflow from scrolling real
    // content off the top when the screen shrinks.
    while (!logical.empty()) {
      const LogicalLine& last = logical.back();
      if (last.has_cursor || !last.cells.empty()) break;
      logical.pop_back();
    }
    if (logical.empty()) logical.emplace_back();

    std::vector<Row> physical;
    int cursor_global_row = -1;
    int cursor_col = 0;
    bool cursor_pending = false;
    const bool was_pending_wrap = primary_cursor.pending_wrap;
    for (auto& line : logical) {
      const int trimmed_len = static_cast<int>(line.cells.size());
      int cr = 0;
      int cc = 0;
      bool pending = false;
      if (line.has_cursor) {
        if (trimmed_len == 0) {
          // Blank line: stay on this single row and clamp the column.
          cc = clamp_int(line.cursor_offset, 0, new_cols - 1);
          cr = 0;
          line.cells.resize(static_cast<std::size_t>(cc) + 1);
        } else if (line.cursor_offset == trimmed_len && line.cursor_offset > 0 &&
                   line.cursor_offset % new_cols == 0) {
          // Cursor right after the last character on a row boundary: it sits
          // at the end of the previous row with a pending wrap.
          cr = line.cursor_offset / new_cols - 1;
          cc = new_cols - 1;
          pending = true;
        } else {
          if (line.cursor_offset >= trimmed_len) {
            line.cells.resize(static_cast<std::size_t>(line.cursor_offset) + 1);
          }
          cr = line.cursor_offset / new_cols;
          cc = line.cursor_offset % new_cols;
          pending = was_pending_wrap && cc == new_cols - 1;
        }
        cursor_global_row = static_cast<int>(physical.size()) + cr;
        cursor_col = cc;
        cursor_pending = pending;
      }
      const int content_len = static_cast<int>(line.cells.size());
      int rows_in_line = std::max(1, (content_len + new_cols - 1) / new_cols);
      if (line.has_cursor) rows_in_line = std::max(rows_in_line, cr + 1);
      for (int r = 0; r < rows_in_line; ++r) {
        Row row = Row::blank(new_cols);
        for (int c = 0; c < new_cols; ++c) {
          const int idx = r * new_cols + c;
          if (idx < content_len) {
            row.cells[static_cast<std::size_t>(c)] = line.cells[static_cast<std::size_t>(idx)];
          }
        }
        sanitize_row(row, Attributes{});
        row.wrapped = (r + 1 < rows_in_line);
        row.dirty = true;
        physical.push_back(std::move(row));
      }
    }

    const int total = static_cast<int>(physical.size());
    const int overflow = std::max(0, total - new_rows);
    Scrollback new_sb(opts.scrollback_limit);
    for (int i = 0; i < overflow; ++i)
      new_sb.push(std::move(physical[static_cast<std::size_t>(i)]));
    std::vector<Row> screen;
    screen.reserve(static_cast<std::size_t>(new_rows));
    for (int i = overflow; i < total && static_cast<int>(screen.size()) < new_rows; ++i) {
      screen.push_back(std::move(physical[static_cast<std::size_t>(i)]));
    }
    while (static_cast<int>(screen.size()) < new_rows) screen.push_back(Row::blank(new_cols));
    for (auto& r : screen) r.dirty = true;

    scrollback = std::move(new_sb);
    primary.lines = std::move(screen);
    primary.rows = new_rows;
    primary.cols = new_cols;

    int screen_row = (cursor_global_row < 0 ? 0 : cursor_global_row) - overflow;
    primary_cursor.row = clamp_int(screen_row, 0, new_rows - 1);
    primary_cursor.col = clamp_int(cursor_col, 0, new_cols - 1);
    primary_cursor.pending_wrap = cursor_pending && (primary_cursor.col == new_cols - 1);
  }

  void resize(int new_rows, int new_cols) {
    new_rows = std::max(1, new_rows);
    new_cols = std::max(1, new_cols);
    if (new_rows == rows && new_cols == cols) return;
    const int old_cols = cols;

    if (new_cols != old_cols) {
      reflow_primary(new_rows, new_cols);
    } else {
      resize_primary_rows_only(new_rows);
    }

    resize_screen_simple(alt, new_rows, new_cols);
    alt_cursor.row = clamp_int(alt_cursor.row, 0, new_rows - 1);
    alt_cursor.col = clamp_int(alt_cursor.col, 0, new_cols - 1);
    if (alt_cursor.pending_wrap && alt_cursor.col != new_cols - 1) alt_cursor.pending_wrap = false;
    primary_cursor.row = clamp_int(primary_cursor.row, 0, new_rows - 1);
    primary_cursor.col = clamp_int(primary_cursor.col, 0, new_cols - 1);

    rows = new_rows;
    cols = new_cols;
    // Tabs: keep existing stops, initialize new columns on 8-column boundaries.
    std::vector<bool> new_tabs(static_cast<std::size_t>(new_cols), false);
    for (int c = 0; c < new_cols; ++c) {
      new_tabs[static_cast<std::size_t>(c)] =
          c < old_cols ? tabs[static_cast<std::size_t>(c)] : (c % 8 == 0);
    }
    tabs = std::move(new_tabs);
    scroll_top = 0;
    scroll_bottom = rows - 1;
    mark_all_rows(primary);
    mark_all_rows(alt);
    touch();
  }
};

// ===========================================================================
// Terminal facade
// ===========================================================================

Terminal::Terminal() : Terminal(Options{}) {}
Terminal::Terminal(Options options) : impl_(std::make_unique<Impl>(options)) {}
Terminal::~Terminal() = default;
Terminal::Terminal(Terminal&&) noexcept = default;
Terminal& Terminal::operator=(Terminal&&) noexcept = default;

void Terminal::set_observer(Observer* observer) { impl_->observer = observer; }
Observer* Terminal::observer() const noexcept { return impl_->observer; }

void Terminal::reset() { impl_->reset(); }
void Terminal::feed(std::span<const std::byte> bytes) { impl_->parser.feed(bytes); }

void Terminal::resize(int rows, int cols) {
  impl_->resize(rows, cols);
  impl_->mark_all_rows(impl_->primary);
  impl_->mark_all_rows(impl_->alt);
}

int Terminal::rows() const noexcept { return impl_->rows; }
int Terminal::cols() const noexcept { return impl_->cols; }

const Grid& Terminal::grid() const { return impl_->active_grid_view(); }
const Grid& Terminal::primary_grid() const { return impl_->primary_grid_view; }
const Grid& Terminal::alt_grid() const { return impl_->alt_grid_view; }
const Scrollback& Terminal::scrollback() const noexcept { return impl_->scrollback; }

const Cursor& Terminal::cursor() const noexcept { return impl_->cur(); }
const Modes& Terminal::modes() const noexcept { return impl_->modes; }
const Attributes& Terminal::attributes() const noexcept { return impl_->attr; }
CursorShape Terminal::cursor_shape() const noexcept { return impl_->cursor_shape; }
bool Terminal::cursor_blink() const noexcept { return impl_->cursor_blink; }

void Terminal::set_scrollback_limit(std::size_t limit) { impl_->scrollback.set_capacity(limit); }
std::size_t Terminal::scrollback_limit() const noexcept { return impl_->scrollback.capacity(); }

void Terminal::set_cursor_shape(CursorShape shape) {
  if (impl_->cursor_shape == shape) return;
  impl_->cursor_shape = shape;
  impl_->cursor_dirty_flag = true;
}

void Terminal::set_cursor_blink(bool blink) {
  if (impl_->cursor_blink == blink) return;
  impl_->cursor_blink = blink;
  impl_->cursor_dirty_flag = true;
}

const std::string& Terminal::title() const noexcept { return impl_->title; }
const std::string& Terminal::hyperlink_uri() const noexcept { return impl_->hyperlink_uri; }
const std::string& Terminal::hyperlink_id() const noexcept { return impl_->hyperlink_id; }
const std::string& Terminal::link_uri(std::uint16_t link) const noexcept {
  return impl_->links[link < impl_->links.size() ? link : 0];
}

Rgb Terminal::palette_color(int index) const {
  if (index < 0 || index > 255) return Rgb{};
  return impl_->palette[static_cast<std::size_t>(index)];
}
Rgb Terminal::default_color(int which) const {
  if (which == 10) return impl_->default_fg;
  if (which == 11) return impl_->default_bg;
  if (which == 12) return impl_->default_cursor;
  return Rgb{};
}
const std::array<Rgb, 256>& Terminal::palette() const noexcept { return impl_->palette; }

std::vector<int> Terminal::take_dirty_rows() {
  std::vector<int> out;
  auto& s = impl_->active();
  for (int r = 0; r < s.rows; ++r) {
    if (s.lines[static_cast<std::size_t>(r)].dirty) {
      out.push_back(r);
      s.lines[static_cast<std::size_t>(r)].dirty = false;
    }
  }
  impl_->dirty_flag = impl_->cursor_dirty_flag;
  return out;
}

void Terminal::mark_all_dirty() {
  impl_->mark_all_rows(impl_->primary);
  impl_->mark_all_rows(impl_->alt);
  impl_->cursor_dirty_flag = true;
  impl_->dirty_flag = true;
}

bool Terminal::cursor_dirty() const noexcept { return impl_->cursor_dirty_flag; }
void Terminal::clear_cursor_dirty() { impl_->cursor_dirty_flag = false; }

bool Terminal::has_dirty() const noexcept {
  if (impl_->cursor_dirty_flag) return true;
  const auto& s = impl_->active();
  for (const auto& r : s.lines) {
    if (r.dirty) return true;
  }
  return false;
}

}  // namespace prism::vtcore
