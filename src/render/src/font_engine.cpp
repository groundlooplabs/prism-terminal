// SPDX-License-Identifier: MIT
#include "prism/render/font_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include <hb-ft.h>
#include <hb.h>

namespace prism::render {

namespace {

struct Face {
  FT_Face ft = nullptr;
  hb_font_t* hb = nullptr;
  std::string file;
  int index = 0;
  bool has_hb = false;
};

std::uint32_t next_codepoint(std::string_view s, std::size_t& i) {
  const auto b0 = static_cast<unsigned char>(s[i]);
  if (b0 < 0x80) {
    ++i;
    return b0;
  }
  int extra = 0;
  std::uint32_t cp = 0;
  if ((b0 & 0xE0) == 0xC0) {
    extra = 1;
    cp = b0 & 0x1F;
  } else if ((b0 & 0xF0) == 0xE0) {
    extra = 2;
    cp = b0 & 0x0F;
  } else if ((b0 & 0xF8) == 0xF0) {
    extra = 3;
    cp = b0 & 0x07;
  } else {
    ++i;
    return 0xFFFD;
  }
  if (i + static_cast<std::size_t>(extra) >= s.size()) {
    i = s.size();
    return 0xFFFD;
  }
  for (int k = 1; k <= extra; ++k) {
    const auto b = static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]);
    if ((b & 0xC0) != 0x80) {
      i += static_cast<std::size_t>(k);
      return 0xFFFD;
    }
    cp = (cp << 6) | (b & 0x3F);
  }
  i += static_cast<std::size_t>(extra) + 1;
  return cp;
}

const char* kStyleNames[4] = {"Regular", "Bold", "Italic", "Bold Italic"};

}  // namespace

struct FontEngine::Impl {
  FontOptions opts;
  std::string error;
  bool valid = false;
  FT_Library lib = nullptr;
  std::vector<std::unique_ptr<Face>> faces;
  GlyphAtlas atlas{1024, 1024, 1};
  FontMetrics metrics;
  std::unordered_map<std::uint64_t, GlyphInfo> glyph_cache;
  std::unordered_map<std::uint64_t, int> fallback_cache;

  int divisions() const { return std::max(1, opts.subpixel_divisions); }
  int variant(bool bold, bool italic) const {
    return (bold ? 1 : 0) | (italic ? 2 : 0);
  }

  void set_error(const std::string& msg) {
    if (error.empty()) error = msg;
  }

  bool fontconfig_match(const std::string& description, std::string& file, int& index) {
    FcPattern* pat = FcNameParse(reinterpret_cast<const FcChar8*>(description.c_str()));
    if (pat == nullptr) return false;
    FcConfigSubstitute(nullptr, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult result = FcResultNoMatch;
    FcPattern* match = FcFontMatch(nullptr, pat, &result);
    bool ok = false;
    if (match != nullptr) {
      FcChar8* path = nullptr;
      if (FcPatternGetString(match, FC_FILE, 0, &path) == FcResultMatch && path != nullptr) {
        file = reinterpret_cast<const char*>(path);
        int idx = 0;
        if (FcPatternGetInteger(match, FC_INDEX, 0, &idx) != FcResultMatch) idx = 0;
        index = idx;
        ok = true;
      }
      FcPatternDestroy(match);
    }
    FcPatternDestroy(pat);
    return ok;
  }

  std::unique_ptr<Face> open_face(const std::string& file, int index) {
    auto face = std::make_unique<Face>();
    face->file = file;
    face->index = index;
    if (FT_New_Face(lib, file.c_str(), index, &face->ft) != 0) {
      set_error("failed to open font face: " + file);
      return nullptr;
    }
    const auto char_height = static_cast<FT_F26Dot6>(std::llround(opts.pixel_size * 64.0));
    const auto dpi = static_cast<FT_UInt>(std::max(1.0, std::round(opts.dpi)));
    FT_Error err = FT_Set_Char_Size(face->ft, 0, char_height, dpi, dpi);
    if (err != 0) {
      // Bitmap-only fonts (e.g. color emoji) require selecting a fixed strike.
      err = FT_Select_Size(face->ft, 0);
      if (err != 0) {
        set_error("failed to set font size for: " + file);
        FT_Done_Face(face->ft);
        face->ft = nullptr;
        return nullptr;
      }
    }
    face->hb = hb_ft_font_create_referenced(face->ft);
    if (face->hb != nullptr) {
      face->has_hb = true;
      const double em_px = opts.pixel_size * opts.dpi / 72.0;
      const int scale = static_cast<int>(std::llround(em_px * 64.0));
      hb_font_set_scale(face->hb, scale, scale);
    }
    return face;
  }

  bool load_primary_faces() {
    if (!opts.family.empty() && opts.family.find('/') != std::string::npos) {
      // Direct file path: use the file for all four styles.
      for (int v = 0; v < 4; ++v) {
        auto face = open_face(opts.family, 0);
        if (face == nullptr) return false;
        faces.push_back(std::move(face));
      }
      return true;
    }
    const std::string family = opts.family.empty() ? "monospace" : opts.family;
    for (int v = 0; v < 4; ++v) {
      std::string file;
      int index = 0;
      const std::string desc = family + ":style=" + kStyleNames[v];
      if (!fontconfig_match(desc, file, index)) {
        if (v == 0) {
          set_error("fontconfig could not find font: " + desc);
          return false;
        }
        // Reuse Regular if a style variant is missing.
        std::string f0;
        int i0 = 0;
        if (!fontconfig_match(family + ":style=Regular", f0, i0)) return false;
        auto face = open_face(f0, i0);
        if (face == nullptr) return false;
        faces.push_back(std::move(face));
        continue;
      }
      auto face = open_face(file, index);
      if (face == nullptr) return false;
      faces.push_back(std::move(face));
    }
    return true;
  }

  void compute_metrics();
  int fallback_face(std::uint32_t cp, int var);
  GlyphInfo rasterize(int font_index, std::uint32_t glyph_id, int subpixel_x);
  float advance(int font_index, std::uint32_t glyph_id);
};

void FontEngine::Impl::compute_metrics() {
  FT_Face ft = faces[0]->ft;
  const double em_px = opts.pixel_size * opts.dpi / 72.0;
  double asc = 0.0;
  double desc = 0.0;
  if (ft->size != nullptr) {
    asc = static_cast<double>(ft->size->metrics.ascender) / 64.0;
    desc = static_cast<double>(-ft->size->metrics.descender) / 64.0;
  }
  if (asc <= 0.0 || desc < 0.0) {
    const double upem = ft->units_per_EM > 0 ? static_cast<double>(ft->units_per_EM) : 1000.0;
    asc = static_cast<double>(ft->ascender) / upem * em_px;
    desc = static_cast<double>(-ft->descender) / upem * em_px;
  }
  if (asc <= 0.0) asc = em_px * 0.8;
  if (desc < 0.0) desc = 0.0;

  // Advance of a representative glyph ("M").
  double advance_px = 0.0;
  if (FT_Load_Char(ft, 'M', FT_LOAD_DEFAULT) == 0 && ft->glyph != nullptr) {
    advance_px = static_cast<double>(ft->glyph->advance.x) / 64.0;
  }
  if (advance_px <= 0.0 && ft->size != nullptr) {
    advance_px = static_cast<double>(ft->size->metrics.max_advance) / 64.0;
  }
  if (advance_px <= 0.0) advance_px = em_px * 0.6;

  metrics.cell_width = std::max(1.0, std::round(advance_px + opts.letter_spacing));
  const double natural = asc + desc;
  const double height = std::max(1.0, std::round(natural * std::max(0.1, opts.line_height_scale)));
  const double leading = height - natural;
  const double ascent = std::round(asc + leading / 2.0);
  metrics.ascent = ascent;
  metrics.descent = std::max(0.0, height - ascent);
  metrics.cell_height = metrics.ascent + metrics.descent;

  const double px = std::max(1.0, opts.pixel_size * opts.dpi / 72.0);
  metrics.underline_thickness = std::max(1.0, std::round(px / 14.0));
  metrics.underline_offset = std::max(1.0, std::round(metrics.descent * 0.4));
  metrics.strikeout_thickness = metrics.underline_thickness;
  metrics.strikeout_offset = std::max(1.0, std::round(metrics.ascent * 0.45));
}

int FontEngine::Impl::fallback_face(std::uint32_t cp, int var) {
  const std::uint64_t key = (static_cast<std::uint64_t>(cp) << 2) |
                            static_cast<std::uint64_t>(var);
  if (const auto it = fallback_cache.find(key); it != fallback_cache.end()) return it->second;

  FcPattern* pat = FcPatternCreate();
  if (pat == nullptr) return -1;
  FcCharSet* cs = FcCharSetCreate();
  if (cs != nullptr) {
    FcCharSetAddChar(cs, cp);
    FcPatternAddCharSet(pat, FC_CHARSET, cs);
  }
  FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>("monospace"));
  FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>("sans-serif"));
  if ((var & 1) != 0) {
    FcPatternAddInteger(pat, FC_WEIGHT, FC_WEIGHT_BOLD);
  }
  if ((var & 2) != 0) {
    FcPatternAddInteger(pat, FC_SLANT, FC_SLANT_ITALIC);
  }
  FcConfigSubstitute(nullptr, pat, FcMatchPattern);
  FcDefaultSubstitute(pat);
  FcResult res = FcResultNoMatch;
  FcPattern* match = FcFontMatch(nullptr, pat, &res);
  std::string file;
  int index = 0;
  if (match != nullptr) {
    FcChar8* path = nullptr;
    if (FcPatternGetString(match, FC_FILE, 0, &path) == FcResultMatch && path != nullptr) {
      file = reinterpret_cast<const char*>(path);
      if (FcPatternGetInteger(match, FC_INDEX, 0, &index) != FcResultMatch) index = 0;
    }
    FcPatternDestroy(match);
  }
  FcPatternDestroy(pat);
  if (cs != nullptr) FcCharSetDestroy(cs);

  int result = -1;
  if (!file.empty()) {
    int existing = -1;
    for (std::size_t i = 4; i < faces.size(); ++i) {
      if (faces[i]->file == file && faces[i]->index == index) {
        existing = static_cast<int>(i);
        break;
      }
    }
    if (existing >= 0) {
      result = existing;
    } else {
      auto face = open_face(file, index);
      if (face != nullptr) {
        if (FT_Get_Char_Index(face->ft, cp) != 0) {
          result = static_cast<int>(faces.size());
          faces.push_back(std::move(face));
        }
      }
    }
  }
  fallback_cache.emplace(key, result);
  return result;
}

float FontEngine::Impl::advance(int font_index, std::uint32_t glyph_id) {
  if (font_index < 0 || font_index >= static_cast<int>(faces.size())) return 0.0f;
  FT_Face ft = faces[static_cast<std::size_t>(font_index)]->ft;
  if (FT_Load_Glyph(ft, glyph_id, FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING) != 0) return 0.0f;
  if (ft->glyph == nullptr) return 0.0f;
  return static_cast<float>(ft->glyph->advance.x) / 64.0f;
}

GlyphInfo FontEngine::Impl::rasterize(int font_index, std::uint32_t glyph_id, int subpixel_x) {
  GlyphInfo invalid;
  if (font_index < 0 || font_index >= static_cast<int>(faces.size())) return invalid;
  const int div = divisions();
  subpixel_x = std::clamp(subpixel_x, 0, div - 1);
  const std::uint64_t key = (static_cast<std::uint64_t>(font_index) << 40) |
                            (static_cast<std::uint64_t>(glyph_id) << 8) |
                            static_cast<std::uint64_t>(subpixel_x);
  if (const auto it = glyph_cache.find(key); it != glyph_cache.end()) return it->second;

  FT_Face ft = faces[static_cast<std::size_t>(font_index)]->ft;
  FT_Int32 flags = FT_LOAD_DEFAULT | FT_LOAD_COLOR;
  if (div > 1) flags |= FT_LOAD_NO_HINTING;
  if (FT_Load_Glyph(ft, glyph_id, flags) != 0 || ft->glyph == nullptr) {
    glyph_cache.emplace(key, invalid);
    return invalid;
  }
  FT_GlyphSlot slot = ft->glyph;
  if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
    if (subpixel_x > 0 && div > 1) {
      const FT_Pos dx = static_cast<FT_Pos>((subpixel_x * 64) / div);
      FT_Outline_Translate(&slot->outline, dx, 0);
    }
    if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0) {
      glyph_cache.emplace(key, invalid);
      return invalid;
    }
  }

  GlyphInfo info;
  info.valid = true;
  info.advance = static_cast<float>(slot->advance.x) / 64.0f;
  info.bearing_x = slot->bitmap_left;
  info.bearing_y = slot->bitmap_top;
  const int w = static_cast<int>(slot->bitmap.width);
  const int h = static_cast<int>(slot->bitmap.rows);
  if (w <= 0 || h <= 0) {
    glyph_cache.emplace(key, info);
    return info;
  }

  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
  const auto* src = slot->bitmap.buffer;
  const int pitch = slot->bitmap.pitch;
  switch (slot->bitmap.pixel_mode) {
    case FT_PIXEL_MODE_GRAY:
      for (int row = 0; row < h; ++row) {
        const std::uint8_t* srow = src + static_cast<std::ptrdiff_t>(row) * pitch;
        std::uint8_t* drow = rgba.data() + static_cast<std::size_t>(row) * w * 4;
        for (int col = 0; col < w; ++col) {
          const std::uint8_t a = srow[col];
          drow[col * 4 + 0] = a;
          drow[col * 4 + 1] = a;
          drow[col * 4 + 2] = a;
          drow[col * 4 + 3] = a;
        }
      }
      break;
    case FT_PIXEL_MODE_BGRA:
      info.color = true;
      for (int row = 0; row < h; ++row) {
        const std::uint8_t* srow = src + static_cast<std::ptrdiff_t>(row) * pitch;
        std::uint8_t* drow = rgba.data() + static_cast<std::size_t>(row) * w * 4;
        for (int col = 0; col < w; ++col) {
          const std::uint8_t bb = srow[col * 4 + 0];
          const std::uint8_t gg = srow[col * 4 + 1];
          const std::uint8_t rr = srow[col * 4 + 2];
          const std::uint8_t aa = srow[col * 4 + 3];
          drow[col * 4 + 0] = rr;
          drow[col * 4 + 1] = gg;
          drow[col * 4 + 2] = bb;
          drow[col * 4 + 3] = aa;
        }
      }
      break;
    case FT_PIXEL_MODE_MONO:
      for (int row = 0; row < h; ++row) {
        const std::uint8_t* srow = src + static_cast<std::ptrdiff_t>(row) * pitch;
        std::uint8_t* drow = rgba.data() + static_cast<std::size_t>(row) * w * 4;
        for (int col = 0; col < w; ++col) {
          const std::uint8_t bit = (srow[col >> 3] >> (7 - (col & 7))) & 1;
          const std::uint8_t a = bit != 0 ? 255 : 0;
          drow[col * 4 + 0] = a;
          drow[col * 4 + 1] = a;
          drow[col * 4 + 2] = a;
          drow[col * 4 + 3] = a;
        }
      }
      break;
    default:
      glyph_cache.emplace(key, info);
      return info;
  }

  for (int attempt = 0; attempt < 2; ++attempt) {
    int ax = 0;
    int ay = 0;
    if (atlas.allocate(w, h, ax, ay)) {
      atlas.write(ax, ay, w, h, rgba.data());
      info.atlas_x = ax;
      info.atlas_y = ay;
      info.atlas_w = w;
      info.atlas_h = h;
      glyph_cache[key] = info;
      return info;
    }
    // Atlas full: start over with an empty atlas and re-cache glyphs lazily.
    atlas.clear();
    glyph_cache.clear();
  }
  // Single glyph larger than the whole atlas: return metrics without bitmap.
  return info;
}

// ===========================================================================
// FontEngine facade
// ===========================================================================

FontEngine::FontEngine(const FontOptions& options) : impl_(std::make_unique<Impl>()) {
  impl_->opts = options;
  if (options.pixel_size <= 0.0) {
    impl_->error = "pixel_size must be positive";
    return;
  }
  if (FT_Init_FreeType(&impl_->lib) != 0) {
    impl_->error = "FT_Init_FreeType failed";
    return;
  }
  FcInit();
  if (!impl_->load_primary_faces()) return;
  impl_->compute_metrics();
  impl_->valid = true;
}

FontEngine::~FontEngine() {
  if (!impl_) return;
  for (auto& face : impl_->faces) {
    if (face->hb != nullptr) hb_font_destroy(face->hb);
    if (face->ft != nullptr) FT_Done_Face(face->ft);
  }
  impl_->faces.clear();
  if (impl_->lib != nullptr) FT_Done_FreeType(impl_->lib);
}

bool FontEngine::is_valid() const noexcept { return impl_->valid; }
const std::string& FontEngine::error() const noexcept { return impl_->error; }
const FontMetrics& FontEngine::metrics() const noexcept { return impl_->metrics; }
const FontOptions& FontEngine::options() const noexcept { return impl_->opts; }
const GlyphAtlas& FontEngine::atlas() const noexcept { return impl_->atlas; }
int FontEngine::subpixel_divisions() const noexcept { return impl_->divisions(); }
int FontEngine::face_count() const noexcept { return static_cast<int>(impl_->faces.size()); }

std::vector<ShapedGlyph> FontEngine::shape(std::string_view utf8, bool bold, bool italic) {
  std::vector<ShapedGlyph> out;
  if (!impl_->valid || utf8.empty()) return out;

  // Decode code points + byte offsets once.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> cps;
  for (std::size_t i = 0; i < utf8.size();) {
    const std::size_t start = i;
    const std::uint32_t cp = next_codepoint(utf8, i);
    cps.emplace_back(cp, static_cast<std::uint32_t>(start));
  }
  if (cps.empty()) return out;

  const int var = impl_->variant(bold, italic);
  FT_Face primary = impl_->faces[static_cast<std::size_t>(var)]->ft;
  bool all_present = true;
  for (const auto& [cp, off] : cps) {
    (void)off;
    if (FT_Get_Char_Index(primary, cp) == 0) {
      all_present = false;
      break;
    }
  }

  if (all_present && impl_->faces[static_cast<std::size_t>(var)]->hb != nullptr) {
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_utf8(buf, utf8.data(), static_cast<int>(utf8.size()), 0,
                       static_cast<int>(utf8.size()));
    hb_buffer_guess_segment_properties(buf);
    hb_feature_t features[3];
    unsigned int nf = 0;
    if (!impl_->opts.ligatures) {
      features[nf++] = {HB_TAG('l', 'i', 'g', 'a'), 0, 0, ~0u};
      features[nf++] = {HB_TAG('c', 'l', 'i', 'g'), 0, 0, ~0u};
      features[nf++] = {HB_TAG('c', 'a', 'l', 't'), 0, 0, ~0u};
    }
    hb_shape(impl_->faces[static_cast<std::size_t>(var)]->hb, buf, features, nf);
    unsigned int count = 0;
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buf, &count);
    const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buf, &count);
    out.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
      ShapedGlyph g;
      g.glyph_id = infos[i].codepoint;
      g.font_index = var;
      g.cluster = infos[i].cluster;
      g.x_advance = static_cast<float>(positions[i].x_advance) / 64.0f +
                    static_cast<float>(impl_->opts.letter_spacing);
      g.x_offset = static_cast<float>(positions[i].x_offset) / 64.0f;
      g.y_offset = static_cast<float>(positions[i].y_offset) / 64.0f;
      out.push_back(g);
    }
    hb_buffer_destroy(buf);
    return out;
  }

  // Per-code-point fallback path.
  out.reserve(cps.size());
  for (const auto& [cp, offset] : cps) {
    int fi = var;
    std::uint32_t gid = FT_Get_Char_Index(primary, cp);
    if (gid == 0) {
      const int fb = impl_->fallback_face(cp, var);
      if (fb >= 0) {
        const std::uint32_t fb_gid =
            FT_Get_Char_Index(impl_->faces[static_cast<std::size_t>(fb)]->ft, cp);
        if (fb_gid != 0) {
          fi = fb;
          gid = fb_gid;
        }
      }
    }
    ShapedGlyph g;
    g.glyph_id = gid;
    g.font_index = fi;
    g.cluster = offset;
    g.x_advance = gid != 0 ? impl_->advance(fi, gid)
                           : static_cast<float>(impl_->metrics.cell_width);
    g.x_advance += static_cast<float>(impl_->opts.letter_spacing);
    out.push_back(g);
  }
  return out;
}

GlyphInfo FontEngine::glyph(int font_index, std::uint32_t glyph_id, int subpixel_x) {
  return impl_->rasterize(font_index, glyph_id, subpixel_x);
}

float FontEngine::glyph_advance(int font_index, std::uint32_t glyph_id) {
  return impl_->advance(font_index, glyph_id);
}

GlyphInfo FontEngine::glyph_for_codepoint(char32_t cp, int subpixel_x, bool bold, bool italic,
                                          std::uint32_t* glyph_id_out,
                                          int* font_index_out) {
  GlyphInfo invalid;
  if (!impl_->valid) return invalid;
  const int var = impl_->variant(bold, italic);
  int fi = var;
  std::uint32_t gid = FT_Get_Char_Index(impl_->faces[static_cast<std::size_t>(var)]->ft, cp);
  if (gid == 0) {
    const int fb = impl_->fallback_face(cp, var);
    if (fb >= 0) {
      const std::uint32_t fb_gid =
          FT_Get_Char_Index(impl_->faces[static_cast<std::size_t>(fb)]->ft, cp);
      if (fb_gid != 0) {
        fi = fb;
        gid = fb_gid;
      }
    }
  }
  if (glyph_id_out != nullptr) *glyph_id_out = gid;
  if (font_index_out != nullptr) *font_index_out = fi;
  // Missing glyph: render the face's .notdef (glyph 0).
  return impl_->rasterize(fi, gid, subpixel_x);
}

GlyphSheet FontEngine::render_line(std::string_view utf8, bool bold, bool italic) {
  GlyphSheet sheet;
  if (!impl_->valid) return sheet;
  const auto shaped = shape(utf8, bold, italic);
  const auto& m = impl_->metrics;
  double total = 0.0;
  for (const auto& g : shaped) total += g.x_advance;
  sheet.width = std::max(1, static_cast<int>(std::ceil(total)) + 2);
  sheet.height = static_cast<int>(std::ceil(m.cell_height));
  sheet.rgba.assign(static_cast<std::size_t>(sheet.width) * sheet.height * 4, 0);

  const int div = impl_->divisions();
  const double baseline = m.ascent;
  double pen_x = 0.5;
  for (const auto& g : shaped) {
    const double frac = pen_x - std::floor(pen_x);
    const int sub = std::clamp(static_cast<int>(std::floor(frac * div + 0.5)), 0, div - 1);
    const GlyphInfo info = glyph(g.font_index, g.glyph_id, sub);
    if (info.valid && info.atlas_w > 0 && info.atlas_h > 0) {
      const int origin_x = static_cast<int>(std::lround(pen_x + g.x_offset)) + info.bearing_x;
      const int origin_y = static_cast<int>(std::lround(baseline - g.y_offset)) - info.bearing_y;
      const std::uint8_t* atlas = impl_->atlas.pixels();
      for (int row = 0; row < info.atlas_h; ++row) {
        const int dy = origin_y + row;
        if (dy < 0 || dy >= sheet.height) continue;
        for (int col = 0; col < info.atlas_w; ++col) {
          const int dx = origin_x + col;
          if (dx < 0 || dx >= sheet.width) continue;
          const std::uint8_t* s = atlas +
                                  (static_cast<std::size_t>(info.atlas_y + row) * impl_->atlas.width() +
                                   static_cast<std::size_t>(info.atlas_x + col)) *
                                      4;
          std::uint8_t* d = sheet.rgba.data() +
                            (static_cast<std::size_t>(dy) * sheet.width + dx) * 4;
          for (int ch = 0; ch < 4; ++ch) {
            const int v = d[ch] + s[ch] - (d[ch] * s[ch]) / 255;
            d[ch] = static_cast<std::uint8_t>(std::clamp(v, 0, 255));
          }
        }
      }
    }
    pen_x += g.x_advance;
  }
  return sheet;
}

}  // namespace prism::render
