// SPDX-License-Identifier: MIT
// libFuzzer harness for prism::vtcore::Terminal (T1.7).
//
// Build with clang:
//   cmake -B build/fuzz -DCMAKE_CXX_COMPILER=clang++ -DPRISM_BUILD_FUZZERS=ON
//   cmake --build build/fuzz --target prism_fuzz_feed
//   ./build/fuzz/bin/prism_fuzz_feed -max_total_time=600
//
// Without libFuzzer, compile with -DPRISM_FUZZ_STANDALONE to get a file/stdin
// driver (also linked into the Catch2 smoke test).
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "prism/vtcore/terminal.hpp"

namespace {

using namespace prism::vtcore;

void check_chunk_invariance(const std::vector<std::uint8_t>& payload, int rows, int cols,
                            const std::vector<std::uint8_t>& chunk_sizes) {
  Terminal whole(Terminal::Options{rows, cols, 100});
  whole.feed(std::span<const std::byte>(reinterpret_cast<const std::byte*>(payload.data()),
                                        payload.size()));

  Terminal chunked(Terminal::Options{rows, cols, 100});
  std::size_t pos = 0;
  std::size_t ci = 0;
  while (pos < payload.size()) {
    const std::size_t n = 1 + (chunk_sizes[ci % chunk_sizes.size()] % 23);
    ci++;
    chunked.feed(std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(payload.data()) + pos, std::min(n, payload.size() - pos)));
    pos += n;
  }

  const std::string a = whole.grid().text();
  const std::string b = chunked.grid().text();
  if (a != b) {
    __builtin_trap();  // chunking must never change the final grid
  }
  if (!(whole.cursor() == chunked.cursor()) || whole.title() != chunked.title() ||
      whole.modes().alt_screen != chunked.modes().alt_screen ||
      whole.scrollback().size() != chunked.scrollback().size()) {
    __builtin_trap();
  }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 6) return 0;
  const int rows = 1 + (data[0] % 40);
  const int cols = 1 + (data[1] % 100);
  const std::uint8_t flags = data[2];

  std::vector<std::uint8_t> payload(data + 4, data + size);
  std::vector<std::uint8_t> chunk_sizes(data + 3, data + 4);
  for (std::size_t i = 0; i + 1 < 8 && 4 + i < size; ++i) chunk_sizes.push_back(data[4 + i]);

  // 1) Chunk invariance: whole feed vs varied chunking must match exactly.
  check_chunk_invariance(payload, rows, cols, chunk_sizes);

  // 2) Exercise resize/reflow paths (grid geometry + cursor invariants).
  Terminal t(Terminal::Options{rows, cols, 100});
  t.feed(std::span<const std::byte>(reinterpret_cast<const std::byte*>(payload.data()),
                                    payload.size()));
  if ((flags & 1) != 0) {
    const int new_rows = 1 + (data[3] % 40);
    const int new_cols = 1 + (data[4] % 100);
    t.resize(new_rows, new_cols);
    if (t.rows() != new_rows || t.cols() != new_cols) __builtin_trap();
    if (t.cursor().row < 0 || t.cursor().row >= new_rows) __builtin_trap();
    if (t.cursor().col < 0 || t.cursor().col >= new_cols) __builtin_trap();
    if (t.grid().rows() != new_rows || t.grid().cols() != new_cols) __builtin_trap();
  }
  if ((flags & 2) != 0) {
    t.reset();
  }
  (void)t.take_dirty_rows();
  (void)t.grid().text();
  return 0;
}

#ifdef PRISM_FUZZ_STANDALONE
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv) {
  int rc = 0;
  auto run = [&](const std::vector<std::uint8_t>& bytes) {
    if (LLVMFuzzerTestOneInput(bytes.data(), bytes.size()) != 0) rc = 1;
  };
  if (argc > 1) {
    for (int i = 1; i < argc; ++i) {
      std::ifstream in(argv[i], std::ios::binary);
      if (!in) {
        std::perror(argv[i]);
        return 2;
      }
      run(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {}));
    }
  } else {
    run(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(std::cin), {}));
  }
  return rc;
}
#endif
