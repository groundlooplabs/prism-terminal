// SPDX-License-Identifier: MIT
#include "prism/vtcore/cell.hpp"

namespace prism::vtcore {

Row Row::blank(int cols) {
  Row row;
  const auto n = static_cast<std::size_t>(cols < 0 ? 0 : cols);
  row.cells.assign(n, Cell{});
  row.wrapped = false;
  row.dirty = true;
  return row;
}

void append_utf8(std::string& out, char32_t cp) {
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
  } else if (v < 0x110000) {
    out.push_back(static_cast<char>(0xF0 | (v >> 18)));
    out.push_back(static_cast<char>(0x80 | ((v >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (v & 0x3F)));
  } else {
    out.push_back(static_cast<char>('?'));
  }
}

namespace {

bool is_blank_cell(const Cell& c) {
  return c.codepoint == ' ' && (c.width == 1 || c.width == 0) &&
         c.attrs == Attributes{} && c.combining == 0;
}

}  // namespace

std::string Grid::row_text(int r) const {
  if (!rows_ || r < 0 || r >= rows()) return {};
  const Row& rw = row(r);
  std::size_t last = rw.cells.size();
  while (last > 0) {
    const Cell& c = rw.cells[last - 1];
    if (is_blank_cell(c)) {
      --last;
    } else {
      break;
    }
  }
  std::string out;
  for (std::size_t i = 0; i < last; ++i) {
    const Cell& c = rw.cells[i];
    if (c.is_continuation()) continue;
    if (c.codepoint == 0) continue;
    append_utf8(out, c.codepoint);
    if (c.combining != 0) append_utf8(out, c.combining);
  }
  return out;
}

std::string Grid::text() const {
  std::string out;
  const int n = rows();
  for (int r = 0; r < n; ++r) {
    if (r != 0) out.push_back('\n');
    out += row_text(r);
  }
  return out;
}

}  // namespace prism::vtcore
