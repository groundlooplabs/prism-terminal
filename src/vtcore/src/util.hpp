// SPDX-License-Identifier: MIT
// Internal helpers for vtcore (not installed as public API).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "prism/vtcore/color.hpp"

namespace prism::vtcore::detail {

/// Display width of a code point: 0 (combining/zero-width), 1, or 2 (wide).
/// Control characters return -1.
int codepoint_width(char32_t cp);

/// Decode base64 (whitespace tolerated). Returns nullopt on invalid input.
std::optional<std::string> base64_decode(std::string_view input);
std::string base64_encode(std::string_view input);

/// Percent-decode a URI path component (invalid escapes kept literally).
std::string percent_decode(std::string_view input);

/// Strip control characters (C0, DEL, C1) from a window title and cap its
/// length. Titles come from the remote side and end up in UI and logs.
std::string sanitize_title(std::string_view input);

/// True if `host` (an OSC 7 URI authority) is empty, "localhost" or this
/// machine's hostname.
bool is_local_host(std::string_view host);

/// Parse an X11 color spec: `rgb:r/g/b` (1-4 hex digits each), `#rgb`,
/// `#rrggbb`, `#rrrgggbbb`, `#rrrrggggbbbb`. Returns nullopt if invalid.
std::optional<Rgb> parse_color_spec(std::string_view spec);

/// Format as `rgb:rrrr/gggg/bbbb` (the X11/OSC 4/10/11/12 reply form).
std::string format_osc_rgb(Rgb c);
/// Format as `#rrggbb` for shell theme files.
std::string format_hex(Rgb c);

}  // namespace prism::vtcore::detail
