// SPDX-License-Identifier: MIT
// Prism layout — Window > Tabs > split tree model (PLAN.md §1, M3/T3.1).
//
// Pure C++20, no Qt. A tree is either empty or a binary tree of leaves (each
// referencing one session id) and split nodes carrying a direction and a ratio
// in [kMinRatio, kMaxRatio]. One tree represents one tab's pane layout.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prism::layout {

/// Opaque node handle inside a Tree (0 == invalid).
struct NodeId {
  std::uint32_t value = 0;
  explicit operator bool() const noexcept { return value != 0; }
  friend constexpr bool operator==(const NodeId&, const NodeId&) = default;
};

/// Split direction. Horizontal places children side by side (left | right);
/// Vertical stacks them (top / bottom).
enum class SplitDir : std::uint8_t { Horizontal = 0, Vertical = 1 };

/// Focus movement direction in screen space.
enum class Direction : std::uint8_t { Left = 0, Right = 1, Up = 2, Down = 3 };

/// Split tree for one tab. Copyable value semantics (deep copy).
class Tree {
 public:
  static constexpr float kMinRatio = 0.1F;
  static constexpr float kMaxRatio = 0.9F;

  /// Create a tree with a single leaf for `root_session` (0 creates an empty
  /// tree).
  explicit Tree(std::uint32_t root_session = 0);
  ~Tree();
  Tree(const Tree&);
  Tree& operator=(const Tree&);
  Tree(Tree&&) noexcept;
  Tree& operator=(Tree&&) noexcept;

  /// True when the tree has no leaves.
  bool empty() const;
  NodeId root() const;
  NodeId focused() const;
  bool is_leaf(NodeId node) const;
  /// Session id of a leaf node (0 for invalid/internal nodes).
  std::uint32_t session(NodeId node) const;
  NodeId leaf_for_session(std::uint32_t session) const;
  /// Parent of `node` (0 for the root or an invalid node).
  NodeId parent(NodeId node) const;

  /// Internal-node accessors (valid only when node is an internal node).
  SplitDir split_dir(NodeId node) const;
  NodeId first_child(NodeId node) const;
  NodeId second_child(NodeId node) const;
  /// Split ratio (first child share) in [kMinRatio, kMaxRatio].
  float ratio(NodeId node) const;

  /// Leaves in layout order (left-to-right for horizontal splits, top-to-bottom
  /// for vertical splits).
  std::vector<NodeId> leaves() const;
  int leaf_count() const;

  // ------------------------------------------------------------- commands

  /// Split `leaf` into two children; the first keeps the old session, the
  /// second gets `new_session` and becomes focused. Returns the new split
  /// node, or {} if `leaf` is not a leaf, `new_session` is 0 or already used.
  NodeId split(NodeId leaf, SplitDir dir, std::uint32_t new_session);
  /// Close `leaf`, recording undo state (see undo_close()). If it is the last
  /// leaf the tree becomes empty. Returns true if something was removed.
  bool close(NodeId leaf);
  /// Like close() but does not record undo state.
  bool close_permanent(NodeId leaf);
  /// Move focus geometrically. Returns true if focus changed.
  bool move_focus(Direction dir);
  /// Adjust the ratio of split `split_node` by `delta` (clamped). Returns true
  /// if `split_node` is an internal node.
  bool resize(NodeId split_node, float delta);
  /// Set the ratio of split `split_node` (clamped). Returns true if valid.
  bool set_ratio(NodeId split_node, float ratio);
  /// Toggle zoom on `leaf` (focuses it). Zooming the already-zoomed leaf
  /// clears zoom. Invalid/internal nodes clear zoom.
  void zoom(NodeId leaf);
  NodeId zoomed() const;
  /// Focus `leaf` if it is a valid leaf. Returns true on success.
  bool focus(NodeId leaf);

  // ---------------------------------------------------- undo of close (T3.1)

  /// True when the last close() can be undone. The UI keeps this available for
  /// a short grace period, then calls clear_undo().
  bool can_undo_close() const;
  /// Session id of the closed leaf that undo_close() would restore (0 = none).
  std::uint32_t undo_session() const;
  /// Restore the tree to its state before the last close(). Returns the
  /// restored focused leaf, or {} when there is nothing to undo.
  NodeId undo_close();
  /// Discard pending undo state (grace period expired or a new action began).
  void clear_undo();

  /// Serialize to JSON (layout restore, T3.4).
  std::string to_json() const;
  /// Parse a tree from to_json() output. Returns nullopt and sets *error on
  /// malformed input.
  static std::optional<Tree> from_json(std::string_view json, std::string* error = nullptr);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace prism::layout
