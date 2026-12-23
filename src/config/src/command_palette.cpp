// SPDX-License-Identifier: MIT
#include "prism/config/command_palette.hpp"

#include <algorithm>
#include <cctype>

namespace prism::config {

namespace {

char lo(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool is_boundary(std::string_view s, int pos) {
  if (pos == 0) return true;
  const char prev = s[static_cast<std::size_t>(pos - 1)];
  const char cur = s[static_cast<std::size_t>(pos)];
  if (prev == ' ' || prev == '/' || prev == '_' || prev == '-' || prev == '.' || prev == '>' ||
      prev == ':' || prev == '(') {
    return true;
  }
  if (std::islower(static_cast<unsigned char>(prev)) != 0 &&
      std::isupper(static_cast<unsigned char>(cur)) != 0) {
    return true;
  }
  return false;
}

}  // namespace

std::optional<FuzzyMatch> fuzzy_match(std::string_view pattern, std::string_view candidate,
                                      int index) {
  FuzzyMatch out;
  out.index = index;
  if (pattern.empty()) return out;
  if (pattern.size() > candidate.size()) return std::nullopt;

  // Greedy subsequence match, case-insensitive (ASCII).
  std::size_t pi = 0;
  int prev_pos = -2;
  int score = 0;
  for (std::size_t ci = 0; ci < candidate.size() && pi < pattern.size(); ++ci) {
    if (lo(candidate[ci]) != lo(pattern[pi])) continue;
    const int pos = static_cast<int>(ci);
    out.positions.push_back(pos);
    int gain = 4;
    if (is_boundary(candidate, pos)) gain += 6;
    if (pos == prev_pos + 1) gain += 5;
    if (pos == 0) gain += 2;
    // Small preference for earlier matches (bounded so it never dominates).
    gain -= std::min(pos, 20) / 10;
    score += gain;
    prev_pos = pos;
    ++pi;
  }
  if (pi != pattern.size()) return std::nullopt;
  // Prefer shorter candidates modestly when scores tie.
  out.score = score;
  return out;
}

std::vector<FuzzyMatch> fuzzy_filter(std::string_view pattern,
                                     const std::vector<std::string>& candidates) {
  std::vector<FuzzyMatch> out;
  if (pattern.empty()) {
    out.reserve(candidates.size());
    for (std::size_t i = 0; i < candidates.size(); ++i) {
      out.push_back(FuzzyMatch{static_cast<int>(i), 0, {}});
    }
    return out;
  }
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    if (auto m = fuzzy_match(pattern, candidates[i], static_cast<int>(i))) {
      out.push_back(std::move(*m));
    }
  }
  // Higher score first; ties preserve input order (std::stable_sort).
  std::stable_sort(out.begin(), out.end(),
                   [](const FuzzyMatch& a, const FuzzyMatch& b) { return a.score > b.score; });
  return out;
}

}  // namespace prism::config
