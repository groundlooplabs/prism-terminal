// SPDX-License-Identifier: MIT
#include "util.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>

namespace prism::vtcore::detail {

namespace {

struct Interval {
  char32_t first;
  char32_t last;
};

// Zero-width: combining marks, variation selectors, joiners, format chars.
// (A pragmatic subset of Unicode derived-combining-class tables — enough for
// daily terminal use; see PLAN.md non-goals for full grapheme clusters.)
constexpr Interval kZeroWidth[] = {
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD},   {0x05BF, 0x05BF},   {0x05C1, 0x05C2},
    {0x05C4, 0x05C5}, {0x05C7, 0x05C7}, {0x0600, 0x0605},   {0x0610, 0x061A},   {0x064B, 0x065F},
    {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DD, 0x06DD},   {0x06DF, 0x06E4},   {0x06E7, 0x06E8},
    {0x06EA, 0x06ED}, {0x070F, 0x070F}, {0x0711, 0x0711},   {0x0730, 0x074A},   {0x07A6, 0x07B0},
    {0x07EB, 0x07F3}, {0x0816, 0x0819}, {0x081B, 0x0823},   {0x0825, 0x0827},   {0x0829, 0x082D},
    {0x0859, 0x085B}, {0x0890, 0x0891}, {0x08D3, 0x08E1},   {0x08E2, 0x08E2},   {0x08E3, 0x0902},
    {0x093A, 0x093A}, {0x093C, 0x093C}, {0x0941, 0x0948},   {0x094D, 0x094D},   {0x0951, 0x0957},
    {0x0962, 0x0963}, {0x0981, 0x0981}, {0x09BC, 0x09BC},   {0x09C1, 0x09C4},   {0x09CD, 0x09CD},
    {0x09E2, 0x09E3}, {0x0A01, 0x0A02}, {0x0A3C, 0x0A3C},   {0x0A41, 0x0A51},   {0x0A70, 0x0A71},
    {0x0A75, 0x0A75}, {0x0A81, 0x0A82}, {0x0ABC, 0x0ABC},   {0x0AC1, 0x0AC8},   {0x0ACD, 0x0ACD},
    {0x0AE2, 0x0AE3}, {0x0B01, 0x0B01}, {0x0B3C, 0x0B3C},   {0x0B3F, 0x0B3F},   {0x0B41, 0x0B44},
    {0x0B4D, 0x0B4D}, {0x0B56, 0x0B56}, {0x0B62, 0x0B63},   {0x0B82, 0x0B82},   {0x0BC0, 0x0BC0},
    {0x0BCD, 0x0BCD}, {0x0C00, 0x0C00}, {0x0C3E, 0x0C40},   {0x0C46, 0x0C48},   {0x0C4A, 0x0C4D},
    {0x0C55, 0x0C56}, {0x0C62, 0x0C63}, {0x0C81, 0x0C81},   {0x0CBC, 0x0CBC},   {0x0CBF, 0x0CBF},
    {0x0CC6, 0x0CC6}, {0x0CCC, 0x0CCD}, {0x0CE2, 0x0CE3},   {0x0D00, 0x0D01},   {0x0D3B, 0x0D3C},
    {0x0D41, 0x0D44}, {0x0D4D, 0x0D4D}, {0x0D62, 0x0D63},   {0x0DCA, 0x0DCA},   {0x0DD2, 0x0DD6},
    {0x0E31, 0x0E31}, {0x1160, 0x11FF}, {0x1AB0, 0x1AFF},   {0x1DC0, 0x1DFF},   {0x200B, 0x200F},
    {0x202A, 0x202E}, {0x2060, 0x2064}, {0x2066, 0x206F},   {0x20D0, 0x20FF},   {0xFE00, 0xFE0F},
    {0xFE20, 0xFE2F}, {0xFEFF, 0xFEFF}, {0xE0001, 0xE007F}, {0xE0100, 0xE01EF},
};

// East Asian Wide / Fullwidth plus emoji presentation ranges (sorted).
constexpr Interval kWide[] = {
    {0x1100, 0x115F},   {0x231A, 0x231B},   {0x2329, 0x232A},   {0x23E9, 0x23EC},
    {0x23F0, 0x23F0},   {0x23F3, 0x23F3},   {0x25FD, 0x25FE},   {0x2614, 0x2615},
    {0x2648, 0x2653},   {0x267F, 0x267F},   {0x2693, 0x2693},   {0x26A1, 0x26A1},
    {0x26AA, 0x26AB},   {0x26BD, 0x26BE},   {0x26C4, 0x26C5},   {0x26CE, 0x26CE},
    {0x26D4, 0x26D4},   {0x26EA, 0x26EA},   {0x26F2, 0x26F3},   {0x26F5, 0x26F5},
    {0x26FA, 0x26FA},   {0x26FD, 0x26FD},   {0x2705, 0x2705},   {0x270A, 0x270B},
    {0x2728, 0x2728},   {0x274C, 0x274C},   {0x274E, 0x274E},   {0x2753, 0x2755},
    {0x2757, 0x2757},   {0x2795, 0x2797},   {0x27B0, 0x27B0},   {0x27BF, 0x27BF},
    {0x2B1B, 0x2B1C},   {0x2B50, 0x2B50},   {0x2B55, 0x2B55},   {0x2E80, 0x303E},
    {0x3041, 0x33FF},   {0x3400, 0x4DBF},   {0x4E00, 0x9FFF},   {0xA000, 0xA4CF},
    {0xA960, 0xA97F},   {0xAC00, 0xD7A3},   {0xF900, 0xFAFF},   {0xFE10, 0xFE19},
    {0xFE30, 0xFE6F},   {0xFF00, 0xFF60},   {0xFFE0, 0xFFE6},   {0x16FE0, 0x16FE4},
    {0x17000, 0x187F7}, {0x18800, 0x18CD5}, {0x1B000, 0x1B2FB}, {0x1F004, 0x1F004},
    {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A}, {0x1F200, 0x1F251},
    {0x1F300, 0x1F64F}, {0x1F680, 0x1F6FF}, {0x1F900, 0x1F9FF}, {0x1FA70, 0x1FAFF},
    {0x20000, 0x3FFFD},
};

template <std::size_t N>
bool in_intervals(const Interval (&table)[N], char32_t cp) {
  for (const auto& iv : table) {
    if (cp < iv.first) return false;
    if (cp <= iv.last) return true;
  }
  return false;
}

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::optional<std::uint8_t> parse_component(std::string_view s) {
  if (s.empty() || s.size() > 4) return std::nullopt;
  std::uint32_t v = 0;
  for (char c : s) {
    const int d = hex_digit(c);
    if (d < 0) return std::nullopt;
    v = (v << 4) | static_cast<std::uint32_t>(d);
  }
  // Scale 1/3/4 hex digits to 8 bits (2 digits already are).
  if (s.size() == 1) v = v * 0x11;
  else if (s.size() == 3) v = (v * 255 + 0x7FF) / 0xFFF;
  else if (s.size() == 4) v = v >> 8;
  return static_cast<std::uint8_t>(v);
}

}  // namespace

int codepoint_width(char32_t cp) {
  if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return -1;
  if (cp < 0x300) return 1;
  if (in_intervals(kZeroWidth, cp)) return 0;
  if (in_intervals(kWide, cp)) return 2;
  return 1;
}

std::optional<std::string> base64_decode(std::string_view input) {
  static constexpr std::array<std::int8_t, 256> kTable = [] {
    std::array<std::int8_t, 256> t{};
    t.fill(-1);
    const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i)
      t[static_cast<unsigned char>(alphabet[i])] = static_cast<std::int8_t>(i);
    return t;
  }();

  std::string out;
  out.reserve(input.size() / 4 * 3);
  std::uint32_t acc = 0;
  int bits = 0;
  for (char ch : input) {
    const auto c = static_cast<unsigned char>(ch);
    if (c == '=') break;
    if (std::isspace(c) != 0) continue;
    const int v = kTable[c];
    if (v < 0) return std::nullopt;
    acc = (acc << 6) | static_cast<std::uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<char>((acc >> bits) & 0xFF));
    }
  }
  return out;
}

std::string base64_encode(std::string_view input) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((input.size() + 2) / 3) * 4);
  std::size_t i = 0;
  while (i + 3 <= input.size()) {
    const auto a = static_cast<unsigned char>(input[i]);
    const auto b = static_cast<unsigned char>(input[i + 1]);
    const auto c = static_cast<unsigned char>(input[i + 2]);
    out.push_back(kAlphabet[a >> 2]);
    out.push_back(kAlphabet[((a & 3) << 4) | (b >> 4)]);
    out.push_back(kAlphabet[((b & 15) << 2) | (c >> 6)]);
    out.push_back(kAlphabet[c & 63]);
    i += 3;
  }
  const std::size_t rem = input.size() - i;
  if (rem == 1) {
    const auto a = static_cast<unsigned char>(input[i]);
    out.push_back(kAlphabet[a >> 2]);
    out.push_back(kAlphabet[(a & 3) << 4]);
    out.push_back('=');
    out.push_back('=');
  } else if (rem == 2) {
    const auto a = static_cast<unsigned char>(input[i]);
    const auto b = static_cast<unsigned char>(input[i + 1]);
    out.push_back(kAlphabet[a >> 2]);
    out.push_back(kAlphabet[((a & 3) << 4) | (b >> 4)]);
    out.push_back(kAlphabet[(b & 15) << 2]);
    out.push_back('=');
  }
  return out;
}

std::string sanitize_title(std::string_view input) {
  constexpr std::size_t kMaxTitleBytes = 512;
  std::string out;
  out.reserve(std::min(input.size(), kMaxTitleBytes));
  for (std::size_t i = 0; i < input.size() && out.size() < kMaxTitleBytes; ++i) {
    const auto c = static_cast<unsigned char>(input[i]);
    if (c < 0x20 || c == 0x7f) continue;
    // C1 controls are encoded as 0xC2 0x80..0x9F in UTF-8.
    if (c == 0xC2 && i + 1 < input.size() && static_cast<unsigned char>(input[i + 1]) >= 0x80 &&
        static_cast<unsigned char>(input[i + 1]) <= 0x9F) {
      ++i;
      continue;
    }
    out.push_back(static_cast<char>(c));
  }
  // If we hit the cap, drop a possibly truncated trailing UTF-8 sequence.
  if (out.size() >= kMaxTitleBytes) {
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
    if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
  }
  return out;
}

bool is_local_host(std::string_view host) {
  if (host.empty() || host == "localhost") return true;
  char name[256] = {};
  if (::gethostname(name, sizeof(name) - 1) != 0) return false;
  return host == name;
}

std::string percent_decode(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (std::size_t i = 0; i < input.size(); ++i) {
    if (input[i] == '%' && i + 2 < input.size()) {
      const int hi = hex_digit(input[i + 1]);
      const int lo = hex_digit(input[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(input[i]);
  }
  return out;
}

std::optional<Rgb> parse_color_spec(std::string_view spec) {
  if (spec.size() > 4 && spec.substr(0, 4) == "rgb:") {
    const auto rest = spec.substr(4);
    const auto p1 = rest.find('/');
    if (p1 == std::string_view::npos) return std::nullopt;
    const auto p2 = rest.find('/', p1 + 1);
    if (p2 == std::string_view::npos) return std::nullopt;
    if (rest.find('/', p2 + 1) != std::string_view::npos) return std::nullopt;
    const auto r = parse_component(rest.substr(0, p1));
    const auto g = parse_component(rest.substr(p1 + 1, p2 - p1 - 1));
    const auto b = parse_component(rest.substr(p2 + 1));
    if (!r || !g || !b) return std::nullopt;
    return Rgb{*r, *g, *b};
  }
  if (!spec.empty() && spec[0] == '#') {
    const auto hex = spec.substr(1);
    if (hex.size() % 3 != 0 || hex.size() == 0 || hex.size() > 12) return std::nullopt;
    const auto n = hex.size() / 3;
    const auto r = parse_component(hex.substr(0, n));
    const auto g = parse_component(hex.substr(n, n));
    const auto b = parse_component(hex.substr(2 * n, n));
    if (!r || !g || !b) return std::nullopt;
    return Rgb{*r, *g, *b};
  }
  return std::nullopt;
}

std::string format_osc_rgb(Rgb c) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "rgb:";
  for (std::uint8_t v : {c.r, c.g, c.b}) {
    if (!out.empty() && out.size() > 4) out.push_back('/');
    const std::uint16_t w = static_cast<std::uint16_t>(v) * 0x101u;
    for (int shift = 12; shift >= 0; shift -= 4) {
      out.push_back(kHex[(w >> shift) & 0xF]);
    }
  }
  return out;
}

std::string format_hex(Rgb c) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "#";
  for (std::uint8_t v : {c.r, c.g, c.b}) {
    out.push_back(kHex[v >> 4]);
    out.push_back(kHex[v & 0xF]);
  }
  return out;
}

}  // namespace prism::vtcore::detail
