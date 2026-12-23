// SPDX-License-Identifier: MIT
// Prism session — scrollback search (literal + regex, pure C++20).
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "prism/vtcore/cell.hpp"

namespace prism::session {

struct SearchOptions {
  bool regex = false;
  bool case_sensitive = false;
};

/// A match in absolute line / cell columns (`end_col` exclusive).
struct SearchMatch {
  std::uint64_t line = 0;
  int start_col = 0;
  int end_col = 0;
};

/// Search one row's text and append matches at `line`.
void search_row(const vtcore::Row& row, std::uint64_t line, std::string_view pattern,
                const SearchOptions& options, std::vector<SearchMatch>& out);

/// Search an ordered list of rows. `lines[i]` corresponds to `first_line + i`.
/// Invalid regex patterns yield no matches. Literal search is non-overlapping.
std::vector<SearchMatch> search_rows(const std::vector<const vtcore::Row*>& lines,
                                     std::uint64_t first_line, std::string_view pattern,
                                     const SearchOptions& options);

}  // namespace prism::session
