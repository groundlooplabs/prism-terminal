// SPDX-License-Identifier: MIT
#include "prism/session/search.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <string>

#include "prism/vtcore/cell.hpp"

namespace prism::session {

namespace {

struct RowText {
  std::string utf8;
  // Byte offset -> cell column of the character owning that byte.
  std::vector<int> byte_col;
  // Cell column -> width in cells for each lead cell (0 for continuation).
  std::vector<int> cell_width;
  int cols = 0;
};

RowText build_row_text(const vtcore::Row& row) {
  RowText out;
  out.cols = static_cast<int>(row.cells.size());
  out.cell_width.assign(static_cast<std::size_t>(out.cols), 0);
  for (int col = 0; col < out.cols; ++col) {
    const vtcore::Cell& c = row.cells[static_cast<std::size_t>(col)];
    if (c.is_continuation()) continue;
    const int w = c.width == 2 ? 2 : 1;
    out.cell_width[static_cast<std::size_t>(col)] = std::min(w, out.cols - col);
    std::string tmp;
    if (c.codepoint != 0) vtcore::append_utf8(tmp, c.codepoint);
    if (c.combining != 0) vtcore::append_utf8(tmp, c.combining);
    for (std::size_t i = 0; i < tmp.size(); ++i) {
      out.byte_col.push_back(col);
    }
    out.utf8 += tmp;
  }
  return out;
}

int end_col_for(const RowText& rt, std::size_t byte_end) {
  if (byte_end == 0 || rt.byte_col.empty()) return 0;
  const std::size_t idx = std::min(byte_end - 1, rt.byte_col.size() - 1);
  const int col = rt.byte_col[idx];
  const int w = rt.cell_width[static_cast<std::size_t>(col)];
  return std::min(rt.cols, col + std::max(w, 1));
}

void append_match(const RowText& rt, std::uint64_t line, std::size_t b0, std::size_t b1,
                  std::vector<SearchMatch>& out) {
  if (b1 <= b0 || b0 >= rt.byte_col.size()) return;
  const int start_col = rt.byte_col[b0];
  const int end_col = end_col_for(rt, b1);
  if (start_col < end_col) out.push_back({line, start_col, end_col});
}

}  // namespace

void search_row(const vtcore::Row& row, std::uint64_t line, std::string_view pattern,
                const SearchOptions& options, std::vector<SearchMatch>& out) {
  if (pattern.empty()) return;
  const RowText rt = build_row_text(row);
  if (rt.utf8.empty()) return;

  if (options.regex) {
    try {
      auto flags = std::regex::ECMAScript;
      if (!options.case_sensitive) flags |= std::regex::icase;
      const std::regex re(std::string(pattern), flags);
      auto begin = std::sregex_iterator(rt.utf8.begin(), rt.utf8.end(), re);
      const auto end = std::sregex_iterator();
      for (auto it = begin; it != end; ++it) {
        if (it->length(0) <= 0) continue;  // skip zero-length matches
        const auto pos = static_cast<std::size_t>(it->position(0));
        const auto len = static_cast<std::size_t>(it->length(0));
        append_match(rt, line, pos, pos + len, out);
      }
    } catch (const std::regex_error&) {
      // Invalid pattern: no matches.
    }
    return;
  }

  const std::string needle(pattern);
  if (options.case_sensitive) {
    std::size_t pos = 0;
    while ((pos = rt.utf8.find(needle, pos)) != std::string::npos) {
      append_match(rt, line, pos, pos + needle.size(), out);
      pos += needle.size();
    }
  } else {
    // ASCII case-insensitive literal search.
    std::string hay = rt.utf8;
    std::string low = needle;
    for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (low.empty()) return;
    std::size_t pos = 0;
    while ((pos = hay.find(low, pos)) != std::string::npos) {
      append_match(rt, line, pos, pos + low.size(), out);
      pos += low.size();
    }
  }
}

std::vector<SearchMatch> search_rows(const std::vector<const vtcore::Row*>& lines,
                                     std::uint64_t first_line, std::string_view pattern,
                                     const SearchOptions& options) {
  std::vector<SearchMatch> out;
  if (pattern.empty()) return out;
  if (options.regex) {
    try {
      auto flags = std::regex::ECMAScript;
      if (!options.case_sensitive) flags |= std::regex::icase;
      (void)std::regex(std::string(pattern), flags);  // validate once up front
    } catch (const std::regex_error&) {
      return out;
    }
  }
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (lines[i] != nullptr) {
      search_row(*lines[i], first_line + i, pattern, options, out);
    }
  }
  return out;
}

}  // namespace prism::session
