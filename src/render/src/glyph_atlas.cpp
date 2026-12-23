// SPDX-License-Identifier: MIT
#include "prism/render/glyph_atlas.hpp"

#include <algorithm>
#include <cstring>

namespace prism::render {

GlyphAtlas::GlyphAtlas(int width, int height, int padding)
    : width_(std::max(1, width)),
      height_(std::max(1, height)),
      padding_(std::max(0, padding)),
      pixels_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4, 0) {}

bool GlyphAtlas::allocate(int w, int h, int& x, int& y) {
  if (w <= 0 || h <= 0) {
    x = 0;
    y = 0;
    return true;
  }
  if (w > width_ || h > height_) return false;
  if (shelf_x_ + w > width_) {
    // Start a new shelf.
    shelf_y_ += shelf_height_ + padding_;
    shelf_x_ = 0;
    shelf_height_ = 0;
  }
  if (shelf_y_ + h > height_) return false;
  x = shelf_x_;
  y = shelf_y_;
  shelf_x_ += w + padding_;
  shelf_height_ = std::max(shelf_height_, h);
  used_height_ = std::max(used_height_, y + h);
  return true;
}

void GlyphAtlas::clear() {
  std::fill(pixels_.begin(), pixels_.end(), 0);
  shelf_x_ = 0;
  shelf_y_ = 0;
  shelf_height_ = 0;
  used_height_ = 0;
  ++generation_;
  dirty_ = true;
}

void GlyphAtlas::write(int x, int y, int w, int h, const std::uint8_t* rgba) {
  if (w <= 0 || h <= 0 || rgba == nullptr) return;
  if (x < 0 || y < 0 || x + w > width_ || y + h > height_) return;
  for (int row = 0; row < h; ++row) {
    std::uint8_t* dst = pixels_.data() + (static_cast<std::size_t>(y + row) * width_ + x) * 4;
    std::memcpy(dst, rgba + static_cast<std::size_t>(row) * w * 4,
                static_cast<std::size_t>(w) * 4);
  }
  dirty_ = true;
}

}  // namespace prism::render
