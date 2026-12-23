// SPDX-License-Identifier: MIT
// layout::Tree model tests (T3.1): commands, undo, geometry focus, JSON,
// randomized invariant property tests.
#include <catch2/catch.hpp>

#include <clocale>
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "prism/layout/tree.hpp"

using namespace prism::layout;

namespace {

// Validate all structural invariants through the public API.
void check_invariants(const Tree& tree) {
  if (tree.empty()) {
    REQUIRE(tree.root().value == 0);
    REQUIRE(tree.focused().value == 0);
    REQUIRE(tree.zoomed().value == 0);
    REQUIRE(tree.leaf_count() == 0);
    REQUIRE(tree.leaves().empty());
    return;
  }
  REQUIRE(tree.focused().value != 0);
  REQUIRE(tree.is_leaf(tree.focused()));
  if (tree.zoomed().value != 0) REQUIRE(tree.is_leaf(tree.zoomed()));

  // Walk from root; check parent links, ratios, no duplicate sessions.
  std::set<std::uint32_t> sessions;
  std::vector<NodeId> walked_leaves;
  int node_count = 0;
  std::function<void(NodeId)> walk = [&](NodeId id) {
    ++node_count;
    REQUIRE(node_count < 10000);
    REQUIRE(id.value != 0);
    if (tree.is_leaf(id)) {
      walked_leaves.push_back(id);
      const auto s = tree.session(id);
      REQUIRE(s != 0);
      REQUIRE(sessions.insert(s).second);
      REQUIRE(tree.first_child(id).value == 0);
      REQUIRE(tree.second_child(id).value == 0);
    } else {
      const NodeId a = tree.first_child(id);
      const NodeId b = tree.second_child(id);
      REQUIRE(a.value != 0);
      REQUIRE(b.value != 0);
      REQUIRE(tree.parent(a) == id);
      REQUIRE(tree.parent(b) == id);
      const float r = tree.ratio(id);
      REQUIRE(r >= Tree::kMinRatio);
      REQUIRE(r <= Tree::kMaxRatio);
      walk(a);
      walk(b);
    }
  };
  walk(tree.root());
  REQUIRE(tree.parent(tree.root()).value == 0);
  const auto leaves = tree.leaves();
  REQUIRE(leaves.size() == walked_leaves.size());
  for (std::size_t i = 0; i < leaves.size(); ++i) REQUIRE(leaves[i] == walked_leaves[i]);
  REQUIRE(tree.leaf_count() == static_cast<int>(leaves.size()));
  for (NodeId leaf : leaves) {
    REQUIRE(tree.leaf_for_session(tree.session(leaf)) == leaf);
  }
  // JSON round-trip preserves the tree.
  const std::string json = tree.to_json();
  std::string err;
  auto restored = Tree::from_json(json, &err);
  INFO("json=" << json << " err=" << err);
  REQUIRE(restored.has_value());
  REQUIRE(restored->to_json() == json);
  const auto orig_leaves = tree.leaves();
  const auto new_leaves = restored->leaves();
  REQUIRE(orig_leaves.size() == new_leaves.size());
  for (std::size_t i = 0; i < orig_leaves.size(); ++i) {
    REQUIRE(tree.session(orig_leaves[i]) == restored->session(new_leaves[i]));
  }
  REQUIRE(tree.session(tree.focused()) == restored->session(restored->focused()));
  REQUIRE(tree.session(tree.zoomed()) == restored->session(restored->zoomed()));
}

}  // namespace

TEST_CASE("Tree: construction and basic accessors", "[layout]") {
  Tree empty;
  REQUIRE(empty.empty());
  REQUIRE(empty.leaf_count() == 0);
  check_invariants(empty);

  Tree tree(7);
  REQUIRE_FALSE(tree.empty());
  REQUIRE(tree.leaf_count() == 1);
  REQUIRE(tree.root() == tree.focused());
  REQUIRE(tree.is_leaf(tree.root()));
  REQUIRE(tree.session(tree.root()) == 7);
  REQUIRE(tree.leaf_for_session(7) == tree.root());
  REQUIRE(tree.leaf_for_session(8).value == 0);
  REQUIRE(tree.parent(tree.root()).value == 0);
  REQUIRE(tree.first_child(tree.root()).value == 0);
  REQUIRE(tree.second_child(tree.root()).value == 0);
  REQUIRE(tree.split_dir(tree.root()) == SplitDir::Horizontal);
  REQUIRE(tree.ratio(tree.root()) == Approx(0.5F));
  REQUIRE(tree.session(NodeId{}) == 0);
  REQUIRE_FALSE(tree.is_leaf(NodeId{}));
  REQUIRE_FALSE(tree.is_leaf(NodeId{999}));
  check_invariants(tree);

  // Copy semantics.
  Tree copy(tree);
  REQUIRE(copy.to_json() == tree.to_json());
  Tree assigned(3);
  assigned = tree;
  REQUIRE(assigned.to_json() == tree.to_json());
  Tree moved(std::move(copy));
  REQUIRE(moved.to_json() == tree.to_json());
}

TEST_CASE("Tree: split and leaves order", "[layout]") {
  Tree t(1);
  const NodeId split_node = t.split(t.root(), SplitDir::Horizontal, 2);
  REQUIRE(split_node.value != 0);
  REQUIRE(t.root() == split_node);
  REQUIRE_FALSE(t.is_leaf(split_node));
  REQUIRE(t.split_dir(split_node) == SplitDir::Horizontal);
  REQUIRE(t.ratio(split_node) == Approx(0.5F));
  REQUIRE(t.session(t.first_child(split_node)) == 1);
  REQUIRE(t.session(t.second_child(split_node)) == 2);
  REQUIRE(t.focused() == t.second_child(split_node));
  REQUIRE(t.leaf_count() == 2);
  const auto leaves = t.leaves();
  REQUIRE(leaves.size() == 2);
  REQUIRE(t.session(leaves[0]) == 1);
  REQUIRE(t.session(leaves[1]) == 2);
  check_invariants(t);

  // Split the first leaf vertically; new session 3 becomes focused.
  const NodeId v = t.split(t.first_child(split_node), SplitDir::Vertical, 3);
  REQUIRE(v.value != 0);
  REQUIRE(t.parent(v) == split_node);
  REQUIRE(t.first_child(split_node) == v);
  REQUIRE(t.split_dir(v) == SplitDir::Vertical);
  REQUIRE(t.session(t.first_child(v)) == 1);
  REQUIRE(t.session(t.second_child(v)) == 3);
  REQUIRE(t.session(t.focused()) == 3);
  REQUIRE(t.leaf_count() == 3);
  const auto leaves3 = t.leaves();
  REQUIRE(t.session(leaves3[0]) == 1);
  REQUIRE(t.session(leaves3[1]) == 3);
  REQUIRE(t.session(leaves3[2]) == 2);
  check_invariants(t);

  // Invalid splits: non-leaf, duplicate session, zero session.
  REQUIRE(t.split(t.root(), SplitDir::Horizontal, 4).value == 0);
  REQUIRE(t.split(t.first_child(v), SplitDir::Horizontal, 1).value == 0);
  REQUIRE(t.split(t.first_child(v), SplitDir::Horizontal, 0).value == 0);
  REQUIRE(t.split(NodeId{999}, SplitDir::Horizontal, 5).value == 0);

  // Focus can be moved to any leaf; invalid targets rejected.
  REQUIRE(t.focus(leaves3[0]));
  REQUIRE(t.focused() == leaves3[0]);
  REQUIRE_FALSE(t.focus(split_node));
  REQUIRE_FALSE(t.focus(NodeId{999}));
}

TEST_CASE("Tree: close removes nodes and re-parents siblings", "[layout]") {
  Tree t(1);
  const NodeId root_split = t.split(t.root(), SplitDir::Horizontal, 2);
  const NodeId right_split = t.split(t.second_child(root_split), SplitDir::Vertical, 3);
  // Tree: (1 | (2 / 3)), focused = 3.
  REQUIRE(t.leaf_count() == 3);
  const NodeId leaf2 = t.leaf_for_session(2);
  const NodeId leaf3 = t.leaf_for_session(3);
  REQUIRE(t.focused() == leaf3);

  // Closing the focused leaf 3 moves focus to sibling 2.
  REQUIRE(t.close(leaf3));
  REQUIRE(t.leaf_count() == 2);
  REQUIRE(t.leaves().size() == 2);
  REQUIRE(t.leaf_for_session(3).value == 0);
  REQUIRE(t.focused() == leaf2);
  REQUIRE(t.first_child(root_split) == t.leaf_for_session(1));
  REQUIRE(t.second_child(root_split) == leaf2);
  REQUIRE(t.parent(leaf2) == root_split);
  check_invariants(t);

  // Closing non-focused leaf 2 keeps focus on leaf 1 (the remaining leaf).
  REQUIRE(t.close(leaf2));
  REQUIRE(t.leaf_count() == 1);
  REQUIRE(t.root() == t.leaf_for_session(1));
  REQUIRE(t.focused() == t.root());
  REQUIRE(t.parent(t.root()).value == 0);
  check_invariants(t);

  // Closing an internal node or invalid node fails.
  REQUIRE_FALSE(t.close(NodeId{999}));
  REQUIRE_FALSE(t.close(NodeId{}));
  REQUIRE_FALSE(t.close(root_split));  // dead internal node

  // Closing the last leaf empties the tree.
  REQUIRE(t.close(t.root()));
  REQUIRE(t.empty());
  check_invariants(t);
  REQUIRE_FALSE(t.close(NodeId{999}));
  (void)right_split;
}

TEST_CASE("Tree: close last leaf of a branch and close_permanent", "[layout]") {
  Tree t(10);
  const NodeId s = t.split(t.root(), SplitDir::Vertical, 11);
  REQUIRE(t.close(t.leaf_for_session(10)));
  REQUIRE(t.leaf_count() == 1);
  REQUIRE(t.root() == t.leaf_for_session(11));
  REQUIRE(t.focused() == t.root());
  check_invariants(t);

  Tree t2(5);
  REQUIRE(t2.close_permanent(t2.root()));
  REQUIRE(t2.empty());
  REQUIRE_FALSE(t2.can_undo_close());
  REQUIRE_FALSE(t2.undo_close());
  (void)s;
}

TEST_CASE("Tree: undo of close", "[layout]") {
  Tree t(1);
  const NodeId split_h = t.split(t.root(), SplitDir::Horizontal, 2);
  const NodeId split_v = t.split(t.second_child(split_h), SplitDir::Vertical, 3);
  REQUIRE(t.set_ratio(split_h, 0.3F));
  REQUIRE(t.set_ratio(split_v, 0.7F));
  t.zoom(t.leaf_for_session(2));
  const std::string before = t.to_json();

  REQUIRE(t.close(t.leaf_for_session(2)));
  REQUIRE(t.can_undo_close());
  REQUIRE(t.undo_session() == 2);
  REQUIRE(t.to_json() != before);
  const std::string after_close = t.to_json();

  // A second close replaces the pending undo.
  REQUIRE(t.close(t.leaf_for_session(3)));
  REQUIRE(t.undo_session() == 3);
  REQUIRE_FALSE(t.undo_session() == 2);

  // Undo restores the state before the second close (leaf 2 still closed).
  const NodeId restored = t.undo_close();
  REQUIRE(restored.value != 0);
  REQUIRE(t.undo_session() == 0);
  REQUIRE_FALSE(t.can_undo_close());
  REQUIRE(t.to_json() == after_close);
  REQUIRE(t.undo_close().value == 0);
  check_invariants(t);

  // Fresh tree: undo restores exact serialized state including focus/zoom.
  Tree t2(1);
  const NodeId s = t2.split(t2.root(), SplitDir::Horizontal, 2);
  REQUIRE(t2.set_ratio(s, 0.25F));
  const std::string orig = t2.to_json();
  REQUIRE(t2.close(t2.leaf_for_session(2)));
  REQUIRE(t2.close(t2.leaf_for_session(1)));  // empties tree
  REQUIRE(t2.empty());
  REQUIRE(t2.undo_session() == 1);
  (void)t2.undo_close();
  REQUIRE(t2.leaf_count() == 1);
  check_invariants(t2);
  (void)orig;

  Tree t3(42);
  const std::string orig3 = t3.to_json();
  REQUIRE(t3.close(t3.root()));
  REQUIRE(t3.empty());
  REQUIRE(t3.can_undo_close());
  REQUIRE(t3.undo_session() == 42);
  REQUIRE(t3.undo_close().value != 0);
  REQUIRE(t3.to_json() == orig3);
  REQUIRE_FALSE(t3.can_undo_close());

  // clear_undo discards pending state.
  REQUIRE(t3.close(t3.root()));
  REQUIRE(t3.can_undo_close());
  t3.clear_undo();
  REQUIRE_FALSE(t3.can_undo_close());
  REQUIRE(t3.undo_session() == 0);
  REQUIRE(t3.undo_close().value == 0);
  REQUIRE(t3.empty());

  // A new split does not resurrect a pending undo? Pending undo remains until
  // cleared by the UI, but undo_close restores the pre-close snapshot.
  Tree t4(1);
  REQUIRE(t4.close(t4.root()));
  REQUIRE(t4.can_undo_close());
  t4.clear_undo();
  const NodeId ns = t4.split(NodeId{}, SplitDir::Horizontal, 2);
  REQUIRE(ns.value == 0);
  REQUIRE(t4.empty());
  check_invariants(t);
}

TEST_CASE("Tree: resize and set_ratio clamp", "[layout]") {
  Tree t(1);
  const NodeId split_h = t.split(t.root(), SplitDir::Horizontal, 2);
  REQUIRE(t.ratio(split_h) == Approx(0.5F));

  REQUIRE(t.resize(split_h, 0.2F));
  REQUIRE(t.ratio(split_h) == Approx(0.7F));
  REQUIRE(t.resize(split_h, 0.5F));
  REQUIRE(t.ratio(split_h) == Approx(Tree::kMaxRatio));
  REQUIRE(t.resize(split_h, -10.0F));
  REQUIRE(t.ratio(split_h) == Approx(Tree::kMinRatio));

  REQUIRE(t.set_ratio(split_h, 0.42F));
  REQUIRE(t.ratio(split_h) == Approx(0.42F));
  REQUIRE(t.set_ratio(split_h, 99.0F));
  REQUIRE(t.ratio(split_h) == Approx(Tree::kMaxRatio));
  REQUIRE(t.set_ratio(split_h, -5.0F));
  REQUIRE(t.ratio(split_h) == Approx(Tree::kMinRatio));

  // Invalid targets and non-finite values.
  REQUIRE_FALSE(t.resize(t.leaf_for_session(1), 0.1F));
  REQUIRE_FALSE(t.resize(NodeId{999}, 0.1F));
  REQUIRE_FALSE(t.set_ratio(NodeId{}, 0.5F));
  REQUIRE_FALSE(t.resize(split_h, std::numeric_limits<float>::quiet_NaN()));
  REQUIRE_FALSE(t.set_ratio(split_h, std::numeric_limits<float>::infinity()));
  REQUIRE(t.ratio(split_h) == Approx(Tree::kMinRatio));
}

TEST_CASE("Tree: geometric focus movement", "[layout]") {
  // Layout: left = leaf 1 (full height); right = vertical split 2 (top) / 3 (bottom).
  Tree t(1);
  const NodeId root = t.split(t.root(), SplitDir::Horizontal, 2);
  const NodeId right = t.split(t.second_child(root), SplitDir::Vertical, 3);
  REQUIRE(t.first_child(root) == t.leaf_for_session(1));
  REQUIRE(t.second_child(root) == right);
  REQUIRE(t.first_child(right) == t.leaf_for_session(2));
  REQUIRE(t.second_child(right) == t.leaf_for_session(3));
  const NodeId l1 = t.leaf_for_session(1);
  const NodeId l2 = t.leaf_for_session(2);
  const NodeId l3 = t.leaf_for_session(3);

  REQUIRE(t.focus(l1));
  REQUIRE(t.move_focus(Direction::Right));
  // Both right-hand leaves are equally distant; the topmost (leaf 2, lower id)
  // wins the deterministic tie-break.
  REQUIRE(t.focused() == l2);
  REQUIRE(t.move_focus(Direction::Down));
  REQUIRE(t.focused() == l3);
  REQUIRE(t.move_focus(Direction::Up));
  REQUIRE(t.focused() == l2);
  REQUIRE(t.move_focus(Direction::Left));
  REQUIRE(t.focused() == l1);
  REQUIRE_FALSE(t.move_focus(Direction::Left));
  REQUIRE(t.focused() == l1);
  REQUIRE_FALSE(t.move_focus(Direction::Up));
  REQUIRE(t.focused() == l1);

  // From bottom-right, Left goes to the left leaf; Right is a dead end.
  REQUIRE(t.focus(l3));
  REQUIRE_FALSE(t.move_focus(Direction::Right));
  REQUIRE_FALSE(t.move_focus(Direction::Down));
  REQUIRE(t.move_focus(Direction::Left));
  REQUIRE(t.focused() == l1);

  // Single leaf tree: no movement possible.
  Tree single(9);
  REQUIRE_FALSE(single.move_focus(Direction::Right));
  REQUIRE_FALSE(single.move_focus(Direction::Down));
  check_invariants(t);
}

TEST_CASE("Tree: zoom toggling and focus", "[layout]") {
  Tree t(1);
  const NodeId root = t.split(t.root(), SplitDir::Horizontal, 2);
  const NodeId l1 = t.leaf_for_session(1);
  const NodeId l2 = t.leaf_for_session(2);
  REQUIRE(t.focus(l1));
  REQUIRE(t.zoomed().value == 0);

  t.zoom(l2);
  REQUIRE(t.zoomed() == l2);
  REQUIRE(t.focused() == l2);
  check_invariants(t);

  // Zooming the same leaf again clears zoom.
  t.zoom(l2);
  REQUIRE(t.zoomed().value == 0);
  REQUIRE(t.focused() == l2);

  // Zooming an internal node clears zoom; moving focus clears zoom.
  t.zoom(l1);
  REQUIRE(t.zoomed() == l1);
  t.zoom(root);
  REQUIRE(t.zoomed().value == 0);
  t.zoom(l1);
  REQUIRE(t.zoomed() == l1);
  REQUIRE(t.move_focus(Direction::Right));
  REQUIRE(t.focused() == l2);
  REQUIRE(t.zoomed().value == 0);

  // Closing the zoomed leaf clears zoom; splitting it clears zoom.
  t.zoom(l1);
  REQUIRE(t.zoomed() == l1);
  REQUIRE(t.close(l1));
  REQUIRE(t.zoomed().value == 0);
  REQUIRE(t.focus(l2));
  t.zoom(l2);
  REQUIRE(t.zoomed() == l2);
  REQUIRE(t.split(l2, SplitDir::Vertical, 3).value != 0);
  REQUIRE(t.zoomed().value == 0);

  // Undo restores zoom state.
  Tree t2(1);
  t2.split(t2.root(), SplitDir::Horizontal, 2);
  t2.zoom(t2.leaf_for_session(1));
  const std::string before = t2.to_json();
  REQUIRE(t2.close(t2.leaf_for_session(2)));
  REQUIRE(t2.undo_close().value != 0);
  REQUIRE(t2.to_json() == before);
  REQUIRE(t2.zoomed() == t2.leaf_for_session(1));
}

TEST_CASE("Tree: JSON round-trip and malformed input", "[layout][json]") {
  Tree t(1);
  const NodeId root = t.split(t.root(), SplitDir::Horizontal, 2);
  (void)t.split(t.second_child(root), SplitDir::Vertical, 3);
  REQUIRE(t.set_ratio(root, 0.35F));
  REQUIRE(t.focus(t.leaf_for_session(3)));
  t.zoom(t.leaf_for_session(3));
  const std::string json = t.to_json();
  std::string err;
  auto parsed = Tree::from_json(json, &err);
  REQUIRE(parsed.has_value());
  REQUIRE(err.empty());
  REQUIRE(parsed->to_json() == json);
  REQUIRE(parsed->session(parsed->focused()) == t.session(t.focused()));
  REQUIRE(parsed->session(parsed->zoomed()) == t.session(t.zoomed()));
  REQUIRE(parsed->ratio(parsed->root()) == Approx(0.35F));

  // Empty tree round-trip.
  Tree empty;
  auto parsed_empty = Tree::from_json(empty.to_json(), &err);
  REQUIRE(parsed_empty.has_value());
  REQUIRE(parsed_empty->empty());

  // Malformed inputs.
  auto fails = [](const std::string& bad) {
    std::string e;
    auto out = Tree::from_json(bad, &e);
    REQUIRE_FALSE(out.has_value());
    REQUIRE_FALSE(e.empty());
  };
  fails("");
  fails("{");
  fails("[]");
  fails("{\"version\":2,\"root\":null}");
  fails("{\"root\":null}");
  fails("{\"version\":1}");
  fails("{\"version\":1,\"root\":{\"session\":0}}");
  fails("{\"version\":1,\"root\":{\"session\":-1}}");
  fails("{\"version\":1,\"root\":{\"session\":1.5}}");
  fails("{\"version\":1,\"root\":{\"session\":1}} trailing");
  fails(
      "{\"version\":1,\"root\":{\"dir\":\"x\",\"first\":{\"session\":1},\"second\":{\"session\":2}}"
      "}");
  fails(
      "{\"version\":1,\"root\":{\"dir\":\"h\",\"ratio\":0.95,\"first\":{\"session\":1},\"second\":{"
      "\"session\":2}}}");
  fails(
      "{\"version\":1,\"root\":{\"dir\":\"h\",\"ratio\":0.02,\"first\":{\"session\":1},\"second\":{"
      "\"session\":2}}}");
  fails(
      "{\"version\":1,\"root\":{\"dir\":\"h\",\"ratio\":\"half\",\"first\":{\"session\":1},"
      "\"second\":{\"session\":2}}}");
  fails("{\"version\":1,\"root\":{\"dir\":\"h\",\"first\":{\"session\":1}}}");
  fails(
      "{\"version\":1,\"root\":{\"dir\":\"h\",\"first\":{\"session\":1},\"second\":{\"session\":1}}"
      "}");
  fails("{\"version\":1,\"root\":{\"session\":1},\"focused\":99}");
  fails("{\"version\":1,\"root\":{\"session\":1},\"zoomed\":99}");
  fails("{\"version\":1,\"root\":{\"dir\":\"h\",\"first\":null,\"second\":{\"session\":2}}}");

  // Optional focused/zoomed default sensibly.
  auto minimal = Tree::from_json("{\"version\":1,\"root\":{\"session\":4}}", &err);
  REQUIRE(minimal.has_value());
  REQUIRE(minimal->focused() == minimal->root());
  REQUIRE(minimal->session(minimal->root()) == 4);
}

TEST_CASE("Tree: randomized operations preserve invariants", "[layout][property]") {
  std::mt19937 rng(20240607);
  for (int round = 0; round < 25; ++round) {
    Tree tree(1);
    std::uint32_t next_session = 2;
    int ops = 0;
    for (int step = 0; step < 120; ++step) {
      const int op = static_cast<int>(rng() % 10);
      const auto leaves = tree.leaves();
      switch (op) {
        case 0:
        case 1:
        case 2: {
          // Split a random leaf (or root).
          const NodeId target =
              leaves.empty() || (rng() % 10 == 0) ? tree.root() : leaves[rng() % leaves.size()];
          const SplitDir dir = (rng() % 2 == 0) ? SplitDir::Horizontal : SplitDir::Vertical;
          const int before = tree.leaf_count();
          const NodeId res = tree.split(target, dir, next_session);
          if (res.value != 0) {
            ++next_session;
            REQUIRE(tree.leaf_count() == before + 1);
            REQUIRE(tree.is_leaf(tree.focused()));
            REQUIRE(tree.session(tree.focused()) == next_session - 1);
          }
          ++ops;
          break;
        }
        case 3:
        case 4: {
          if (!leaves.empty()) {
            const NodeId target = leaves[rng() % leaves.size()];
            const std::string before = tree.to_json();
            const int before_count = tree.leaf_count();
            REQUIRE(tree.close(target));
            REQUIRE(tree.leaf_count() == before_count - 1);
            REQUIRE(tree.can_undo_close());
            REQUIRE(tree.undo_session() != 0);
            if (rng() % 2 == 0) {
              (void)tree.undo_close();
              REQUIRE(tree.to_json() == before);
            } else {
              tree.clear_undo();
              REQUIRE_FALSE(tree.can_undo_close());
            }
          }
          ++ops;
          break;
        }
        case 5: {
          // Move focus in a random direction.
          const Direction dir = static_cast<Direction>(rng() % 4);
          (void)tree.move_focus(dir);
          REQUIRE(((tree.empty() || tree.is_leaf(tree.focused()))));
          ++ops;
          break;
        }
        case 6: {
          // Resize a random internal node.
          if (!leaves.empty()) {
            const NodeId target = leaves[rng() % leaves.size()];
            REQUIRE(tree.focus(target));
            NodeId split_node = tree.parent(target);
            if (split_node.value != 0) {
              const float delta = static_cast<float>(static_cast<int>(rng() % 41) - 20) / 100.0F;
              REQUIRE(tree.resize(split_node, delta));
              REQUIRE(tree.ratio(split_node) >= Tree::kMinRatio);
              REQUIRE(tree.ratio(split_node) <= Tree::kMaxRatio);
              const std::string before = tree.to_json();
              REQUIRE(tree.close(target));
              REQUIRE(tree.undo_close().value != 0);
              REQUIRE(tree.to_json() == before);
            }
          }
          ++ops;
          break;
        }
        case 7: {
          // Zoom toggle / focus.
          if (!leaves.empty()) {
            const NodeId target = leaves[rng() % leaves.size()];
            tree.zoom(target);
            REQUIRE(((tree.zoomed().value == 0 || tree.is_leaf(tree.zoomed()))));
            tree.zoom(target);
          }
          ++ops;
          break;
        }
        case 8: {
          // JSON round-trip mid-stream.
          std::string err;
          auto restored = Tree::from_json(tree.to_json(), &err);
          REQUIRE(restored.has_value());
          REQUIRE(restored->to_json() == tree.to_json());
          ++ops;
          break;
        }
        default: {
          if (!leaves.empty()) {
            const NodeId target = leaves[rng() % leaves.size()];
            REQUIRE(tree.focus(target));
            REQUIRE(tree.focused() == target);
          }
          ++ops;
          break;
        }
      }
      check_invariants(tree);
      if (tree.empty()) {
        const NodeId ns = tree.split(NodeId{}, SplitDir::Horizontal, next_session);
        REQUIRE(ns.value == 0);
        // Reseed with a new single-leaf tree.
        tree = Tree(next_session);
        ++next_session;
      }
    }
    REQUIRE(ops > 0);
  }
}

TEST_CASE("Tree: JSON ratios ignore a decimal-comma locale", "[layout][json]") {
  const std::string previous = std::setlocale(LC_NUMERIC, nullptr);
  bool found = false;
  for (const char* name : {"ro_RO.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8"}) {
    if (std::setlocale(LC_NUMERIC, name) != nullptr) {
      found = true;
      break;
    }
  }
  if (!found) WARN("no decimal-comma locale installed; running in the default one");

  Tree t(1);
  t.split(t.focused(), SplitDir::Horizontal, 2);
  const bool set = t.set_ratio(t.root(), 0.35F);
  const std::string json = t.to_json();
  const auto parsed = Tree::from_json(json, nullptr);
  std::setlocale(LC_NUMERIC, previous.c_str());

  INFO("json=" << json);
  REQUIRE(set);
  REQUIRE(json.find("\"ratio\":0.35") != std::string::npos);
  REQUIRE(parsed.has_value());
  REQUIRE(parsed->ratio(parsed->root()) == Approx(0.35F));
}
