// SPDX-License-Identifier: MIT
// Prism vtcore — scrollback ring buffer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "prism/vtcore/cell.hpp"

namespace prism::vtcore {

/// Fixed-capacity ring buffer of rows that scrolled off the top of the
/// primary screen. Index 0 is the oldest retained line.
///
/// Line addressing stays stable across trims via `first_line()`: the newest
/// line has absolute index `first_line() + size() - 1`.
class Scrollback {
 public:
  explicit Scrollback(std::size_t capacity = 10000);

  void set_capacity(std::size_t capacity);
  std::size_t capacity() const noexcept { return capacity_; }
  std::size_t size() const noexcept { return size_; }
  bool empty() const noexcept { return size_ == 0; }

  /// Append a row (moved). Overwrites the oldest row when full.
  void push(Row row);
  /// Remove and return the newest row (used to grow the screen upward).
  Row pop_back();
  void clear();

  /// 0 = oldest retained line.
  const Row& at(std::size_t index) const;
  const Row& newest() const;
  /// `back == 0` is the newest row.
  const Row& from_end(std::size_t back) const;

  /// Absolute line number of the oldest retained row (monotonically grows
  /// as rows are trimmed/overwritten).
  std::uint64_t first_line() const noexcept { return first_line_; }
  /// Absolute line number of the newest retained row, or `first_line()` when
  /// empty.
  std::uint64_t last_line() const noexcept { return first_line_ + size_ - 1; }

 private:
  void trim_to_capacity();

  std::vector<Row> ring_;
  std::size_t capacity_ = 0;
  std::size_t head_ = 0;  ///< index in ring_ of the oldest row
  std::size_t size_ = 0;
  std::uint64_t first_line_ = 0;
};

}  // namespace prism::vtcore
