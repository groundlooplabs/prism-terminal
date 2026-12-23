// SPDX-License-Identifier: MIT
// Prism render — CPU-side RGBA glyph atlas with shelf packing.
#pragma once

#include <cstdint>
#include <vector>

namespace prism::render {

/// Simple shelf-packing RGBA8 atlas. The renderer uploads pixels() into a
/// texture whenever generation() changes or is_dirty() is set; FontEngine
/// clears and refills the atlas when allocate() runs out of space.
class GlyphAtlas {
 public:
  explicit GlyphAtlas(int width = 1024, int height = 1024, int padding = 1);

  /// Reserve a rectangle of w x h pixels. Returns false when the atlas is
  /// full (the caller must clear() and retry). Zero-size requests succeed with
  /// x = y = 0 and consume nothing.
  bool allocate(int w, int h, int& x, int& y);

  /// Zero all pixels and reset the packer; bumps generation().
  void clear();

  /// Copy a premultiplied RGBA8 bitmap (row-major, w*h*4 bytes) into the atlas.
  void write(int x, int y, int w, int h, const std::uint8_t* rgba);

  int width() const noexcept { return width_; }
  int height() const noexcept { return height_; }
  std::uint8_t* pixels() noexcept { return pixels_.data(); }
  const std::uint8_t* pixels() const noexcept { return pixels_.data(); }

  /// Bumped on every clear(); lets the renderer know to re-upload the texture.
  std::uint64_t generation() const noexcept { return generation_; }
  /// True when pixels changed (write()/clear()) since clear_dirty(). The
  /// renderer must re-upload the texture while this is set: glyphs written
  /// after the first upload otherwise never reach the GPU (generation only
  /// changes on clear(), not on write()).
  bool is_dirty() const noexcept { return dirty_; }
  void clear_dirty() noexcept { dirty_ = false; }
  /// Highest used shelf row (for tests / diagnostics).
  int used_height() const noexcept { return used_height_; }

 private:
  int width_ = 0;
  int height_ = 0;
  int padding_ = 1;
  int shelf_x_ = 0;
  int shelf_y_ = 0;
  int shelf_height_ = 0;
  int used_height_ = 0;
  std::vector<std::uint8_t> pixels_;
  std::uint64_t generation_ = 0;
  bool dirty_ = true;
};

}  // namespace prism::render
