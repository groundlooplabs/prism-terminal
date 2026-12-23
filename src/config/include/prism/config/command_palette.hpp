// SPDX-License-Identifier: MIT
// Prism config — fuzzy command palette matching (T3.3). Pure C++20, no Qt.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prism::config {

struct FuzzyMatch {
  /// Index of the candidate in the input list.
  int index = 0;
  /// Higher is better.
  int score = 0;
  /// Byte positions in the candidate matched by pattern characters.
  std::vector<int> positions;
};

/// Case-insensitive subsequence match of `pattern` in `candidate`.
/// An empty pattern matches everything with score 0 and no positions.
/// Scoring favors contiguous runs, word-boundary starts and early matches.
std::optional<FuzzyMatch> fuzzy_match(std::string_view pattern, std::string_view candidate,
                                      int index = 0);

/// Match and rank all candidates. Higher scores first; ties preserve input
/// order. Empty pattern returns every candidate with score 0 in input order.
std::vector<FuzzyMatch> fuzzy_filter(std::string_view pattern,
                                     const std::vector<std::string>& candidates);

}  // namespace prism::config
