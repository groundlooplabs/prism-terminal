// SPDX-License-Identifier: MIT
#include "prism/render/terminal_view.hpp"

#include <QClipboard>
#include <QColor>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGTexture>
#include <QSGTextureMaterial>
#include <QSGVertexColorMaterial>
#include <QScreen>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "prism/render/font_engine.hpp"
#include "prism/theme/theme.hpp"
#include "prism/vtcore/keyboard.hpp"
#include "prism/vtcore/mouse.hpp"

namespace prism::render {

// ===========================================================================
// Tinted glyph atlas (per-colour premultiplied RGBA glyphs)
// ===========================================================================

class TintedAtlas {
 public:
  struct Key {
    std::uint32_t rgba = 0;
    int font = 0;
    std::uint32_t glyph_id = 0;
    int subpixel = 0;
    bool operator==(const Key& other) const {
      return rgba == other.rgba && font == other.font && glyph_id == other.glyph_id &&
             subpixel == other.subpixel;
    }
  };

  struct KeyHash {
    std::size_t operator()(const Key& k) const noexcept {
      std::uint64_t h =
          (static_cast<std::uint64_t>(k.rgba) << 32) ^ (static_cast<std::uint64_t>(k.font) << 24) ^
          (static_cast<std::uint64_t>(k.glyph_id) << 4) ^ static_cast<std::uint64_t>(k.subpixel);
      h ^= h >> 33;
      h *= 0xff51afd7ed558ccdULL;
      h ^= h >> 33;
      return static_cast<std::size_t>(h);
    }
  };

  GlyphAtlas& atlas() noexcept { return atlas_; }
  const GlyphAtlas& atlas() const noexcept { return atlas_; }
  std::uint64_t generation() const noexcept { return atlas_.generation(); }

  /// Ensure a tinted version of glyph (font, glyph_id, subpixel) in `color`
  /// exists in the tinted atlas and return its rectangle.
  GlyphInfo ensure(FontEngine& engine, int font, std::uint32_t glyph_id, int subpixel, QRgb color) {
    Key key;
    key.rgba = static_cast<std::uint32_t>(color);
    key.font = font;
    key.glyph_id = glyph_id;
    key.subpixel = subpixel;
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;

    GlyphInfo src = engine.glyph(font, glyph_id, subpixel);
    if (!src.valid || src.atlas_w <= 0 || src.atlas_h <= 0) {
      cache_.emplace(key, src);
      return src;
    }
    const int w = src.atlas_w;
    const int h = src.atlas_h;
    const GlyphAtlas& src_atlas = engine.atlas();
    const std::uint8_t* sp = src_atlas.pixels();
    std::vector<std::uint8_t> tinted(static_cast<std::size_t>(w) * h * 4);
    const int cr = qRed(color);
    const int cg = qGreen(color);
    const int cb = qBlue(color);
    for (int row = 0; row < h; ++row) {
      const std::uint8_t* srow =
          sp + (static_cast<std::size_t>(src.atlas_y + row) * src_atlas.width() + src.atlas_x) * 4;
      std::uint8_t* drow = tinted.data() + static_cast<std::size_t>(row) * w * 4;
      for (int col = 0; col < w; ++col) {
        const std::uint8_t sr = srow[col * 4 + 0];
        const std::uint8_t sg = srow[col * 4 + 1];
        const std::uint8_t sb = srow[col * 4 + 2];
        const std::uint8_t sa = srow[col * 4 + 3];
        if (src.color) {
          // Colour glyphs are copied as-is (already RGBA premultiplied).
          drow[col * 4 + 0] = sr;
          drow[col * 4 + 1] = sg;
          drow[col * 4 + 2] = sb;
          drow[col * 4 + 3] = sa;
        } else {
          const int cov = sr;  // grayscale coverage stored as premultiplied white
          drow[col * 4 + 0] = static_cast<std::uint8_t>((cov * cr + 127) / 255);
          drow[col * 4 + 1] = static_cast<std::uint8_t>((cov * cg + 127) / 255);
          drow[col * 4 + 2] = static_cast<std::uint8_t>((cov * cb + 127) / 255);
          drow[col * 4 + 3] = static_cast<std::uint8_t>(cov);
        }
      }
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
      int ax = 0;
      int ay = 0;
      if (atlas_.allocate(w, h, ax, ay)) {
        atlas_.write(ax, ay, w, h, tinted.data());
        src.atlas_x = ax;
        src.atlas_y = ay;
        cache_.emplace(key, src);
        return src;
      }
      // Atlas full: start fresh. Caller detects generation change and rebuilds
      // the frame from scratch.
      atlas_.clear();
      cache_.clear();
    }
    src.atlas_w = 0;
    src.atlas_h = 0;
    return src;
  }

 private:
  GlyphAtlas atlas_{2048, 2048, 1};
  std::unordered_map<Key, GlyphInfo, KeyHash> cache_;
};

// ===========================================================================
// Render state
// ===========================================================================

struct TerminalView::RenderState {
  std::array<QColor, 256> palette;
  QColor search_match_color{255, 220, 0, 110};
  QColor search_current_color{255, 140, 0, 175};

  RenderState() {
    // 16 base colors from the built-in dark theme; rest xterm-256.
    const auto theme = prism::theme::Theme::default_dark();
    for (int i = 0; i < 16; ++i) {
      const auto& c = theme.palette[static_cast<std::size_t>(i)];
      palette[static_cast<std::size_t>(i)] = QColor(c.r, c.g, c.b);
    }
    const std::uint8_t levels[6] = {0, 95, 135, 175, 215, 255};
    for (int r = 0; r < 6; ++r) {
      for (int g = 0; g < 6; ++g) {
        for (int b = 0; b < 6; ++b) {
          const int idx = 16 + r * 36 + g * 6 + b;
          palette[static_cast<std::size_t>(idx)] = QColor(levels[r], levels[g], levels[b]);
        }
      }
    }
    for (int i = 0; i < 24; ++i) {
      const int v = 8 + i * 10;
      palette[static_cast<std::size_t>(232 + i)] = QColor(v, v, v);
    }
  }
};

namespace {

struct ColorQuad {
  float x, y, w, h;
  std::uint8_t r, g, b, a;
};

void append_quad(std::vector<ColorQuad>& out, float x, float y, float w, float h, const QColor& c) {
  if (w <= 0.0f || h <= 0.0f) return;
  out.push_back({x, y, w, h, static_cast<std::uint8_t>(c.red()),
                 static_cast<std::uint8_t>(c.green()), static_cast<std::uint8_t>(c.blue()),
                 static_cast<std::uint8_t>(c.alpha())});
}

struct GlyphRequest {
  int font = 0;
  std::uint32_t glyph_id = 0;
  int subpixel = 0;
  QRgb color = 0;
  float x = 0.0f;      // logical cell left
  float row_y = 0.0f;  // logical row top
};

struct GlyphQuad {
  float x, y, w, h;
  float u0, v0, u1, v1;
};

}  // namespace

namespace {

/// Scene-graph root that owns the glyph atlas texture on the render thread.
/// Deleting the texture in the node destructor guarantees it happens with the
/// render context alive and after the renderer stops using it.
class RootNode final : public QSGNode {
 public:
  ~RootNode() override { delete texture; }
  QSGTexture* texture = nullptr;
  std::uint64_t generation = 0;
};

}  // namespace

// ===========================================================================
// TerminalView
// ===========================================================================

TerminalView::TerminalView(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
  setFlag(ItemAcceptsInputMethod, true);
  setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
  setAcceptHoverEvents(true);
  setCursor(Qt::IBeamCursor);

  blink_timer_ = new QTimer(this);
  blink_timer_->setInterval(530);
  connect(blink_timer_, &QTimer::timeout, this, &TerminalView::onCursorBlinkTimeout);
  smooth_scroll_timer_ = new QTimer(this);
  smooth_scroll_timer_->setInterval(12);
  connect(smooth_scroll_timer_, &QTimer::timeout, this, [this]() {
    if (smooth_scroll_remaining_ == 0 || !session_) {
      smooth_scroll_remaining_ = 0;
      smooth_scroll_timer_->stop();
      return;
    }
    const int step = smooth_scroll_remaining_ > 0 ? 1 : -1;
    smooth_scroll_remaining_ -= step;
    session_->scrollBy(step);
    if (smooth_scroll_remaining_ == 0) smooth_scroll_timer_->stop();
  });
  connect(this, &QQuickItem::windowChanged, this, &TerminalView::onWindowChanged);

  render_state_ = std::make_unique<RenderState>();
  rebuildFont();
}

TerminalView::~TerminalView() = default;

session::Session* TerminalView::session() const { return session_.data(); }

void TerminalView::setSession(session::Session* session) {
  if (session_.data() == session) return;
  if (session_) {
    QObject::disconnect(session_, nullptr, this, nullptr);
  }
  smooth_scroll_remaining_ = 0;
  wheel_remainder_ = QPointF();
  if (smooth_scroll_timer_ != nullptr) smooth_scroll_timer_->stop();
  session_ = session;
  if (session_) {
    connect(session_, &session::Session::snapshotReady, this, &TerminalView::onSnapshotReady);
    connect(session_, &session::Session::textCopied, this,
            [this](const QString& text) { emit copied(text); });
    onSnapshotReady();
  } else {
    snapshot_.reset();
    update();
  }
  emit sessionChanged();
}

void TerminalView::setFontFamily(const QString& family) {
  if (font_family_ == family) return;
  font_family_ = family;
  rebuildFont();
  emit fontChanged();
}

void TerminalView::setFontSize(qreal size) {
  if (size <= 0.0 || qFuzzyCompare(font_size_, size)) return;
  font_size_ = size;
  rebuildFont();
  emit fontChanged();
}

void TerminalView::setLigatures(bool enabled) {
  if (ligatures_ == enabled) return;
  ligatures_ = enabled;
  rebuildFont();
  emit fontChanged();
}

void TerminalView::setLineHeight(qreal scale) {
  const qreal s = std::clamp<qreal>(scale, 0.5, 3.0);
  if (qFuzzyCompare(line_height_ + 1.0, s + 1.0)) return;
  line_height_ = s;
  rebuildFont();
  emit fontChanged();
}

void TerminalView::setPadding(qreal padding) {
  const qreal p = std::max<qreal>(0.0, padding);
  if (qFuzzyCompare(padding_ + 1.0, p + 1.0)) return;
  padding_ = p;
  updateGridSize();
  emit paddingChanged();
  update();
}

void TerminalView::setSmoothScroll(bool enabled) {
  if (smooth_scroll_ == enabled) return;
  smooth_scroll_ = enabled;
  if (!enabled && smooth_scroll_remaining_ != 0) {
    const int remaining = smooth_scroll_remaining_;
    smooth_scroll_remaining_ = 0;
    if (smooth_scroll_timer_ != nullptr) smooth_scroll_timer_->stop();
    if (session_) session_->scrollBy(remaining);
  }
  emit smoothScrollChanged();
}

void TerminalView::smoothScrollBy(int lines) {
  if (!session_ || lines == 0) return;
  if (!smooth_scroll_) {
    session_->scrollBy(lines);
    return;
  }
  if (smooth_scroll_remaining_ != 0 && ((lines > 0) != (smooth_scroll_remaining_ > 0))) {
    smooth_scroll_remaining_ = lines;
  } else {
    smooth_scroll_remaining_ += lines;
  }
  if (!smooth_scroll_timer_->isActive()) smooth_scroll_timer_->start();
}

void TerminalView::setForeground(const QColor& color) {
  if (foreground_ == color) return;
  foreground_ = color;
  emit colorsChanged();
  update();
}

void TerminalView::setBackground(const QColor& color) {
  if (background_ == color) return;
  background_ = color;
  emit colorsChanged();
  update();
}

void TerminalView::setCursorColor(const QColor& color) {
  if (cursor_color_ == color) return;
  cursor_color_ = color;
  emit colorsChanged();
  update();
}

void TerminalView::setSelectionColor(const QColor& color) {
  if (selection_color_ == color) return;
  selection_color_ = color;
  emit colorsChanged();
  update();
}

void TerminalView::setPreeditColor(const QColor& color) {
  if (preedit_color_ == color) return;
  preedit_color_ = color;
  emit colorsChanged();
  update();
}

QVariantList TerminalView::ansiPalette() const { return palette_prop_; }

void TerminalView::setAnsiPalette(const QVariantList& palette) {
  palette_prop_ = palette;
  if (render_state_) {
    for (int i = 0; i < 16 && i < palette.size(); ++i) {
      const QColor c = palette.at(i).value<QColor>();
      if (c.isValid()) render_state_->palette[static_cast<std::size_t>(i)] = c;
    }
  }
  emit colorsChanged();
  update();
}

void TerminalView::setConfirmMultilinePaste(bool enabled) {
  if (confirm_multiline_paste_ == enabled) return;
  confirm_multiline_paste_ = enabled;
  emit confirmMultilinePasteChanged();
}

void TerminalView::setCopyOnSelect(bool enabled) {
  if (copy_on_select_ == enabled) return;
  copy_on_select_ = enabled;
  emit copyOnSelectChanged();
}

qreal TerminalView::cellWidth() const {
  if (!font_ || !font_->is_valid()) return 0.0;
  return font_->metrics().cell_width / engine_dpr_;
}

qreal TerminalView::cellHeight() const {
  if (!font_ || !font_->is_valid()) return 0.0;
  return font_->metrics().cell_height / engine_dpr_;
}

QPointF TerminalView::cellPosition(int row, int col) const {
  return QPointF(padding_ + col * cellWidth(), padding_ + row * cellHeight());
}

QPoint TerminalView::cellAt(const QPointF& pos) const {
  const int grid_rows = snapshot_ ? snapshot_->rows : rows_;
  const int grid_cols = snapshot_ ? snapshot_->cols : cols_;
  const qreal cw = cellWidth();
  const qreal ch = cellHeight();
  if (cw <= 0.0 || ch <= 0.0 || grid_rows <= 0 || grid_cols <= 0) return {-1, -1};
  int col = static_cast<int>(std::floor((pos.x() - padding_) / cw));
  int row = static_cast<int>(std::floor((pos.y() - padding_) / ch));
  col = std::clamp(col, 0, grid_cols - 1);
  row = std::clamp(row, 0, grid_rows - 1);
  return {col, row};
}

// ---------------------------------------------------------------------------
// Font / grid sizing
// ---------------------------------------------------------------------------

void TerminalView::rebuildFont() {
  const qreal dpr = window() != nullptr ? window()->effectiveDevicePixelRatio() : 1.0;
  engine_dpr_ = std::max<qreal>(0.5, dpr);
  FontOptions opts;
  opts.family = font_family_.toStdString();
  opts.pixel_size = static_cast<double>(font_size_) * static_cast<double>(engine_dpr_);
  opts.dpi = 72.0;
  opts.ligatures = ligatures_;
  opts.line_height_scale = static_cast<double>(line_height_);
  opts.subpixel_divisions = 4;
  font_ = std::make_unique<FontEngine>(opts);
  tinted_ = std::make_unique<TintedAtlas>();
  updateGridSize();
  update();
}

void TerminalView::updateGridSize() {
  const qreal cw = cellWidth();
  const qreal ch = cellHeight();
  if (cw <= 0.0 || ch <= 0.0) return;
  // Before the QML layout has sized us, avoid forcing a degenerate 1x1 grid
  // on the session (which would reflow the terminal down and back up).
  if (width() <= 0.0 || height() <= 0.0) return;
  const qreal avail_w = std::max<qreal>(0.0, width() - 2.0 * padding_);
  const qreal avail_h = std::max<qreal>(0.0, height() - 2.0 * padding_);
  const int new_cols = std::max(1, static_cast<int>(std::floor(avail_w / cw + 1e-6)));
  const int new_rows = std::max(1, static_cast<int>(std::floor(avail_h / ch + 1e-6)));
  bool changed = false;
  if (new_cols != cols_) {
    cols_ = new_cols;
    changed = true;
  }
  if (new_rows != rows_) {
    rows_ = new_rows;
    changed = true;
  }
  if (changed) emit gridSizeChanged();
  if (session_ && snapshot_ && (snapshot_->rows != rows_ || snapshot_->cols != cols_)) {
    session_->resize(rows_, cols_);
  }
  update();
}

void TerminalView::geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) {
  QQuickItem::geometryChange(new_geometry, old_geometry);
  updateGridSize();
}

void TerminalView::onWindowChanged(QQuickWindow* window) {
  if (window != nullptr) {
    connect(window, &QQuickWindow::screenChanged, this, [this](QScreen*) { rebuildFont(); });
    rebuildFont();
  }
}

void TerminalView::onSnapshotReady() {
  if (!session_) return;
  snapshot_ = session_->snapshot();
  if (!snapshot_) return;
  const int new_sblines = static_cast<int>(snapshot_->scrollback_lines);
  const int new_soffset = snapshot_->scroll_offset;
  const bool new_sactive = new_sblines > 0 && !snapshot_->modes.alt_screen;
  if (new_sblines != scrollback_lines_ || new_soffset != scroll_offset_ ||
      new_sactive != scrollback_active_) {
    scrollback_lines_ = new_sblines;
    scroll_offset_ = new_soffset;
    scrollback_active_ = new_sactive;
    emit scrollPositionChanged();
  }
  const qreal dpr = window() != nullptr ? window()->effectiveDevicePixelRatio() : 1.0;
  if (std::abs(dpr - engine_dpr_) > 1e-4) rebuildFont();
  updateGridSize();
  updateBlinkTimer();
  update();
}

// ---------------------------------------------------------------------------
// Cursor blink
// ---------------------------------------------------------------------------

void TerminalView::resetBlink() {
  cursor_blink_on_ = true;
  update();
}

void TerminalView::onCursorBlinkTimeout() {
  cursor_blink_on_ = !cursor_blink_on_;
  update();
}

void TerminalView::updateBlinkTimer() {
  const bool should_blink = snapshot_ && snapshot_->cursor_blink && hasActiveFocus();
  if (should_blink) {
    if (!blink_timer_->isActive()) blink_timer_->start();
  } else {
    blink_timer_->stop();
    cursor_blink_on_ = true;
  }
}

// ---------------------------------------------------------------------------
// Scene graph rendering
// ---------------------------------------------------------------------------

QSGNode* TerminalView::updatePaintNode(QSGNode* old_node, UpdatePaintNodeData*) {
  QQuickWindow* win = window();
  if (win == nullptr) return old_node;

  auto* root = static_cast<RootNode*>(old_node);
  if (root == nullptr) {
    root = new RootNode;
    auto* bg = new QSGGeometryNode;
    auto* bg_geom = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    bg_geom->setDrawingMode(QSGGeometry::DrawTriangles);
    bg->setGeometry(bg_geom);
    bg->setFlag(QSGNode::OwnsGeometry);
    auto* bg_mat = new QSGVertexColorMaterial;
    bg_mat->setFlag(QSGMaterial::Blending);
    bg->setMaterial(bg_mat);
    bg->setFlag(QSGNode::OwnsMaterial);
    root->appendChildNode(bg);

    auto* glyph = new QSGGeometryNode;
    auto* glyph_geom = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 0);
    glyph_geom->setDrawingMode(QSGGeometry::DrawTriangles);
    glyph->setGeometry(glyph_geom);
    glyph->setFlag(QSGNode::OwnsGeometry);
    auto* glyph_mat = new QSGTextureMaterial;
    glyph_mat->setFlag(QSGMaterial::Blending);
    glyph->setMaterial(glyph_mat);
    glyph->setFlag(QSGNode::OwnsMaterial);
    root->appendChildNode(glyph);

    auto* fg = new QSGGeometryNode;
    auto* fg_geom = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    fg_geom->setDrawingMode(QSGGeometry::DrawTriangles);
    fg->setGeometry(fg_geom);
    fg->setFlag(QSGNode::OwnsGeometry);
    auto* fg_mat = new QSGVertexColorMaterial;
    fg_mat->setFlag(QSGMaterial::Blending);
    fg->setMaterial(fg_mat);
    fg->setFlag(QSGNode::OwnsMaterial);
    root->appendChildNode(fg);
  }
  auto* bg_node = static_cast<QSGGeometryNode*>(root->firstChild());
  auto* glyph_node = static_cast<QSGGeometryNode*>(bg_node->nextSibling());
  auto* fg_node = static_cast<QSGGeometryNode*>(glyph_node->nextSibling());

  auto fill_colored = [](QSGGeometryNode* node, const std::vector<ColorQuad>& quads) {
    QSGGeometry* geom = node->geometry();
    geom->allocate(static_cast<int>(quads.size()) * 6);
    auto* v = geom->vertexDataAsColoredPoint2D();
    int i = 0;
    for (const auto& q : quads) {
      const float x0 = q.x;
      const float y0 = q.y;
      const float x1 = q.x + q.w;
      const float y1 = q.y + q.h;
      v[i++].set(x0, y0, q.r, q.g, q.b, q.a);
      v[i++].set(x0, y1, q.r, q.g, q.b, q.a);
      v[i++].set(x1, y0, q.r, q.g, q.b, q.a);
      v[i++].set(x1, y0, q.r, q.g, q.b, q.a);
      v[i++].set(x0, y1, q.r, q.g, q.b, q.a);
      v[i++].set(x1, y1, q.r, q.g, q.b, q.a);
    }
    node->markDirty(QSGNode::DirtyGeometry);
  };

  std::vector<ColorQuad> bg_quads;
  std::vector<ColorQuad> fg_quads;
  std::vector<GlyphRequest> requests;

  // Full-item background.
  append_quad(bg_quads, 0.0f, 0.0f, static_cast<float>(width()), static_cast<float>(height()),
              background_);

  const std::shared_ptr<const session::Snapshot> snapshot = snapshot_;
  if (!snapshot || !font_ || !font_->is_valid() || !tinted_) {
    fill_colored(bg_node, bg_quads);
    fill_colored(fg_node, fg_quads);
    QSGGeometry* geom = glyph_node->geometry();
    geom->allocate(0);
    glyph_node->markDirty(QSGNode::DirtyGeometry);
    return root;
  }

  const qreal dpr = engine_dpr_;
  const float inv_dpr = static_cast<float>(1.0 / dpr);
  const FontMetrics& fm = font_->metrics();
  const float cell_w = static_cast<float>(fm.cell_width * inv_dpr);
  const float cell_h = static_cast<float>(fm.cell_height * inv_dpr);
  const float ascent_logical = static_cast<float>(fm.ascent * inv_dpr);
  const float pad = static_cast<float>(padding_);
  const int grid_rows = snapshot->rows;
  const int grid_cols = snapshot->cols;
  const int div = font_->subpixel_divisions();

  auto resolve = [&](const vtcore::Color& c, bool is_fg, bool bold) -> QColor {
    switch (c.kind()) {
      case vtcore::Color::Kind::Default: return is_fg ? foreground_ : background_;
      case vtcore::Color::Kind::Indexed: {
        int idx = c.index();
        if (is_fg && bold && idx < 8) idx += 8;
        if (idx >= 0 && idx < 256) return render_state_->palette[static_cast<std::size_t>(idx)];
        return is_fg ? foreground_ : background_;
      }
      case vtcore::Color::Kind::Rgb: {
        const vtcore::Rgb rgb = c.rgb_value();
        return QColor(rgb.r, rgb.g, rgb.b);
      }
    }
    return is_fg ? foreground_ : background_;
  };

  const auto& cur = snapshot->cursor;
  const int cursor_view_row = cur.row + snapshot->scroll_offset;
  const bool cursor_visible = snapshot->modes.cursor_visible && cursor_blink_on_ &&
                              cursor_view_row >= 0 && cursor_view_row < grid_rows && cur.col >= 0 &&
                              cur.col < grid_cols;
  const bool block_cursor = cursor_visible && snapshot->cursor_shape == vtcore::CursorShape::Block;

  const float underline_y_off = static_cast<float>(fm.underline_offset * inv_dpr);
  const float underline_thick =
      std::max(1.0f, static_cast<float>(fm.underline_thickness * inv_dpr));
  const float strike_off = static_cast<float>(fm.strikeout_offset * inv_dpr);
  const float strike_thick = std::max(1.0f, static_cast<float>(fm.strikeout_thickness * inv_dpr));

  // Reserve conservative space.
  if (grid_rows > 0 && grid_cols > 0) {
    const std::size_t cells =
        static_cast<std::size_t>(grid_rows) * static_cast<std::size_t>(grid_cols);
    bg_quads.reserve(bg_quads.size() + cells);
    fg_quads.reserve(fg_quads.size() + cells);
    requests.reserve(cells);
  }

  for (int r = 0; r < grid_rows; ++r) {
    if (r >= static_cast<int>(snapshot->view.size())) break;
    const vtcore::Row& row = snapshot->view[static_cast<std::size_t>(r)];
    const float row_top = pad + r * cell_h;
    const float baseline = row_top + ascent_logical;
    int c = 0;
    const int row_cells = std::min(grid_cols, static_cast<int>(row.cells.size()));
    while (c < row_cells) {
      const vtcore::Cell& cell = row.cells[static_cast<std::size_t>(c)];
      const float x = pad + c * cell_w;
      const vtcore::Attributes& attrs = cell.attrs;
      const bool continuation = cell.is_continuation();

      QColor fg = resolve(attrs.fg, true, attrs.bold());
      QColor bg = resolve(attrs.bg, false, false);
      if (attrs.reverse()) {
        if (attrs.fg.is_default()) fg = background_;
        if (attrs.bg.is_default()) bg = foreground_;
        std::swap(fg, bg);
      }
      if (attrs.dim()) {
        fg.setRed(fg.red() * 2 / 3);
        fg.setGreen(fg.green() * 2 / 3);
        fg.setBlue(fg.blue() * 2 / 3);
      }

      const bool on_block_cursor = block_cursor && r == cursor_view_row && c == cur.col;
      if (bg != background_) {
        append_quad(bg_quads, x, row_top, cell_w, cell_h, bg);
      }

      // Selection highlight.
      bool selected = false;
      for (const auto& span : snapshot->selection) {
        if (span.row == r && c >= span.start_col && c < span.end_col) {
          selected = true;
          break;
        }
      }
      if (selected) {
        append_quad(bg_quads, x, row_top, cell_w, cell_h, selection_color_);
      }
      // Search highlight.
      for (const auto& span : snapshot->search_spans) {
        if (span.row == r && c >= span.start_col && c < span.end_col) {
          append_quad(bg_quads, x, row_top, cell_w, cell_h,
                      span.current ? render_state_->search_current_color
                                   : render_state_->search_match_color);
          break;
        }
      }
      if (on_block_cursor) {
        append_quad(bg_quads, x, row_top, cell_w, cell_h, cursor_color_);
      }

      const bool wide = cell.is_wide() && c + 1 < row_cells;
      const float span_w = wide ? cell_w * 2.0f : cell_w;

      if (!continuation) {
        // Text decorations.
        if (attrs.underline != vtcore::UnderlineStyle::None) {
          QColor uc =
              attrs.underline_color.is_default() ? fg : resolve(attrs.underline_color, true, false);
          const float uy = baseline + underline_y_off;
          append_quad(fg_quads, x, uy, span_w, underline_thick, uc);
          if (attrs.underline == vtcore::UnderlineStyle::Double) {
            append_quad(fg_quads, x, uy + underline_thick + 1.0f, span_w, underline_thick, uc);
          }
        }
        if (attrs.strikethrough()) {
          append_quad(fg_quads, x, baseline - strike_off, span_w, strike_thick, fg);
        }
        if (attrs.overline()) {
          append_quad(fg_quads, x, row_top + 1.0f, span_w, underline_thick, fg);
        }

        if (!attrs.hidden() && cell.codepoint != 0) {
          const QRgb glyph_color = on_block_cursor ? background_.rgba() : fg.rgba();
          const bool bold = attrs.bold();
          const bool italic = attrs.italic();
          // Subpixel bucket from fractional device-space cell origin.
          const float dev_x = static_cast<float>(c * fm.cell_width);
          const float frac = dev_x - std::floor(dev_x);
          const int sub = std::clamp(static_cast<int>(std::floor(frac * div + 0.5f)), 0, div - 1);

          std::uint32_t gid = 0;
          int fi = 0;
          (void)font_->glyph_for_codepoint(cell.codepoint, sub, bold, italic, &gid, &fi);
          requests.push_back({fi, gid, sub, glyph_color, x, row_top});
          if (cell.combining != 0) {
            std::uint32_t cgid = 0;
            int cfi = 0;
            (void)font_->glyph_for_codepoint(cell.combining, sub, bold, italic, &cgid, &cfi);
            requests.push_back({cfi, cgid, sub, glyph_color, x, row_top});
          }
        }
      }
      ++c;
    }
  }

  // IME preedit overlay at the cursor cell.
  if (!preedit_text_.isEmpty() && grid_rows > 0 && grid_cols > 0) {
    const int pr = std::clamp(cursor_view_row >= 0 ? cursor_view_row : 0, 0, grid_rows - 1);
    int pc = std::clamp(cur.col, 0, grid_cols - 1);
    const float py = pad + pr * cell_h;
    const QList<uint32_t> ucs = preedit_text_.toUcs4();
    for (uint32_t cp : ucs) {
      if (pc >= grid_cols) break;
      const float px = pad + pc * cell_w;
      std::uint32_t gid = 0;
      int fi = 0;
      (void)font_->glyph_for_codepoint(static_cast<char32_t>(cp), 0, false, false, &gid, &fi);
      requests.push_back({fi, gid, 0, preedit_color_.rgba(), px, py});
      append_quad(fg_quads, px, py + ascent_logical + underline_y_off, cell_w, underline_thick,
                  preedit_color_);
      ++pc;
    }
  }

  // Non-block cursor shapes are drawn on top of glyphs.
  if (cursor_visible && !block_cursor) {
    const float cx = pad + cur.col * cell_w;
    const float cy = pad + cursor_view_row * cell_h;
    if (snapshot->cursor_shape == vtcore::CursorShape::Underline) {
      const float h = std::max(2.0f * inv_dpr, cell_h * 0.1f);
      append_quad(fg_quads, cx, cy + cell_h - h, cell_w, h, cursor_color_);
    } else if (snapshot->cursor_shape == vtcore::CursorShape::Bar) {
      const float w = std::max(2.0f * inv_dpr, cell_w * 0.15f);
      append_quad(fg_quads, cx, cy, w, cell_h, cursor_color_);
    }
  }

  // Prompt-mark UI: exit-status gutter spans (drawn in the background
  // layer, underneath the glyphs). Snapshots carry none in the alternate
  // screen, so TUIs never get stray bars from shell history.
  {
    const QColor ok_color = render_state_->palette[2];
    const QColor fail_color = render_state_->palette[1];
    const QColor unknown_color = render_state_->palette[3];
    for (const auto& span : snapshot->prompt_gutters) {
      if (span.start_row < 0 || span.start_row >= grid_rows) continue;
      const int end_row = std::min(span.end_row, grid_rows - 1);
      if (end_row < span.start_row) continue;
      const float y = pad + span.start_row * cell_h;
      const float h = static_cast<float>(end_row - span.start_row + 1) * cell_h;
      const QColor& color =
          span.exit_code == 0 ? ok_color : (span.exit_code > 0 ? fail_color : unknown_color);
      append_quad(bg_quads, 0.0f, y, 2.0f, h, color);
    }
  }

  // Resolve glyph requests against the tinted atlas. If the tinted atlas
  // overflows mid-frame it clears itself; restart the pass from scratch.
  std::vector<GlyphQuad> glyph_quads;
  glyph_quads.reserve(requests.size());
  for (int attempt = 0; attempt < 4; ++attempt) {
    glyph_quads.clear();
    const std::uint64_t gen_before = tinted_->generation();
    bool restart = false;
    for (const auto& req : requests) {
      const GlyphInfo info =
          tinted_->ensure(*font_, req.font, req.glyph_id, req.subpixel, req.color);
      if (tinted_->generation() != gen_before) {
        restart = true;
        break;
      }
      if (!info.valid || info.atlas_w <= 0 || info.atlas_h <= 0) continue;
      GlyphQuad q;
      q.x = req.x + static_cast<float>(info.bearing_x) * inv_dpr;
      q.y = req.row_y + ascent_logical - static_cast<float>(info.bearing_y) * inv_dpr;
      q.w = static_cast<float>(info.atlas_w) * inv_dpr;
      q.h = static_cast<float>(info.atlas_h) * inv_dpr;
      q.u0 = static_cast<float>(info.atlas_x) / static_cast<float>(tinted_->atlas().width());
      q.v0 = static_cast<float>(info.atlas_y) / static_cast<float>(tinted_->atlas().height());
      q.u1 = static_cast<float>(info.atlas_x + info.atlas_w) /
             static_cast<float>(tinted_->atlas().width());
      q.v1 = static_cast<float>(info.atlas_y + info.atlas_h) /
             static_cast<float>(tinted_->atlas().height());
      glyph_quads.push_back(q);
    }
    if (!restart) break;
  }

  // Upload the tinted atlas when its generation changed or when new glyphs
  // were tinted into it since the last upload (write() marks it dirty;
  // generation alone only changes on clear(), which would leave glyphs
  // first appearing after the first frame permanently invisible). The
  // RootNode owns the texture so it is released on the render thread.
  if (root->texture == nullptr || root->generation != tinted_->generation() ||
      tinted_->atlas().is_dirty()) {
    const GlyphAtlas& atlas = tinted_->atlas();
    QImage image(atlas.pixels(), atlas.width(), atlas.height(), atlas.width() * 4,
                 QImage::Format_RGBA8888_Premultiplied);
    QSGTexture* tex = win->createTextureFromImage(image, QQuickWindow::TextureHasAlphaChannel);
    if (tex != nullptr) {
      tex->setFiltering(QSGTexture::Nearest);
      QSGTexture* old_texture = root->texture;
      root->texture = tex;
      root->generation = tinted_->generation();
      tinted_->atlas().clear_dirty();
      auto* mat = static_cast<QSGTextureMaterial*>(glyph_node->material());
      mat->setTexture(tex);
      glyph_node->markDirty(QSGNode::DirtyMaterial);
      delete old_texture;
    }
  }

  fill_colored(bg_node, bg_quads);
  fill_colored(fg_node, fg_quads);

  {
    QSGGeometry* geom = glyph_node->geometry();
    geom->allocate(static_cast<int>(glyph_quads.size()) * 6);
    auto* v = geom->vertexDataAsTexturedPoint2D();
    int i = 0;
    for (const auto& q : glyph_quads) {
      const float x0 = q.x;
      const float y0 = q.y;
      const float x1 = q.x + q.w;
      const float y1 = q.y + q.h;
      v[i++].set(x0, y0, q.u0, q.v0);
      v[i++].set(x0, y1, q.u0, q.v1);
      v[i++].set(x1, y0, q.u1, q.v0);
      v[i++].set(x1, y0, q.u1, q.v0);
      v[i++].set(x0, y1, q.u0, q.v1);
      v[i++].set(x1, y1, q.u1, q.v1);
    }
    glyph_node->markDirty(QSGNode::DirtyGeometry);
  }

  return root;
}

void TerminalView::releaseResources() {
  // The scene-graph RootNode owns the atlas texture and releases it on the
  // render thread when the node tree is destroyed; nothing to do here.
}

// ---------------------------------------------------------------------------
// Keyboard / IME
// ---------------------------------------------------------------------------

void TerminalView::focusTerminal() { forceActiveFocus(Qt::MouseFocusReason); }

void TerminalView::keyPressEvent(QKeyEvent* event) {
  if (!session_) {
    event->ignore();
    return;
  }
  const Qt::KeyboardModifiers mods = event->modifiers();
  const bool ctrl = mods.testFlag(Qt::ControlModifier);
  const bool shift = mods.testFlag(Qt::ShiftModifier);
  const int key = event->key();

  // Clipboard shortcuts.
  if (ctrl && shift && key == Qt::Key_C) {
    copySelection();
    event->accept();
    return;
  }
  if ((ctrl && shift && key == Qt::Key_V) || (shift && !ctrl && key == Qt::Key_Insert)) {
    pasteFromClipboard();
    event->accept();
    return;
  }
  if (ctrl && !shift && key == Qt::Key_Insert) {
    copySelection();
    event->accept();
    return;
  }

  // Shift+PageUp/PageDown scroll the scrollback.
  if (shift && !ctrl && !mods.testFlag(Qt::AltModifier) && key == Qt::Key_PageUp) {
    scrollBy(std::max(1, rows_));
    event->accept();
    return;
  }
  if (shift && !ctrl && !mods.testFlag(Qt::AltModifier) && key == Qt::Key_PageDown) {
    scrollBy(-std::max(1, rows_));
    event->accept();
    return;
  }

  sendKeyToSession(event);
  resetBlink();
  event->accept();
}

void TerminalView::sendKeyToSession(const QKeyEvent* event) {
  if (!session_) return;
  vtcore::Modes modes;
  if (snapshot_) modes = snapshot_->modes;

  const Qt::KeyboardModifiers mods = event->modifiers();
  const bool keypad = mods.testFlag(Qt::KeypadModifier);
  const bool group_switch = mods.testFlag(Qt::GroupSwitchModifier);
  bool ctrl = mods.testFlag(Qt::ControlModifier) && !group_switch;
  bool alt = (mods.testFlag(Qt::AltModifier) || mods.testFlag(Qt::MetaModifier)) && !group_switch;
  const bool shift = mods.testFlag(Qt::ShiftModifier);
  const int key = event->key();

  auto make = [&](vtcore::Key k, char32_t cp = 0) {
    vtcore::KeyInput in;
    in.key = k;
    in.codepoint = cp;
    in.ctrl = ctrl;
    in.alt = alt;
    in.shift = shift;
    return in;
  };
  auto send = [&](const std::string& bytes) {
    if (!bytes.empty())
      session_->write(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())));
  };

  vtcore::Key vk = vtcore::Key::None;
  switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter: vk = keypad ? vtcore::Key::KeypadEnter : vtcore::Key::Enter; break;
    case Qt::Key_Tab: vk = vtcore::Key::Tab; break;
    case Qt::Key_Backtab: vk = vtcore::Key::Tab; break;
    case Qt::Key_Backspace: vk = vtcore::Key::Backspace; break;
    case Qt::Key_Escape: vk = vtcore::Key::Escape; break;
    case Qt::Key_Up: vk = vtcore::Key::Up; break;
    case Qt::Key_Down: vk = vtcore::Key::Down; break;
    case Qt::Key_Left: vk = vtcore::Key::Left; break;
    case Qt::Key_Right: vk = vtcore::Key::Right; break;
    case Qt::Key_Home: vk = vtcore::Key::Home; break;
    case Qt::Key_End: vk = vtcore::Key::End; break;
    case Qt::Key_PageUp: vk = vtcore::Key::PageUp; break;
    case Qt::Key_PageDown: vk = vtcore::Key::PageDown; break;
    case Qt::Key_Insert: vk = vtcore::Key::Insert; break;
    case Qt::Key_Delete: vk = vtcore::Key::Delete; break;
    case Qt::Key_F1: vk = vtcore::Key::F1; break;
    case Qt::Key_F2: vk = vtcore::Key::F2; break;
    case Qt::Key_F3: vk = vtcore::Key::F3; break;
    case Qt::Key_F4: vk = vtcore::Key::F4; break;
    case Qt::Key_F5: vk = vtcore::Key::F5; break;
    case Qt::Key_F6: vk = vtcore::Key::F6; break;
    case Qt::Key_F7: vk = vtcore::Key::F7; break;
    case Qt::Key_F8: vk = vtcore::Key::F8; break;
    case Qt::Key_F9: vk = vtcore::Key::F9; break;
    case Qt::Key_F10: vk = vtcore::Key::F10; break;
    case Qt::Key_F11: vk = vtcore::Key::F11; break;
    case Qt::Key_F12: vk = vtcore::Key::F12; break;
    default: {
      if (keypad) {
        if (key >= Qt::Key_0 && key <= Qt::Key_9) {
          vk = static_cast<vtcore::Key>(static_cast<int>(vtcore::Key::Keypad0) + (key - Qt::Key_0));
        } else {
          switch (key) {
            case Qt::Key_Asterisk: vk = vtcore::Key::KeypadMultiply; break;
            case Qt::Key_Plus: vk = vtcore::Key::KeypadPlus; break;
            case Qt::Key_Comma: vk = vtcore::Key::KeypadComma; break;
            case Qt::Key_Minus: vk = vtcore::Key::KeypadMinus; break;
            case Qt::Key_Period: vk = vtcore::Key::KeypadPeriod; break;
            case Qt::Key_Slash: vk = vtcore::Key::KeypadDivide; break;
            case Qt::Key_Equal: vk = vtcore::Key::KeypadEqual; break;
            default: break;
          }
        }
      }
      break;
    }
  }

  if (vk != vtcore::Key::None) {
    if (key == Qt::Key_Backtab) {
      vtcore::KeyInput in = make(vk);
      in.shift = true;
      send(vtcore::encode_key(in, modes));
    } else {
      send(vtcore::encode_key(make(vk), modes));
    }
    return;
  }

  const QString text = event->text();
  if (text.isEmpty()) return;
  const QList<uint32_t> ucs = text.toUcs4();
  if (ucs.isEmpty()) return;
  char32_t cp = static_cast<char32_t>(ucs.first());

  // Ctrl+letter: derive the base letter from the key so modifyOtherKeys and
  // legacy control mapping behave predictably regardless of event->text().
  if (ctrl && !alt) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
      cp = static_cast<char32_t>('a' + (key - Qt::Key_A));
    } else if (cp < 0x20) {
      // Already a C0 control character: send it directly.
      QByteArray out;
      if (alt) out.append('\x1b');
      out.append(static_cast<char>(cp));
      session_->write(out);
      return;
    } else if (key == Qt::Key_Space || key == Qt::Key_At || key == Qt::Key_2) {
      cp = '@';
    } else if (key == Qt::Key_BracketLeft || key == Qt::Key_3) {
      cp = '[';
    } else if (key == Qt::Key_Backslash || key == Qt::Key_4) {
      cp = '\\';
    } else if (key == Qt::Key_BracketRight || key == Qt::Key_5) {
      cp = ']';
    } else if (key == Qt::Key_AsciiCircum || key == Qt::Key_6) {
      cp = '^';
    } else if (key == Qt::Key_Underscore || key == Qt::Key_Minus || key == Qt::Key_7) {
      cp = '_';
    } else if (key == Qt::Key_Question || key == Qt::Key_Slash) {
      cp = '?';
    }
  }
  send(vtcore::encode_key(make(vtcore::Key::Char, cp), modes));
}

void TerminalView::inputMethodEvent(QInputMethodEvent* event) {
  if (!session_) {
    event->ignore();
    return;
  }
  if (!event->commitString().isEmpty()) {
    session_->write(event->commitString().toUtf8());
    resetBlink();
  }
  if (preedit_text_ != event->preeditString()) {
    preedit_text_ = event->preeditString();
    preedit_cursor_ = event->replacementStart();
    emit preeditChanged();
    update();
  }
  event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const {
  switch (query) {
    case Qt::ImEnabled: return true;
    case Qt::ImCursorRectangle: {
      const int row = snapshot_ ? snapshot_->cursor.row + snapshot_->scroll_offset : 0;
      const int col = snapshot_ ? snapshot_->cursor.col : 0;
      return QRectF(cellPosition(row, col), QSizeF(cellWidth(), cellHeight()));
    }
    case Qt::ImAnchorRectangle: return inputMethodQuery(Qt::ImCursorRectangle);
    case Qt::ImSurroundingText: return QString();
    case Qt::ImCurrentSelection: return QString();
    case Qt::ImCursorPosition:
    case Qt::ImAnchorPosition: return 0;
    case Qt::ImHints: return static_cast<int>(Qt::ImhNoPredictiveText);
    default: return QQuickItem::inputMethodQuery(query);
  }
}

// ---------------------------------------------------------------------------
// Clipboard & paste
// ---------------------------------------------------------------------------

void TerminalView::copySelection() {
  if (session_) session_->copySelection();
}

void TerminalView::copyLastOutput() {
  if (session_) session_->copyLastOutput();
}

void TerminalView::clearSelection() {
  if (session_) session_->clearSelection();
}

void TerminalView::pasteFromClipboard() {
  if (QGuiApplication::clipboard() == nullptr) return;
  const QString text = QGuiApplication::clipboard()->text(QClipboard::Clipboard);
  if (!text.isEmpty()) pasteText(text);
}

void TerminalView::pasteText(const QString& text) {
  if (text.isEmpty()) return;
  if (confirm_multiline_paste_ && text.contains(QLatin1Char('\n'))) {
    pending_paste_ = text;
    if (!has_pending_paste_) {
      has_pending_paste_ = true;
      emit pendingPasteChanged();
    }
    emit multiLinePasteRequested(text);
    return;
  }
  pasteTextConfirmed(text);
}

void TerminalView::pasteTextConfirmed(const QString& text) {
  if (!session_ || text.isEmpty()) return;
  session_->paste(text);
  resetBlink();
}

void TerminalView::acceptPendingPaste() {
  if (!has_pending_paste_) return;
  const QString text = pending_paste_;
  pending_paste_.clear();
  has_pending_paste_ = false;
  emit pendingPasteChanged();
  pasteTextConfirmed(text);
}

void TerminalView::rejectPendingPaste() {
  if (!has_pending_paste_) return;
  pending_paste_.clear();
  has_pending_paste_ = false;
  emit pendingPasteChanged();
}

// ---------------------------------------------------------------------------
// Selection / search helpers
// ---------------------------------------------------------------------------

void TerminalView::scrollBy(int lines) {
  if (session_) session_->scrollBy(lines);
}

void TerminalView::jumpToPrompt(int direction) {
  if (session_) session_->jumpToPrompt(direction);
}

void TerminalView::search(const QString& pattern, bool regex, bool case_sensitive) {
  if (session_) session_->search(pattern, regex, case_sensitive);
}

void TerminalView::searchNext() {
  if (session_) session_->searchNext();
}

void TerminalView::searchPrevious() {
  if (session_) session_->searchPrevious();
}

void TerminalView::clearSearch() {
  if (session_) session_->clearSearch();
}

void TerminalView::selectWordAt(int row, int col) {
  if (!session_ || !snapshot_) return;
  const std::uint64_t line = snapshot_->first_view_line + static_cast<std::uint64_t>(row);
  session_->setSelection(session::SelectionMode::Word, line, col, line, col);
}

void TerminalView::selectLineAt(int row, int col) {
  if (!session_ || !snapshot_) return;
  const std::uint64_t line = snapshot_->first_view_line + static_cast<std::uint64_t>(row);
  session_->setSelection(session::SelectionMode::Line, line, 0, line, std::max(0, cols_ - 1));
  (void)col;
}

void TerminalView::selectRange(int mode, int anchor_row, int anchor_col, int extent_row,
                               int extent_col) {
  if (!session_ || !snapshot_) return;
  const auto sel_mode = static_cast<session::SelectionMode>(std::clamp(mode, 0, 3));
  const std::uint64_t a_line =
      snapshot_->first_view_line + static_cast<std::uint64_t>(std::max(0, anchor_row));
  const std::uint64_t e_line =
      snapshot_->first_view_line + static_cast<std::uint64_t>(std::max(0, extent_row));
  session_->setSelection(sel_mode, a_line, anchor_col, e_line, extent_col);
}

// ---------------------------------------------------------------------------
// Mouse
// ---------------------------------------------------------------------------

namespace {

bool is_mouse_reporting(const std::shared_ptr<const session::Snapshot>& snap) {
  return snap && snap->modes.mouse_reporting != vtcore::MouseReporting::None;
}

vtcore::MouseButton to_vt_button(Qt::MouseButton button) {
  switch (button) {
    case Qt::LeftButton: return vtcore::MouseButton::Left;
    case Qt::MiddleButton: return vtcore::MouseButton::Middle;
    case Qt::RightButton: return vtcore::MouseButton::Right;
    default: return vtcore::MouseButton::None;
  }
}

vtcore::MouseButton pressed_vt_button(Qt::MouseButtons buttons) {
  if ((buttons & Qt::LeftButton) != 0) return vtcore::MouseButton::Left;
  if ((buttons & Qt::MiddleButton) != 0) return vtcore::MouseButton::Middle;
  if ((buttons & Qt::RightButton) != 0) return vtcore::MouseButton::Right;
  return vtcore::MouseButton::None;
}

void fill_mouse_mods(vtcore::MouseInput& in, Qt::KeyboardModifiers mods) {
  in.shift = mods.testFlag(Qt::ShiftModifier);
  in.alt = mods.testFlag(Qt::AltModifier) || mods.testFlag(Qt::MetaModifier);
  in.ctrl = mods.testFlag(Qt::ControlModifier);
}

}  // namespace

QString TerminalView::linkAt(const QPoint& cell) const {
  if (!snapshot_ || cell.x() < 0 || cell.y() < 0) return {};
  const auto& view = snapshot_->view;
  const auto row = static_cast<std::size_t>(cell.y());
  const auto col = static_cast<std::size_t>(cell.x());
  if (row >= view.size() || col >= view[row].cells.size()) return {};

  // OSC 8: the URI comes from untrusted output, so only open web and mail
  // links (file: and custom schemes could launch local handlers).
  if (const std::uint16_t link = view[row].cells[col].link; link != 0) {
    const auto it = snapshot_->links.find(link);
    if (it == snapshot_->links.end()) return {};
    const QString uri = QString::fromStdString(it->second);
    const QString scheme = QUrl(uri).scheme();
    const bool allowed = scheme == QLatin1String("http") || scheme == QLatin1String("https") ||
                         scheme == QLatin1String("mailto");
    return allowed ? uri : QString();
  }

  // Plain text: join soft-wrapped rows, then take the token under the pointer.
  std::size_t first = row;
  while (first > 0 && view[first - 1].wrapped) --first;
  std::string text;
  std::size_t pos = 0;
  for (std::size_t r = first; r < view.size(); ++r) {
    for (std::size_t c = 0; c < view[r].cells.size(); ++c) {
      const vtcore::Cell& cc = view[r].cells[c];
      if (!cc.is_continuation()) {
        if (r == row && c <= col) pos = text.size();
        vtcore::append_utf8(text, cc.codepoint != 0 ? cc.codepoint : U' ');
      }
    }
    if (!view[r].wrapped) break;
  }
  const auto is_delimiter = [](char ch) {
    return std::isspace(static_cast<unsigned char>(ch)) || ch == '"' || ch == '<' || ch == '>' ||
           ch == '`';
  };
  if (pos >= text.size() || is_delimiter(text[pos])) return {};
  std::size_t start = pos;
  while (start > 0 && !is_delimiter(text[start - 1])) --start;
  std::size_t end = pos;
  while (end < text.size() && !is_delimiter(text[end])) ++end;

  // Skip leading punctuation such as "(" or "[text](".
  const std::size_t scheme = std::min(text.find("http://", start), text.find("https://", start));
  if (scheme > pos) return {};
  std::string token = text.substr(scheme, end - scheme);
  while (!token.empty()) {
    const char last = token.back();
    if (last == ')' && std::count(token.begin(), token.end(), '(') >=
                           std::count(token.begin(), token.end(), ')')) {
      break;  // balanced, e.g. https://en.wikipedia.org/wiki/Prism_(optics)
    }
    if (std::string(".,;:!?)]}'").find(last) == std::string::npos) break;
    token.pop_back();
  }
  if (pos >= scheme + token.size()) return {};
  return QString::fromStdString(token);
}

void TerminalView::mousePressEvent(QMouseEvent* event) {
  focusTerminal();
  if (!session_ || !snapshot_) {
    event->ignore();
    return;
  }
  const QPoint cell = cellAt(event->position());
  if (cell.x() < 0) {
    event->ignore();
    return;
  }
  const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);

  // Ctrl+click opens links, even when the application grabs the mouse.
  pressed_link_.clear();
  if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::ControlModifier)) {
    pressed_link_ = linkAt(cell);
    if (!pressed_link_.isEmpty()) {
      event->accept();
      return;
    }
  }

  if (is_mouse_reporting(snapshot_) && !shift) {
    vtcore::MouseInput in;
    in.button = to_vt_button(event->button());
    in.type = vtcore::MouseEventType::Press;
    in.col = cell.x() + 1;
    in.row = cell.y() + 1;
    fill_mouse_mods(in, event->modifiers());
    const std::string bytes = vtcore::encode_mouse(snapshot_->modes, in);
    if (!bytes.empty()) {
      session_->write(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())));
    }
    pressed_button_ = event->button();
    event->accept();
    return;
  }

  if (event->button() == Qt::MiddleButton) {
    // Primary selection paste (X11 style).
    if (QGuiApplication::clipboard() != nullptr) {
      const QString text = QGuiApplication::clipboard()->text(QClipboard::Selection);
      if (!text.isEmpty()) pasteTextConfirmed(text);
    }
    event->accept();
    return;
  }
  if (event->button() != Qt::LeftButton) {
    event->accept();
    return;
  }

  if (cell == last_click_cell_ && click_timer_.isValid() && click_timer_.elapsed() < 400) {
    ++click_count_;
  } else {
    click_count_ = 1;
  }
  last_click_cell_ = cell;
  click_timer_.restart();

  pressed_button_ = Qt::LeftButton;
  dragging_ = true;
  drag_moved_ = false;
  const std::uint64_t line = snapshot_->first_view_line + static_cast<std::uint64_t>(cell.y());
  drag_anchor_line_ = line;
  drag_anchor_col_ = cell.x();

  if (event->modifiers().testFlag(Qt::AltModifier)) {
    drag_mode_ = session::SelectionMode::Block;
  } else if (click_count_ == 2) {
    drag_mode_ = session::SelectionMode::Word;
  } else if (click_count_ >= 3) {
    drag_mode_ = session::SelectionMode::Line;
  } else {
    drag_mode_ = session::SelectionMode::Char;
  }

  if (drag_mode_ == session::SelectionMode::Word) {
    session_->setSelection(drag_mode_, line, cell.x(), line, cell.x());
    drag_moved_ = true;
  } else if (drag_mode_ == session::SelectionMode::Line) {
    session_->setSelection(drag_mode_, line, 0, line, std::max(0, cols_ - 1));
    drag_moved_ = true;
  } else {
    session_->clearSelection();
  }
  resetBlink();
  event->accept();
}

void TerminalView::mouseMoveEvent(QMouseEvent* event) {
  if (!session_ || !snapshot_) {
    event->ignore();
    return;
  }
  const QPoint cell = cellAt(event->position());
  const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);

  if (is_mouse_reporting(snapshot_) && !shift && pressed_button_ != Qt::NoButton) {
    vtcore::MouseInput in;
    in.button = pressed_vt_button(event->buttons());
    in.type = vtcore::MouseEventType::Motion;
    in.col = cell.x() + 1;
    in.row = cell.y() + 1;
    fill_mouse_mods(in, event->modifiers());
    const std::string bytes = vtcore::encode_mouse(snapshot_->modes, in);
    if (!bytes.empty()) {
      session_->write(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())));
    }
    event->accept();
    return;
  }

  if (!dragging_ || cell.x() < 0) {
    event->ignore();
    return;
  }

  // Auto-scroll when dragging outside the grid vertically.
  if (event->position().y() < padding_ &&
      snapshot_->scroll_offset < static_cast<int>(snapshot_->scrollback_lines)) {
    session_->scrollBy(3);
  } else if (event->position().y() > height() - padding_ && snapshot_->scroll_offset > 0) {
    session_->scrollBy(-3);
  }

  const std::uint64_t line = snapshot_->first_view_line + static_cast<std::uint64_t>(cell.y());
  session_->setSelection(drag_mode_, drag_anchor_line_, drag_anchor_col_, line, cell.x());
  if (line != drag_anchor_line_ || cell.x() != drag_anchor_col_) drag_moved_ = true;
  resetBlink();
  event->accept();
}

void TerminalView::mouseReleaseEvent(QMouseEvent* event) {
  if (!session_ || !snapshot_) {
    event->ignore();
    return;
  }
  if (event->button() == Qt::LeftButton && !pressed_link_.isEmpty()) {
    const QString link = std::exchange(pressed_link_, QString());
    if (linkAt(cellAt(event->position())) == link) QDesktopServices::openUrl(QUrl(link));
    event->accept();
    return;
  }
  const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
  if (is_mouse_reporting(snapshot_) && !shift && pressed_button_ != Qt::NoButton) {
    const QPoint cell = cellAt(event->position());
    vtcore::MouseInput in;
    in.button = to_vt_button(pressed_button_);
    in.type = vtcore::MouseEventType::Release;
    in.col = cell.x() + 1;
    in.row = cell.y() + 1;
    fill_mouse_mods(in, event->modifiers());
    const std::string bytes = vtcore::encode_mouse(snapshot_->modes, in);
    if (!bytes.empty()) {
      session_->write(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())));
    }
    pressed_button_ = Qt::NoButton;
    event->accept();
    return;
  }
  if (pressed_button_ == Qt::LeftButton) {
    if (dragging_ && !drag_moved_ && drag_mode_ == session::SelectionMode::Char) {
      session_->clearSelection();
    } else if (copy_on_select_ && dragging_ && (drag_moved_ || click_count_ >= 2)) {
      copySelection();
    }
  }
  dragging_ = false;
  drag_moved_ = false;
  pressed_button_ = Qt::NoButton;
  event->accept();
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent* event) {
  // Click counting happens in mousePressEvent; accept to avoid a second press
  // event being synthesized by the platform.
  mousePressEvent(event);
}

void TerminalView::hoverMoveEvent(QHoverEvent* event) {
  if (!snapshot_) {
    event->ignore();
    return;
  }
  const QPoint cell = cellAt(event->position());
  if (cell.x() != hover_col_ || cell.y() != hover_row_) {
    hover_col_ = cell.x();
    hover_row_ = cell.y();

    const QString url = linkAt(cell);
    if (url != hovered_url_) {
      hovered_url_ = url;
      setCursor(url.isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
      emit linkHovered(url);
    }
  }
  event->accept();
}

void TerminalView::wheelEvent(QWheelEvent* event) {
  if (!session_ || !snapshot_) {
    event->ignore();
    return;
  }
  event->accept();
  if (event->phase() == Qt::ScrollBegin) wheel_remainder_ = QPointF();

  // Touchpads report pixel deltas in many small events: follow the finger, one
  // line per cell height. Mouse wheels report 120 angle units per notch. Qt
  // documents pixelDelta as unreliable on X11, so only angles are used there.
  const qreal cell_height = cellHeight();
  const bool pixels = !event->pixelDelta().isNull() && cell_height > 0.0 &&
                      QGuiApplication::platformName() != QLatin1String("xcb");
  const QPointF delta =
      pixels ? QPointF(event->pixelDelta()) / cell_height : QPointF(event->angleDelta()) / 120.0;
  const bool horizontal = std::abs(delta.x()) > std::abs(delta.y());

  // Adds this event to the axis remainder and returns the whole steps reached.
  const auto take_steps = [&](qreal amount) {
    qreal& remainder = horizontal ? wheel_remainder_.rx() : wheel_remainder_.ry();
    if (remainder * amount < 0.0) remainder = 0.0;  // direction change
    remainder += amount;
    const int whole = static_cast<int>(remainder);
    remainder -= whole;
    return whole;
  };

  const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
  if (is_mouse_reporting(snapshot_) && !shift) {
    const int steps = take_steps(horizontal ? delta.x() : delta.y());
    const QPoint cell = cellAt(event->position());
    vtcore::MouseInput in;
    in.type = vtcore::MouseEventType::Wheel;
    if (horizontal) {
      in.button = steps > 0 ? vtcore::MouseButton::WheelRight : vtcore::MouseButton::WheelLeft;
    } else {
      in.button = steps > 0 ? vtcore::MouseButton::WheelUp : vtcore::MouseButton::WheelDown;
    }
    in.col = cell.x() + 1;
    in.row = cell.y() + 1;
    fill_mouse_mods(in, event->modifiers());
    for (int i = 0; i < std::abs(steps); ++i) {
      const std::string bytes = vtcore::encode_mouse(snapshot_->modes, in);
      if (!bytes.empty()) {
        session_->write(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())));
      }
    }
    return;
  }

  if (horizontal) return;

  if (snapshot_->modes.alt_screen) {
    // Alternate screen without mouse reporting: wheel sends cursor keys.
    const int steps = take_steps(delta.y());
    vtcore::KeyInput in;
    in.key = steps > 0 ? vtcore::Key::Up : vtcore::Key::Down;
    for (int i = 0; i < std::abs(steps); ++i) {
      const std::string bytes = vtcore::encode_key(in, snapshot_->modes);
      session_->write(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())));
    }
    return;
  }

  if (pixels) {
    // Already continuous; animating it would lag behind the finger.
    const int lines = take_steps(delta.y());
    if (lines != 0) {
      smooth_scroll_remaining_ = 0;
      session_->scrollBy(lines);
    }
    return;
  }
  constexpr qreal kLinesPerNotch = 3.0;
  smoothScrollBy(take_steps(delta.y() * kLinesPerNotch));
}

void TerminalView::focusInEvent(QFocusEvent* event) {
  QQuickItem::focusInEvent(event);
  resetBlink();
  updateBlinkTimer();
  if (session_ && snapshot_ && snapshot_->modes.focus_events) {
    session_->write(QByteArrayLiteral("\x1b[I"));
  }
  update();
}

void TerminalView::focusOutEvent(QFocusEvent* event) {
  QQuickItem::focusOutEvent(event);
  updateBlinkTimer();
  if (session_ && snapshot_ && snapshot_->modes.focus_events) {
    session_->write(QByteArrayLiteral("\x1b[O"));
  }
  update();
}

}  // namespace prism::render
