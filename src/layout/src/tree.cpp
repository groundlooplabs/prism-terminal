// SPDX-License-Identifier: MIT
#include "prism/layout/tree.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace prism::layout {

namespace {

constexpr int kMaxJsonDepth = 256;

// ---------------------------------------------------------------------------
// Minimal JSON DOM + parser (objects, strings, numbers, bool, null).
// ---------------------------------------------------------------------------

struct JsonValue {
  enum class Type { Null, Bool, Number, String, Object };
  Type type = Type::Null;
  bool boolean = false;
  double number = 0.0;
  std::string string;
  std::map<std::string, JsonValue> object;
};

class JsonParser {
 public:
  explicit JsonParser(std::string_view input) : s_(input) {}

  bool parse(JsonValue& out) {
    skip_ws();
    if (!parse_value(out, 0)) return false;
    skip_ws();
    if (pos_ != s_.size()) {
      return fail("trailing characters after JSON value");
    }
    return true;
  }

  const std::string& error() const { return error_; }

 private:
  void skip_ws() {
    while (pos_ < s_.size()) {
      const char c = s_[pos_];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  bool fail(const std::string& msg) {
    if (error_.empty()) {
      error_ = msg + " at offset " + std::to_string(pos_);
    }
    return false;
  }

  bool parse_value(JsonValue& out, int depth) {
    if (depth > kMaxJsonDepth) return fail("JSON nesting too deep");
    skip_ws();
    if (pos_ >= s_.size()) return fail("unexpected end of JSON");
    const char c = s_[pos_];
    if (c == '{') return parse_object(out, depth);
    if (c == '"') {
      out.type = JsonValue::Type::String;
      return parse_string(out.string);
    }
    if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
    if (s_.substr(pos_, 4) == "true") {
      pos_ += 4;
      out.type = JsonValue::Type::Bool;
      out.boolean = true;
      return true;
    }
    if (s_.substr(pos_, 5) == "false") {
      pos_ += 5;
      out.type = JsonValue::Type::Bool;
      out.boolean = false;
      return true;
    }
    if (s_.substr(pos_, 4) == "null") {
      pos_ += 4;
      out.type = JsonValue::Type::Null;
      return true;
    }
    return fail("unexpected character in JSON value");
  }

  bool parse_object(JsonValue& out, int depth) {
    out.type = JsonValue::Type::Object;
    ++pos_;  // '{'
    skip_ws();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      return true;
    }
    for (;;) {
      skip_ws();
      if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected object key string");
      std::string key;
      if (!parse_string(key)) return false;
      skip_ws();
      if (pos_ >= s_.size() || s_[pos_] != ':') return fail("expected ':' after object key");
      ++pos_;
      JsonValue value;
      if (!parse_value(value, depth + 1)) return false;
      out.object[std::move(key)] = std::move(value);
      skip_ws();
      if (pos_ >= s_.size()) return fail("unterminated object");
      if (s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      return fail("expected ',' or '}' in object");
    }
  }

  bool parse_string(std::string& out) {
    if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected string");
    ++pos_;
    out.clear();
    while (pos_ < s_.size()) {
      const char c = s_[pos_++];
      if (c == '"') return true;
      if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
      if (c != '\\') {
        out.push_back(c);
        continue;
      }
      if (pos_ >= s_.size()) return fail("unterminated escape");
      const char esc = s_[pos_++];
      switch (esc) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          if (pos_ + 4 > s_.size()) return fail("truncated \\u escape");
          unsigned int code = 0;
          for (int i = 0; i < 4; ++i) {
            const char h = s_[pos_++];
            code <<= 4;
            if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
            else return fail("invalid hex digit in \\u escape");
          }
          if (code < 0x80) {
            out.push_back(static_cast<char>(code));
          } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          } else {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          }
          break;
        }
        default: return fail("unknown escape sequence");
      }
    }
    return fail("unterminated string");
  }

  bool parse_number(JsonValue& out) {
    const char* first = s_.data() + pos_;
    const char* last = s_.data() + s_.size();
    const auto res = std::from_chars(first, last, out.number);
    if (res.ec != std::errc()) return fail("invalid JSON number");
    pos_ += static_cast<std::size_t>(res.ptr - first);
    out.type = JsonValue::Type::Number;
    return true;
  }

  std::string_view s_;
  std::size_t pos_ = 0;
  std::string error_;
};

/// Locale-independent: printf would write a decimal comma (invalid JSON) under
/// locales such as ro_RO or de_DE.
std::string format_ratio(float ratio) {
  std::array<char, 32> buf{};
  const auto res = std::to_chars(buf.data(), buf.data() + buf.size(), static_cast<double>(ratio),
                                 std::chars_format::general, 6);
  return std::string(buf.data(), res.ptr);
}

bool parse_u32(const JsonValue& v, std::uint32_t& out) {
  if (v.type != JsonValue::Type::Number) return false;
  if (!(v.number >= 0.0) || v.number > 4294967295.0) return false;
  if (std::floor(v.number) != v.number) return false;
  out = static_cast<std::uint32_t>(v.number);
  return true;
}

}  // namespace

// ===========================================================================
// Impl
// ===========================================================================

struct Tree::Impl {
  struct Node {
    std::uint32_t id = 0;
    bool leaf = false;
    bool alive = false;
    std::uint32_t session = 0;
    SplitDir dir = SplitDir::Horizontal;
    float ratio = 0.5F;
    std::uint32_t first = 0;
    std::uint32_t second = 0;
    std::uint32_t parent = 0;
  };

  struct UndoState {
    bool valid = false;
    std::vector<Node> nodes;
    std::uint32_t root = 0;
    std::uint32_t focused = 0;
    std::uint32_t zoomed = 0;
    std::uint32_t closed_session = 0;
  };

  std::vector<Node> nodes;
  std::uint32_t root = 0;
  std::uint32_t focused = 0;
  std::uint32_t zoomed = 0;
  UndoState undo;

  Node* node(std::uint32_t id) {
    if (id == 0 || id > nodes.size()) return nullptr;
    Node& n = nodes[id - 1];
    return n.alive ? &n : nullptr;
  }
  const Node* node(std::uint32_t id) const {
    if (id == 0 || id > nodes.size()) return nullptr;
    const Node& n = nodes[id - 1];
    return n.alive ? &n : nullptr;
  }

  std::uint32_t create_leaf(std::uint32_t session) {
    Node n;
    n.id = static_cast<std::uint32_t>(nodes.size()) + 1;
    n.leaf = true;
    n.alive = true;
    n.session = session;
    nodes.push_back(n);
    return n.id;
  }

  std::uint32_t create_split(SplitDir dir, std::uint32_t first, std::uint32_t second,
                             std::uint32_t parent) {
    Node n;
    n.id = static_cast<std::uint32_t>(nodes.size()) + 1;
    n.leaf = false;
    n.alive = true;
    n.dir = dir;
    n.ratio = 0.5F;
    n.first = first;
    n.second = second;
    n.parent = parent;
    nodes.push_back(n);
    return n.id;
  }

  std::uint32_t first_leaf(std::uint32_t id) const {
    const Node* n = node(id);
    while (n != nullptr && !n->leaf) {
      n = node(n->first);
    }
    return n != nullptr ? n->id : 0;
  }

  void collect_leaves(std::uint32_t id, std::vector<NodeId>& out) const {
    const Node* n = node(id);
    if (n == nullptr) return;
    if (n->leaf) {
      out.push_back(NodeId{id});
      return;
    }
    collect_leaves(n->first, out);
    collect_leaves(n->second, out);
  }

  void collect_rects(std::uint32_t id, float x, float y, float w, float h,
                     std::vector<std::pair<std::uint32_t, std::array<float, 4>>>& out) const {
    const Node* n = node(id);
    if (n == nullptr) return;
    if (n->leaf) {
      out.push_back({id, {x, y, w, h}});
      return;
    }
    if (n->dir == SplitDir::Horizontal) {
      const float w1 = w * n->ratio;
      collect_rects(n->first, x, y, w1, h, out);
      collect_rects(n->second, x + w1, y, w - w1, h, out);
    } else {
      const float h1 = h * n->ratio;
      collect_rects(n->first, x, y, w, h1, out);
      collect_rects(n->second, x, y + h1, w, h - h1, out);
    }
  }

  bool session_in_use(std::uint32_t session) const {
    for (const auto& n : nodes) {
      if (n.alive && n.leaf && n.session == session) return true;
    }
    return false;
  }

  bool close_impl(std::uint32_t leaf_id, bool record_undo) {
    Node* leaf = node(leaf_id);
    if (leaf == nullptr || !leaf->leaf) return false;
    const std::uint32_t closed_session = leaf->session;
    if (record_undo) {
      undo.valid = true;
      undo.nodes = nodes;
      undo.root = root;
      undo.focused = focused;
      undo.zoomed = zoomed;
      undo.closed_session = closed_session;
    }
    const std::uint32_t parent_id = leaf->parent;
    leaf->alive = false;
    if (parent_id == 0) {
      // Last leaf: the tree becomes empty.
      root = 0;
      focused = 0;
      zoomed = 0;
      return true;
    }
    Node* parent = node(parent_id);
    if (parent == nullptr) return false;
    const std::uint32_t sibling = parent->first == leaf_id ? parent->second : parent->first;
    const std::uint32_t grand = parent->parent;
    Node* sib = node(sibling);
    if (sib != nullptr) sib->parent = grand;
    if (grand == 0) {
      root = sibling;
    } else {
      Node* gp = node(grand);
      if (gp != nullptr) {
        if (gp->first == parent_id) gp->first = sibling;
        else if (gp->second == parent_id) gp->second = sibling;
      }
    }
    parent->alive = false;
    if (focused == leaf_id || node(focused) == nullptr) {
      focused = first_leaf(sibling);
    }
    if (zoomed == leaf_id || node(zoomed) == nullptr) zoomed = 0;
    return true;
  }

  void write_node(std::uint32_t id, std::string& out) const {
    const Node* n = node(id);
    if (n == nullptr) {
      out += "null";
      return;
    }
    if (n->leaf) {
      out += "{\"session\":";
      out += std::to_string(n->session);
      out += '}';
      return;
    }
    out += "{\"dir\":\"";
    out += n->dir == SplitDir::Horizontal ? 'h' : 'v';
    out += "\",\"ratio\":";
    out += format_ratio(n->ratio);
    out += ",\"first\":";
    write_node(n->first, out);
    out += ",\"second\":";
    write_node(n->second, out);
    out += '}';
  }

  std::uint32_t session_of_leaf(std::uint32_t id) const {
    const Node* n = node(id);
    return (n != nullptr && n->leaf) ? n->session : 0;
  }
};

// ===========================================================================
// Tree implementation
// ===========================================================================

Tree::Tree(std::uint32_t root_session) : impl_(std::make_unique<Impl>()) {
  if (root_session != 0) {
    const std::uint32_t id = impl_->create_leaf(root_session);
    impl_->root = id;
    impl_->focused = id;
  }
}

Tree::~Tree() = default;

Tree::Tree(const Tree& other) : impl_(std::make_unique<Impl>(*other.impl_)) {}
Tree& Tree::operator=(const Tree& other) {
  if (this != &other) *impl_ = *other.impl_;
  return *this;
}
Tree::Tree(Tree&&) noexcept = default;
Tree& Tree::operator=(Tree&&) noexcept = default;

bool Tree::empty() const { return impl_->root == 0 || impl_->node(impl_->root) == nullptr; }
NodeId Tree::root() const { return NodeId{impl_->root}; }
NodeId Tree::focused() const { return NodeId{impl_->focused}; }
bool Tree::is_leaf(NodeId node) const {
  const Impl::Node* n = impl_->node(node.value);
  return n != nullptr && n->leaf;
}
std::uint32_t Tree::session(NodeId node) const { return impl_->session_of_leaf(node.value); }
NodeId Tree::leaf_for_session(std::uint32_t session) const {
  if (session == 0) return {};
  for (const auto& n : impl_->nodes) {
    if (n.alive && n.leaf && n.session == session) return NodeId{n.id};
  }
  return {};
}
NodeId Tree::parent(NodeId node) const {
  const Impl::Node* n = impl_->node(node.value);
  return n != nullptr ? NodeId{n->parent} : NodeId{};
}
SplitDir Tree::split_dir(NodeId node) const {
  const Impl::Node* n = impl_->node(node.value);
  return n != nullptr ? n->dir : SplitDir::Horizontal;
}
NodeId Tree::first_child(NodeId node) const {
  const Impl::Node* n = impl_->node(node.value);
  return (n != nullptr && !n->leaf) ? NodeId{n->first} : NodeId{};
}
NodeId Tree::second_child(NodeId node) const {
  const Impl::Node* n = impl_->node(node.value);
  return (n != nullptr && !n->leaf) ? NodeId{n->second} : NodeId{};
}
float Tree::ratio(NodeId node) const {
  const Impl::Node* n = impl_->node(node.value);
  return n != nullptr ? n->ratio : 0.5F;
}

std::vector<NodeId> Tree::leaves() const {
  std::vector<NodeId> out;
  if (!empty()) impl_->collect_leaves(impl_->root, out);
  return out;
}

int Tree::leaf_count() const { return static_cast<int>(leaves().size()); }

NodeId Tree::split(NodeId leaf, SplitDir dir, std::uint32_t new_session) {
  Impl::Node* n = impl_->node(leaf.value);
  if (n == nullptr || !n->leaf) return {};
  if (new_session == 0 || impl_->session_in_use(new_session)) return {};
  const std::uint32_t leaf_id = leaf.value;
  const std::uint32_t parent_id = n->parent;
  const std::uint32_t second = impl_->create_leaf(new_session);
  const std::uint32_t internal = impl_->create_split(dir, leaf_id, second, parent_id);
  Impl::Node* leaf_node = impl_->node(leaf_id);
  leaf_node->parent = internal;
  Impl::Node* second_node = impl_->node(second);
  second_node->parent = internal;
  if (parent_id == 0) {
    impl_->root = internal;
  } else {
    Impl::Node* parent = impl_->node(parent_id);
    if (parent->first == leaf_id) parent->first = internal;
    else if (parent->second == leaf_id) parent->second = internal;
  }
  impl_->focused = second;
  if (impl_->zoomed == leaf_id) impl_->zoomed = 0;
  return NodeId{internal};
}

bool Tree::close(NodeId leaf) { return impl_->close_impl(leaf.value, true); }
bool Tree::close_permanent(NodeId leaf) { return impl_->close_impl(leaf.value, false); }

bool Tree::move_focus(Direction dir) {
  if (impl_->focused == 0 || !is_leaf(NodeId{impl_->focused})) return false;
  std::vector<std::pair<std::uint32_t, std::array<float, 4>>> rects;
  impl_->collect_rects(impl_->root, 0.0F, 0.0F, 10000.0F, 10000.0F, rects);
  if (rects.size() <= 1) return false;

  std::array<float, 4> cur{};
  bool found = false;
  for (const auto& [id, r] : rects) {
    if (id == impl_->focused) {
      cur = r;
      found = true;
      break;
    }
  }
  if (!found) return false;
  const float eps = 1e-3F;

  std::uint32_t best_id = 0;
  float best_gap = 1e30F;
  float best_overlap = -1.0F;
  for (const auto& [id, r] : rects) {
    if (id == impl_->focused) continue;
    float gap = 0.0F;
    float overlap = 0.0F;
    switch (dir) {
      case Direction::Right:
        if (r[0] + eps < cur[0] + cur[2]) continue;
        gap = std::max(0.0F, r[0] - (cur[0] + cur[2]));
        overlap = std::max(0.0F, std::min(cur[1] + cur[3], r[1] + r[3]) - std::max(cur[1], r[1]));
        break;
      case Direction::Left:
        if (r[0] + r[2] > cur[0] + eps) continue;
        gap = std::max(0.0F, cur[0] - (r[0] + r[2]));
        overlap = std::max(0.0F, std::min(cur[1] + cur[3], r[1] + r[3]) - std::max(cur[1], r[1]));
        break;
      case Direction::Down:
        if (r[1] + eps < cur[1] + cur[3]) continue;
        gap = std::max(0.0F, r[1] - (cur[1] + cur[3]));
        overlap = std::max(0.0F, std::min(cur[0] + cur[2], r[0] + r[2]) - std::max(cur[0], r[0]));
        break;
      case Direction::Up:
        if (r[1] + r[3] > cur[1] + eps) continue;
        gap = std::max(0.0F, cur[1] - (r[1] + r[3]));
        overlap = std::max(0.0F, std::min(cur[0] + cur[2], r[0] + r[2]) - std::max(cur[0], r[0]));
        break;
    }
    const bool candidate_beats =
        best_id == 0 || gap < best_gap - eps ||
        (std::abs(gap - best_gap) <= eps && overlap > best_overlap + eps) ||
        (std::abs(gap - best_gap) <= eps && std::abs(overlap - best_overlap) <= eps &&
         id < best_id);
    if (candidate_beats) {
      best_id = id;
      best_gap = gap;
      best_overlap = overlap;
    }
  }
  if (best_id == 0) return false;
  impl_->focused = best_id;
  if (impl_->zoomed != 0 && impl_->zoomed != best_id) impl_->zoomed = 0;
  return true;
}

bool Tree::resize(NodeId split_node, float delta) {
  const Impl::Node* n = impl_->node(split_node.value);
  if (n == nullptr || n->leaf || !std::isfinite(delta)) return false;
  const float next = std::clamp(n->ratio + delta, kMinRatio, kMaxRatio);
  impl_->nodes[split_node.value - 1].ratio = next;
  return true;
}

bool Tree::set_ratio(NodeId split_node, float ratio) {
  const Impl::Node* n = impl_->node(split_node.value);
  if (n == nullptr || n->leaf || !std::isfinite(ratio)) return false;
  impl_->nodes[split_node.value - 1].ratio = std::clamp(ratio, kMinRatio, kMaxRatio);
  return true;
}

void Tree::zoom(NodeId leaf) {
  if (!is_leaf(leaf)) {
    impl_->zoomed = 0;
    return;
  }
  if (impl_->zoomed == leaf.value) {
    impl_->zoomed = 0;
  } else {
    impl_->zoomed = leaf.value;
    impl_->focused = leaf.value;
  }
}

NodeId Tree::zoomed() const { return NodeId{impl_->zoomed}; }

bool Tree::focus(NodeId leaf) {
  if (!is_leaf(leaf)) return false;
  impl_->focused = leaf.value;
  return true;
}

bool Tree::can_undo_close() const { return impl_->undo.valid; }
std::uint32_t Tree::undo_session() const {
  return impl_->undo.valid ? impl_->undo.closed_session : 0;
}

NodeId Tree::undo_close() {
  if (!impl_->undo.valid) return {};
  impl_->nodes = impl_->undo.nodes;
  impl_->root = impl_->undo.root;
  impl_->focused = impl_->undo.focused;
  impl_->zoomed = impl_->undo.zoomed;
  impl_->undo.valid = false;
  return NodeId{impl_->focused};
}

void Tree::clear_undo() {
  impl_->undo.valid = false;
  impl_->undo.closed_session = 0;
  impl_->undo.nodes.clear();
}

std::string Tree::to_json() const {
  std::string out;
  out.reserve(128);
  out += "{\"version\":1,\"focused\":";
  out += std::to_string(impl_->session_of_leaf(impl_->focused));
  out += ",\"zoomed\":";
  out += std::to_string(impl_->session_of_leaf(impl_->zoomed));
  out += ",\"root\":";
  if (empty()) out += "null";
  else impl_->write_node(impl_->root, out);
  out += '}';
  return out;
}

std::optional<Tree> Tree::from_json(std::string_view json, std::string* error) {
  auto set_error = [error](const std::string& msg) {
    if (error != nullptr) *error = msg;
  };
  JsonValue doc;
  JsonParser parser(json);
  if (!parser.parse(doc)) {
    set_error("invalid JSON: " + parser.error());
    return std::nullopt;
  }
  if (doc.type != JsonValue::Type::Object) {
    set_error("root must be a JSON object");
    return std::nullopt;
  }
  const auto version_it = doc.object.find("version");
  std::uint32_t version = 0;
  if (version_it == doc.object.end() || !parse_u32(version_it->second, version) ||
      version != 1) {
    set_error("unsupported or missing version (expected 1)");
    return std::nullopt;
  }

  Tree tree;  // starts empty
  std::set<std::uint32_t> used_sessions;

  // Recursive builder.
  std::string build_error;
  auto build = [&](const JsonValue& v, std::uint32_t parent, auto&& self) -> std::uint32_t {
    if (v.type != JsonValue::Type::Object) {
      build_error = "node must be an object";
      return 0;
    }
    const auto sess_it = v.object.find("session");
    const auto dir_it = v.object.find("dir");
    if (sess_it != v.object.end()) {
      std::uint32_t session = 0;
      if (!parse_u32(sess_it->second, session) || session == 0) {
        build_error = "leaf session must be a positive integer";
        return 0;
      }
      if (!used_sessions.insert(session).second) {
        build_error = "duplicate session id " + std::to_string(session);
        return 0;
      }
      const std::uint32_t id = tree.impl_->create_leaf(session);
      tree.impl_->nodes[id - 1].parent = parent;
      return id;
    }
    if (dir_it == v.object.end() || dir_it->second.type != JsonValue::Type::String ||
        (dir_it->second.string != "h" && dir_it->second.string != "v")) {
      build_error = "split node requires dir \"h\" or \"v\"";
      return 0;
    }
    const SplitDir dir =
        dir_it->second.string == "h" ? SplitDir::Horizontal : SplitDir::Vertical;
    float ratio = 0.5F;
    const auto ratio_it = v.object.find("ratio");
    if (ratio_it != v.object.end()) {
      if (ratio_it->second.type != JsonValue::Type::Number ||
          !std::isfinite(ratio_it->second.number)) {
        build_error = "ratio must be a number";
        return 0;
      }
      ratio = static_cast<float>(ratio_it->second.number);
      if (ratio < kMinRatio - 1e-6F || ratio > kMaxRatio + 1e-6F) {
        build_error = "ratio out of range";
        return 0;
      }
      ratio = std::clamp(ratio, kMinRatio, kMaxRatio);
    }
    const auto first_it = v.object.find("first");
    const auto second_it = v.object.find("second");
    if (first_it == v.object.end() || second_it == v.object.end()) {
      build_error = "split node requires first and second children";
      return 0;
    }
    const std::uint32_t internal = tree.impl_->create_split(dir, 0, 0, parent);
    const std::uint32_t first = self(first_it->second, internal, self);
    if (first == 0) return 0;
    const std::uint32_t second = self(second_it->second, internal, self);
    if (second == 0) return 0;
    Impl::Node* n = tree.impl_->node(internal);
    n->first = first;
    n->second = second;
    n->ratio = ratio;
    return internal;
  };

  const auto root_it = doc.object.find("root");
  if (root_it == doc.object.end()) {
    set_error("missing root");
    return std::nullopt;
  }
  if (root_it->second.type == JsonValue::Type::Null) {
    tree.impl_->root = 0;
  } else {
    const std::uint32_t root_id = build(root_it->second, 0, build);
    if (root_id == 0) {
      set_error(build_error.empty() ? "invalid root node" : build_error);
      return std::nullopt;
    }
    tree.impl_->root = root_id;
  }

  auto lookup_leaf = [&](const char* key, std::uint32_t& out) -> bool {
    out = 0;
    const auto it = doc.object.find(key);
    if (it == doc.object.end()) return true;
    std::uint32_t session = 0;
    if (!parse_u32(it->second, session)) {
      set_error(std::string(key) + " must be an integer");
      return false;
    }
    if (session == 0) return true;
    const NodeId leaf = tree.leaf_for_session(session);
    if (!leaf) {
      set_error(std::string(key) + " references unknown session " + std::to_string(session));
      return false;
    }
    out = leaf.value;
    return true;
  };
  if (!lookup_leaf("focused", tree.impl_->focused)) return std::nullopt;
  if (tree.impl_->focused == 0 && tree.impl_->root != 0) {
    tree.impl_->focused = tree.impl_->first_leaf(tree.impl_->root);
  }
  if (!lookup_leaf("zoomed", tree.impl_->zoomed)) return std::nullopt;
  if (error != nullptr) error->clear();
  return tree;
}

}  // namespace prism::layout
