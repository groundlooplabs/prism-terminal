// SPDX-License-Identifier: MIT
#include "prism/vtcore/scrollback.hpp"

#include <stdexcept>

namespace prism::vtcore {

Scrollback::Scrollback(std::size_t capacity) : capacity_(capacity) {
  ring_.resize(capacity_);
}

void Scrollback::set_capacity(std::size_t capacity) {
  if (capacity == capacity_) return;
  std::vector<Row> old;
  old.reserve(size_);
  for (std::size_t i = 0; i < size_; ++i) old.push_back(at(i));
  capacity_ = capacity;
  ring_.assign(capacity_, Row{});
  head_ = 0;
  size_ = 0;
  // Drop oldest rows if the history no longer fits; keep the newest.
  const std::size_t skip = old.size() > capacity_ ? old.size() - capacity_ : 0;
  first_line_ += skip;
  for (std::size_t i = skip; i < old.size(); ++i) push(std::move(old[i]));
}

void Scrollback::push(Row row) {
  row.dirty = true;
  if (capacity_ == 0) {
    ++first_line_;
    return;
  }
  if (size_ < capacity_) {
    const std::size_t tail = (head_ + size_) % capacity_;
    ring_[tail] = std::move(row);
    ++size_;
  } else {
    ring_[head_] = std::move(row);
    head_ = (head_ + 1) % capacity_;
    ++first_line_;
  }
}

Row Scrollback::pop_back() {
  if (size_ == 0) return Row{};
  Row out = std::move(ring_[(head_ + size_ - 1) % capacity_]);
  ring_[(head_ + size_ - 1) % capacity_] = Row{};
  --size_;
  return out;
}

void Scrollback::clear() {
  for (auto& r : ring_) r = Row{};
  first_line_ += size_;
  size_ = 0;
  head_ = 0;
}

const Row& Scrollback::at(std::size_t index) const {
  if (index >= size_) throw std::out_of_range("Scrollback::at");
  return ring_[(head_ + index) % capacity_];
}

const Row& Scrollback::newest() const {
  if (size_ == 0) throw std::out_of_range("Scrollback::newest");
  return at(size_ - 1);
}

const Row& Scrollback::from_end(std::size_t back) const {
  if (back >= size_) throw std::out_of_range("Scrollback::from_end");
  return at(size_ - 1 - back);
}

}  // namespace prism::vtcore
