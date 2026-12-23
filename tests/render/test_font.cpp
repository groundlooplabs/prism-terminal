// SPDX-License-Identifier: MIT
// Font engine + glyph atlas tests (T2.2).
#include <catch2/catch.hpp>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "prism/render/font_engine.hpp"
#include "prism/render/glyph_atlas.hpp"

using namespace prism::render;

namespace {

std::string test_font(const char* name) { return std::string(PRISM_TEST_FONT_DIR) + "/" + name; }

FontOptions dejavu_options(double pixel_size = 16.0) {
  FontOptions o;
  o.family = test_font("DejaVuSansMono.ttf");
  o.pixel_size = pixel_size;
  o.dpi = 72.0;
  o.subpixel_divisions = 4;
  return o;
}

}  // namespace

TEST_CASE("GlyphAtlas: shelf packing, padding, clear, write", "[font][atlas]") {
  GlyphAtlas atlas(16, 16, 1);
  REQUIRE(atlas.width() == 16);
  REQUIRE(atlas.height() == 16);
  REQUIRE(atlas.generation() == 0);

  int x = -1;
  int y = -1;
  REQUIRE(atlas.allocate(5, 4, x, y));
  REQUIRE(x == 0);
  REQUIRE(y == 0);
  REQUIRE(atlas.allocate(5, 4, x, y));
  REQUIRE(x == 6);  // 5 + padding 1
  REQUIRE(y == 0);
  // Next doesn't fit (6 + 5 + 1 > 16): new shelf.
  REQUIRE(atlas.allocate(10, 3, x, y));
  REQUIRE(x == 0);
  REQUIRE(y == 5);  // previous shelf height 4 + padding 1
  REQUIRE(atlas.used_height() == 8);

  // Too tall/wide or out of space.
  REQUIRE_FALSE(atlas.allocate(17, 1, x, y));
  REQUIRE_FALSE(atlas.allocate(100, 100, x, y));

  // Zero-size allocations succeed without consuming space.
  REQUIRE(atlas.allocate(0, 0, x, y));
  REQUIRE(x == 0);
  REQUIRE(y == 0);

  // Fill until full: 16x16 atlas with 1px padding fits three 4-row shelves.
  GlyphAtlas small(10, 10, 1);
  int count = 0;
  while (small.allocate(4, 4, x, y)) ++count;
  REQUIRE(count == 4);  // two shelves of two 4x4 cells: y=0 and y=5

  // Write and read back pixels.
  std::vector<std::uint8_t> rgba(2 * 2 * 4);
  for (int i = 0; i < 16; ++i) rgba[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i + 1);
  GlyphAtlas target(8, 8, 0);
  REQUIRE(target.is_dirty());  // fresh atlas needs an initial upload
  target.write(2, 3, 2, 2, rgba.data());
  REQUIRE(target.is_dirty());
  target.clear_dirty();
  REQUIRE_FALSE(target.is_dirty());
  target.write(2, 3, 2, 2, rgba.data());
  REQUIRE(target.is_dirty());  // writes after upload must re-dirty it
  const std::uint8_t* px = target.pixels();
  const std::size_t off = (3u * 8u + 2u) * 4u;
  REQUIRE(px[off] == 1);
  REQUIRE(px[(4u * 8u + 3u) * 4u + 3u] == 16);
  // Out-of-bounds writes are ignored.
  target.write(7, 7, 2, 2, rgba.data());

  const auto gen = target.generation();
  target.clear();
  REQUIRE(target.generation() == gen + 1);
  REQUIRE(target.used_height() == 0);
  REQUIRE(target.pixels()[off] == 0);
  // Packer reset.
  REQUIRE(target.allocate(8, 8, x, y));
  REQUIRE(x == 0);
  REQUIRE(y == 0);
}

TEST_CASE("FontEngine: load bundled font and compute metrics", "[font]") {
  FontEngine engine(dejavu_options(16.0));
  REQUIRE(engine.is_valid());
  REQUIRE(engine.error().empty());
  const FontMetrics& m = engine.metrics();
  REQUIRE(m.cell_width >= 8.0);
  REQUIRE(m.cell_width <= 12.0);
  REQUIRE(m.cell_height >= 16.0);
  REQUIRE(m.ascent > 0.0);
  REQUIRE(m.descent >= 0.0);
  REQUIRE(m.ascent + m.descent == Approx(m.cell_height));
  REQUIRE(m.underline_thickness >= 1.0);
  REQUIRE(m.underline_offset >= 1.0);
  REQUIRE(m.strikeout_offset > 0.0);
  REQUIRE(engine.subpixel_divisions() == 4);
  REQUIRE(engine.face_count() == 4);
  REQUIRE(engine.atlas().generation() == 0);

  // DPI scaling doubles pixel metrics when doubling dpi and point size.
  FontOptions big = dejavu_options(32.0);
  FontEngine engine_big(big);
  REQUIRE(engine_big.is_valid());
  REQUIRE(engine_big.metrics().cell_width > m.cell_width * 1.5);
  REQUIRE(engine_big.metrics().cell_height > m.cell_height * 1.5);
}

TEST_CASE("FontEngine: fontconfig family lookup and invalid font handling", "[font]") {
  FontOptions o;
  o.family = "DejaVu Sans Mono";
  o.pixel_size = 14.0;
  o.dpi = 72.0;
  FontEngine engine(o);
  REQUIRE(engine.is_valid());
  REQUIRE(engine.metrics().cell_width >= 1.0);

  FontOptions bad;
  bad.family = "/nonexistent/font.ttf";
  FontEngine bad_engine(bad);
  REQUIRE_FALSE(bad_engine.is_valid());
  REQUIRE_FALSE(bad_engine.error().empty());

  FontOptions zero = dejavu_options(0.0);
  FontEngine zero_engine(zero);
  REQUIRE_FALSE(zero_engine.is_valid());
}

TEST_CASE("FontEngine: rasterization into atlas, caching and subpixel buckets", "[font][atlas]") {
  FontEngine engine(dejavu_options(16.0));
  REQUIRE(engine.is_valid());

  std::uint32_t gid_a = 0;
  std::uint32_t gid_b = 0;
  std::uint32_t gid_space = 0;
  int fi = -1;
  const GlyphInfo a = engine.glyph_for_codepoint(U'A', 0, false, false, &gid_a, &fi);
  REQUIRE(a.valid);
  REQUIRE(a.atlas_w > 0);
  REQUIRE(a.atlas_h > 0);
  REQUIRE(a.advance > 5.0f);
  REQUIRE(gid_a != 0);
  REQUIRE(fi == 0);
  REQUIRE(a.atlas_x + a.atlas_w <= engine.atlas().width());
  REQUIRE(a.atlas_y + a.atlas_h <= engine.atlas().height());

  // Atlas contains non-zero coverage.
  bool any = false;
  const auto* px = engine.atlas().pixels();
  for (int row = 0; row < a.atlas_h && !any; ++row) {
    for (int col = 0; col < a.atlas_w; ++col) {
      const std::size_t off = (static_cast<std::size_t>(a.atlas_y + row) * engine.atlas().width() +
                               static_cast<std::size_t>(a.atlas_x + col)) *
                              4;
      if (px[off + 3] != 0) {
        any = true;
        break;
      }
    }
  }
  REQUIRE(any);

  // Cached: same result on repeat call without adding atlas rows.
  const int height_before = engine.atlas().used_height();
  const GlyphInfo a2 = engine.glyph_for_codepoint(U'A', 0, false, false, &gid_b, &fi);
  REQUIRE(a2.atlas_x == a.atlas_x);
  REQUIRE(a2.atlas_y == a.atlas_y);
  REQUIRE(engine.atlas().used_height() == height_before);

  // Space has no bitmap but valid metrics.
  const GlyphInfo sp = engine.glyph_for_codepoint(U' ', 0, false, false, &gid_space, &fi);
  REQUIRE(sp.valid);
  REQUIRE(sp.atlas_w == 0);
  REQUIRE(sp.atlas_h == 0);
  REQUIRE(sp.advance > 0.0f);

  // Subpixel buckets produce valid, distinct entries.
  const GlyphInfo a_sub1 = engine.glyph(fi, gid_a, 1);
  const GlyphInfo a_sub3 = engine.glyph(fi, gid_a, 3);
  REQUIRE(a_sub1.valid);
  REQUIRE(a_sub3.valid);
  // Subpixel offset shifts the bitmap horizontally for at least one bucket.
  REQUIRE((a_sub1.atlas_x != a.atlas_x || a_sub1.bearing_x != a.bearing_x ||
           a_sub3.atlas_x != a.atlas_x || a_sub3.bearing_x != a.bearing_x));

  // Out-of-range glyph returns invalid without crashing.
  const GlyphInfo bad = engine.glyph(99, 12345, 0);
  REQUIRE_FALSE(bad.valid);
}

TEST_CASE("FontEngine: HarfBuzz shaping clusters and advances", "[font][shape]") {
  FontEngine engine(dejavu_options(16.0));
  REQUIRE(engine.is_valid());

  const auto shaped = engine.shape("Hello");
  REQUIRE(shaped.size() == 5);
  float sum = 0.0f;
  for (std::size_t i = 0; i < shaped.size(); ++i) {
    REQUIRE(shaped[i].font_index == 0);
    REQUIRE(shaped[i].glyph_id != 0);
    REQUIRE(shaped[i].cluster == static_cast<std::uint32_t>(i));
    REQUIRE(shaped[i].x_advance > 0.0f);
    sum += shaped[i].x_advance;
  }
  const FontMetrics& m = engine.metrics();
  REQUIRE(sum == Approx(5.0f * static_cast<float>(m.cell_width)).margin(2.5f));

  // Bold/italic variants use their own face indices.
  const auto bold = engine.shape("Hi", true, false);
  REQUIRE(bold.size() == 2);
  REQUIRE(bold[0].font_index == 1);
  const auto italic = engine.shape("Hi", false, true);
  REQUIRE(italic.size() == 2);
  REQUIRE(italic[0].font_index == 2);
  const auto bold_italic = engine.shape("Hi", true, true);
  REQUIRE(bold_italic[0].font_index == 3);

  // Empty input.
  REQUIRE(engine.shape("").empty());

  // Multi-byte clusters map to byte offsets.
  const auto mixed = engine.shape("aé中");
  REQUIRE(mixed.size() == 3);
  REQUIRE(mixed[0].cluster == 0);
  REQUIRE(mixed[1].cluster == 1);  // é starts at byte 1
  REQUIRE(mixed[2].cluster == 3);  // 中 starts at byte 3

  // Ligature feature toggle: both modes shape without errors.
  FontOptions lig_on = dejavu_options(16.0);
  lig_on.ligatures = true;
  FontOptions lig_off = dejavu_options(16.0);
  lig_off.ligatures = false;
  FontEngine on(lig_on);
  FontEngine off(lig_off);
  const auto s_on = on.shape("fi fl ->");
  const auto s_off = off.shape("fi fl ->");
  REQUIRE(!s_on.empty());
  REQUIRE(!s_off.empty());
  REQUIRE(s_off.size() <= s_on.size());
}

TEST_CASE("FontEngine: fallback faces for missing code points", "[font][fallback]") {
  FontEngine engine(dejavu_options(16.0));
  REQUIRE(engine.is_valid());

  // DejaVu Sans Mono has no CJK glyph for U+4E2D; fontconfig should find a
  // fallback if one is installed on the machine.
  const auto shaped = engine.shape("A中B");
  REQUIRE(shaped.size() >= 3);
  REQUIRE(shaped.front().font_index == 0);
  REQUIRE(shaped.back().font_index == 0);
  const auto& mid = shaped[1];
  if (mid.font_index >= 4 && mid.glyph_id != 0) {
    // Fallback face loaded and used; glyph rasterizes into the atlas.
    const GlyphInfo info = engine.glyph(mid.font_index, mid.glyph_id, 0);
    REQUIRE(info.valid);
    REQUIRE(info.advance > 0.0f);
    REQUIRE(engine.face_count() >= 5);
    // Same fallback face is reused (no duplicate faces appended).
    const int faces = engine.face_count();
    (void)engine.glyph_for_codepoint(U'\u4E2D');
    (void)engine.shape("中");
    REQUIRE(engine.face_count() == faces);
  } else {
    // No CJK font on this machine: missing glyph falls back to .notdef.
    REQUIRE(mid.font_index == 0);
    WARN("No CJK fallback font installed; fallback glyph rasterization skipped");
  }
}

TEST_CASE("FontEngine: render_line glyph sheet", "[font][sheet]") {
  FontEngine engine(dejavu_options(16.0));
  REQUIRE(engine.is_valid());
  const GlyphSheet sheet = engine.render_line("Hello, Prism!");
  REQUIRE(sheet.width > 60);
  REQUIRE(sheet.height == static_cast<int>(engine.metrics().cell_height));
  REQUIRE(sheet.rgba.size() == static_cast<std::size_t>(sheet.width) * sheet.height * 4);
  std::uint64_t alpha_sum = 0;
  for (std::size_t i = 3; i < sheet.rgba.size(); i += 4) alpha_sum += sheet.rgba[i];
  REQUIRE(alpha_sum > 1000);
  // Premultiplied invariant: color channels never exceed alpha.
  for (std::size_t i = 0; i < sheet.rgba.size(); i += 4) {
    REQUIRE(sheet.rgba[i + 0] <= sheet.rgba[i + 3]);
    REQUIRE(sheet.rgba[i + 1] <= sheet.rgba[i + 3]);
    REQUIRE(sheet.rgba[i + 2] <= sheet.rgba[i + 3]);
  }
  // Empty string still yields a valid (blank) sheet.
  const GlyphSheet empty = engine.render_line("");
  REQUIRE(empty.height == sheet.height);
  std::uint64_t empty_alpha = 0;
  for (std::size_t i = 3; i < empty.rgba.size(); i += 4) empty_alpha += empty.rgba[i];
  REQUIRE(empty_alpha == 0);
}

TEST_CASE("FontEngine: golden glyph sheet", "[font][golden]") {
  FontEngine engine(dejavu_options(16.0));
  REQUIRE(engine.is_valid());
  const GlyphSheet sheet = engine.render_line("Hello, Prism! 0123");
  REQUIRE(sheet.width > 0);
  REQUIRE(sheet.height > 0);

  // Composite premultiplied RGBA over the default terminal background.
  const int bg_r = 0x12, bg_g = 0x12, bg_b = 0x16;
  std::vector<std::uint8_t> rgb(static_cast<std::size_t>(sheet.width) * sheet.height * 3);
  for (std::size_t i = 0, p = 0; i < static_cast<std::size_t>(sheet.width) * sheet.height;
       ++i, p += 4) {
    const int a = sheet.rgba[p + 3];
    const int r = sheet.rgba[p + 0] + bg_r * (255 - a) / 255;
    const int g = sheet.rgba[p + 1] + bg_g * (255 - a) / 255;
    const int b = sheet.rgba[p + 2] + bg_b * (255 - a) / 255;
    rgb[i * 3 + 0] = static_cast<std::uint8_t>(std::min(r, 255));
    rgb[i * 3 + 1] = static_cast<std::uint8_t>(std::min(g, 255));
    rgb[i * 3 + 2] = static_cast<std::uint8_t>(std::min(b, 255));
  }

  const std::string path = std::string(PRISM_TEST_GOLDEN_DIR) + "/glyph_sheet.ppm";
  const bool update = std::getenv("PRISM_UPDATE_GOLDEN") != nullptr &&
                      std::string(std::getenv("PRISM_UPDATE_GOLDEN")) == "1";
  if (update) {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.good());
    out << "P6\n" << sheet.width << " " << sheet.height << "\n255\n";
    out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    out.close();
    WARN("Updated golden glyph sheet: " << path);
    return;
  }

  std::ifstream in(path, std::ios::binary);
  if (!in.good()) {
    FAIL("Missing golden glyph sheet: " << path << " (run with PRISM_UPDATE_GOLDEN=1 to create)");
  }
  std::string magic;
  int w = 0, h = 0, maxv = 0;
  in >> magic >> w >> h >> maxv;
  REQUIRE(magic == "P6");
  REQUIRE(maxv == 255);
  REQUIRE(w == sheet.width);
  REQUIRE(h == sheet.height);
  in.get();  // single whitespace after header
  std::vector<std::uint8_t> golden(static_cast<std::size_t>(w) * h * 3);
  in.read(reinterpret_cast<char*>(golden.data()), static_cast<std::streamsize>(golden.size()));
  REQUIRE(in.gcount() == static_cast<std::streamsize>(golden.size()));

  double sum_abs = 0.0;
  std::size_t differing = 0;
  for (std::size_t i = 0; i < rgb.size(); ++i) {
    const int d = std::abs(static_cast<int>(rgb[i]) - static_cast<int>(golden[i]));
    sum_abs += d;
    if (d > 24) ++differing;
  }
  const double mean_abs = sum_abs / static_cast<double>(rgb.size());
  // Pixel tolerance: smooth antialiasing across FreeType builds may differ
  // slightly; allow a small mean error and few strongly differing pixels.
  INFO("mean_abs_diff=" << mean_abs << " differing_pixels=" << differing);
  REQUIRE(mean_abs < 2.5);
  REQUIRE(differing < rgb.size() / 200);
}
