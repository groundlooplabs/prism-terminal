// SPDX-License-Identifier: MIT
// Deterministic smoke-fuzz test: drives the same harness libFuzzer uses with
// pseudo-random byte streams (runs under ASan in CI).
#include <catch2/catch.hpp>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

TEST_CASE("fuzz harness: random byte streams do not crash or violate invariants", "[fuzz]") {
  std::mt19937 rng(0xC0FFEE);
  std::uniform_int_distribution<int> byte_dist(0, 255);
  std::uniform_int_distribution<int> len_dist(0, 300);

  // Hand-picked edge seeds: escapes, OSC, UTF-8, resize flag, DCS.
  const std::vector<std::string> seeds = {
      "\x01\x14\x03\x1b[31mhello\x1b[0m\r\nworld",
      "\x03\x08\x01\x1b]0;title\x07\x1b[?1049h\x1b[2J\x1b[Halt\x1b[?1049l",
      "\x04\x0a\x01\x1b[4:3;38:2::1:2:3mX\x1bP>|payload\x1b\\",
      "\x02\x05\x03\xe4\xb8\xad\xf0\x9f\x98\x80\xcc\x81\x1b[999;999H",
      "\x03\x05\x03\x1b[?1006h\x1b[?2004h\x1b[>4;2m\x1b[c\x1b[>q\x1b[6n",
  };
  for (const auto& seed : seeds) {
    REQUIRE(LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(seed.data()),
                                   seed.size()) == 0);
  }

  for (int iter = 0; iter < 3000; ++iter) {
    const int len = len_dist(rng);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(len));
    // Mix fully random bytes with ASCII-heavy escape fuzz.
    const bool ascii_fuzz = (iter % 2) == 0;
    for (int i = 0; i < len; ++i) {
      if (ascii_fuzz && (rng() % 3) != 0) {
        static const char alphabet[] =
            "abc \x1b[;:?0123456789mHJKhlABCDersu\x07\x1b\\]5240138Pq";
        buf[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>(alphabet[rng() % (sizeof(alphabet) - 1)]);
      } else {
        buf[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(byte_dist(rng));
      }
    }
    REQUIRE(LLVMFuzzerTestOneInput(buf.data(), buf.size()) == 0);
  }
}
