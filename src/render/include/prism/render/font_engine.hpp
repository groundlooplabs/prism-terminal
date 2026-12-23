// SPDX-License-Identifier: MIT
// Prism render — FreeType rasterization + HarfBuzz shaping + fontconfig
// fallback (PLAN.md T2.2). Pure C++/C libraries, no Qt.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "prism/render/glyph_atlas.hpp"

namespace prism::render {

struct FontOptions {
  /// Fontconfig family name (e.g. "DejaVu Sans Mono", "JetBrainsMono Nerd
  /// Font") or an absolute file path to a font file. Empty = "monospace".
  std::string family;
  /// Font size in points; pixel em size = pixel_size * dpi / 72.
  double pixel_size = 14.0;
  /// Resolution used to convert points to pixels (HiDPI: scale by DPR).
  double dpi = 96.0;
  /// Multiplier applied to the font's natural line height (ascent + descent).
  double line_height_scale = 1.0;
  /// Extra advance added after every shaped glyph (in pixels).
  double letter_spacing = 0.0;
  /// Enable OpenType ligatures (liga/clig/calt). Disabling passes the features
  /// with value 0 to HarfBuzz.
  bool ligatures = true;
  /// Horizontal subpixel position buckets (1 = integer positioning).
  int subpixel_divisions = 4;
};

struct FontMetrics {
  double cell_width = 0.0;           ///< integer-rounded monospace advance
  double cell_height = 0.0;          ///< integer line height
  double ascent = 0.0;               ///< cell top -> baseline (pixels)
  double descent = 0.0;              ///< baseline -> cell bottom (pixels, positive)
  double underline_offset = 0.0;     ///< baseline -> underline center (down, positive)
  double underline_thickness = 0.0;  ///< pixels
  double strikeout_offset = 0.0;     ///< baseline -> strikethrough (up, positive)
  double strikeout_thickness = 0.0;  ///< pixels
};

/// Rasterized glyph rectangle in the atlas. Returned by value.
struct GlyphInfo {
  int atlas_x = 0;
  int atlas_y = 0;
  int atlas_w = 0;
  int atlas_h = 0;
  int bearing_x = 0;  ///< bitmap left relative to pen origin
  int bearing_y = 0;  ///< bitmap top relative to baseline (up, positive)
  float advance = 0.0f;
  bool color = false;
  bool valid = false;
};

/// One positioned glyph produced by FontEngine::shape().
struct ShapedGlyph {
  std::uint32_t glyph_id = 0;
  /// Index into the engine's face table: 0 regular, 1 bold, 2 italic,
  /// 3 bold-italic, >= 4 fallback faces.
  int font_index = 0;
  /// Byte offset in the original UTF-8 input (HarfBuzz cluster value).
  std::uint32_t cluster = 0;
  float x_advance = 0.0f;
  float x_offset = 0.0f;
  float y_offset = 0.0f;  ///< positive up (HarfBuzz convention)
};

/// CPU glyph sheet produced by FontEngine::render_line().
struct GlyphSheet {
  int width = 0;
  int height = 0;
  /// Premultiplied RGBA8, row-major.
  std::vector<std::uint8_t> rgba;
};

class FontEngine {
 public:
  explicit FontEngine(const FontOptions& options);
  ~FontEngine();
  FontEngine(const FontEngine&) = delete;
  FontEngine& operator=(const FontEngine&) = delete;

  bool is_valid() const noexcept;
  const std::string& error() const noexcept;
  const FontMetrics& metrics() const noexcept;
  const FontOptions& options() const noexcept;
  const GlyphAtlas& atlas() const noexcept;
  /// Atlas generation observed when the engine last cleared due to overflow;
  /// callers compare atlas().generation() against their uploaded generation.
  int subpixel_divisions() const noexcept;

  /// Shape UTF-8 text. Uses HarfBuzz on the primary face when every code point
  /// is present there (enables ligatures/kerning); otherwise falls back to
  /// per-code-point shaping with fontconfig-discovered fallback faces.
  std::vector<ShapedGlyph> shape(std::string_view utf8, bool bold = false, bool italic = false);

  /// Rasterize glyph `glyph_id` from face `font_index` at subpixel bucket
  /// `subpixel_x` in [0, subpixel_divisions) into the atlas.
  GlyphInfo glyph(int font_index, std::uint32_t glyph_id, int subpixel_x = 0);

  /// Convenience: resolve a single code point (with fallback) and rasterize it.
  GlyphInfo glyph_for_codepoint(char32_t cp, int subpixel_x = 0, bool bold = false,
                                bool italic = false, std::uint32_t* glyph_id_out = nullptr,
                                int* font_index_out = nullptr);

  /// HarfBuzz/FreeType advance for a single glyph, in pixels.
  float glyph_advance(int font_index, std::uint32_t glyph_id);

  /// Render a single line of text into a CPU bitmap (for tests and golden
  /// glyph sheets). Not used by the live renderer.
  GlyphSheet render_line(std::string_view utf8, bool bold = false, bool italic = false);

  /// Number of loaded faces (4 primary variants + fallback faces).
  int face_count() const noexcept;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace prism::render
