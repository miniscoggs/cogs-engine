// The GPU-free half of the view tree, which cogs_tests links; view_render.cpp flushes.

#include "cogs/view/view_tree.h"

#include <SDL3/SDL_log.h>

#include <algorithm>
#include <cmath>

namespace cogs::view {

namespace {

Vec2 rotated(Vec2 point, float cosine, float sine) {
    return {point.x * cosine - point.y * sine, point.x * sine + point.y * cosine};
}

// The nearest whole pixel. The bias sends a half the same way whatever rounding error it carries,
// so boxes that share an edge keep sharing it.
float whole_pixel(float pixel) { return std::floor(pixel + 0.5f + 1.0f / 1024.0f); }

// `length` pixels as a whole number of them, at least one unless there is nothing to draw.
float whole_length(float length) {
    return length > 0.0f ? std::max(whole_pixel(length), 1.0f) : length;
}

// Padding or a gap as the whole, 16-bit number of dp the solver takes.
float whole_spacing(float length) { return std::clamp(std::round(length), 0.0f, 65535.0f); }

} // namespace

ViewTree::ViewTree()
    : nodes_(memory::allocator(MemCategory::scenes)),
      layouts_(memory::allocator(MemCategory::scenes)),
      scratch_nodes_(StdAllocator<NodeHandle>(MemCategory::scenes)),
      draw_entries_(StdAllocator<DrawEntry>(MemCategory::scenes)),
      sprites_(StdAllocator<render::Sprite>(MemCategory::scenes)),
      glyphs_(StdAllocator<render::Sprite>(MemCategory::scenes)) {
    roots_[0] = nodes_.emplace();
    roots_[1] = nodes_.emplace();
}

template <class Visit> void ViewTree::walk(NodeHandle top, Visit visit) {
    NodeHandle current = top;
    while (true) {
        Node &node = *nodes_.get(current);
        if (visit(current, node) && !node.first_child.is_null()) {
            current = node.first_child;
            continue;
        }
        // climb until a node with a next sibling, without leaving top's subtree
        while (current != top) {
            const Node &climbed = *nodes_.get(current);
            if (!climbed.next_sibling.is_null()) {
                current = climbed.next_sibling;
                break;
            }
            current = climbed.parent;
        }
        if (current == top) {
            return;
        }
    }
}

NodeHandle ViewTree::create(NodeHandle parent) {
    if (!nodes_.contains(parent)) {
        nodes_.get(parent); // reports the stale handle
        return {};
    }
    const NodeHandle child = nodes_.emplace();
    append_child(parent, *nodes_.get(parent), child, *nodes_.get(child));
    return child;
}

void ViewTree::append_child(NodeHandle parent, Node &parent_node, NodeHandle child,
                            Node &child_node) {
    child_node.parent = parent;
    child_node.previous_sibling = parent_node.last_child;
    child_node.next_sibling = {};
    if (parent_node.last_child.is_null()) {
        parent_node.first_child = child;
    } else {
        nodes_.get(parent_node.last_child)->next_sibling = child;
    }
    parent_node.last_child = child;
    child_node.dirty = true;
}

void ViewTree::unlink(Node &node) {
    Node &parent = *nodes_.get(node.parent);
    if (node.previous_sibling.is_null()) {
        parent.first_child = node.next_sibling;
    } else {
        nodes_.get(node.previous_sibling)->next_sibling = node.next_sibling;
    }
    if (node.next_sibling.is_null()) {
        parent.last_child = node.previous_sibling;
    } else {
        nodes_.get(node.next_sibling)->previous_sibling = node.previous_sibling;
    }
    node.parent = node.previous_sibling = node.next_sibling = {};
}

bool ViewTree::destroy(NodeHandle node) {
    if (node == roots_[0] || node == roots_[1]) {
        SDL_Log("cogs: view: a root cannot be destroyed");
        return false;
    }
    Node *target = nodes_.get(node);
    if (target == nullptr) {
        return false;
    }
    unlink(*target);
    scratch_nodes_.clear();
    walk(node, [this](NodeHandle handle, Node &) {
        scratch_nodes_.push_back(handle);
        return true;
    });
    for (NodeHandle handle : scratch_nodes_) {
        if (const LayoutHandle layout = nodes_.get(handle)->layout; !layout.is_null()) {
            layouts_.erase(layout);
            ++layout_revision_;
        }
        nodes_.erase(handle);
    }
    return true;
}

bool ViewTree::set_parent(NodeHandle node, NodeHandle parent) {
    if (node == roots_[0] || node == roots_[1]) {
        SDL_Log("cogs: view: a root cannot be reparented");
        return false;
    }
    Node *moved = nodes_.get(node);
    if (moved == nullptr || nodes_.get(parent) == nullptr) {
        return false;
    }
    for (NodeHandle ancestor = parent; !ancestor.is_null();
         ancestor = nodes_.get(ancestor)->parent) {
        if (ancestor == node) {
            SDL_Log("cogs: view: a node cannot move under its own subtree");
            return false;
        }
    }
    unlink(*moved);
    append_child(parent, *nodes_.get(parent), node, *moved);
    if (!moved->layout.is_null()) {
        ++layout_revision_;
    }
    return true;
}

NodeHandle ViewTree::parent(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    return found == nullptr ? NodeHandle{} : found->parent;
}

std::vector<NodeHandle> ViewTree::children(NodeHandle node) const {
    std::vector<NodeHandle> result;
    const Node *found = nodes_.get(node);
    for (NodeHandle child = found == nullptr ? NodeHandle{} : found->first_child; !child.is_null();
         child = nodes_.get(child)->next_sibling) {
        result.push_back(child);
    }
    return result;
}

ViewTree::Node *ViewTree::changed(NodeHandle node) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->dirty = true;
    }
    return found;
}

bool ViewTree::set_transform(NodeHandle node, const Transform &transform) {
    Node *found = changed(node);
    if (found != nullptr) {
        found->local = transform;
    }
    return found != nullptr;
}

bool ViewTree::set_position(NodeHandle node, Vec2 position) {
    Node *found = changed(node);
    if (found != nullptr) {
        found->local.position = position;
    }
    return found != nullptr;
}

bool ViewTree::set_rotation(NodeHandle node, float rotation) {
    Node *found = changed(node);
    if (found != nullptr) {
        found->local.rotation = rotation;
    }
    return found != nullptr;
}

bool ViewTree::set_scale(NodeHandle node, Vec2 scale) {
    Node *found = changed(node);
    if (found != nullptr) {
        found->local.scale = scale;
    }
    return found != nullptr;
}

bool ViewTree::set_size(NodeHandle node, std::optional<Vec2> size) {
    Node *found = changed(node); // the box's centre moves, and with it the pivot
    if (found != nullptr) {
        found->size = size;
    }
    return found != nullptr;
}

bool ViewTree::set_opacity(NodeHandle node, float opacity) {
    Node *found = changed(node);
    if (found != nullptr) {
        found->opacity = opacity;
    }
    return found != nullptr;
}

bool ViewTree::set_visible(NodeHandle node, bool visible) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->visible = visible;
    }
    return found != nullptr;
}

bool ViewTree::set_layer(NodeHandle node, std::int32_t layer) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->layer = layer;
    }
    return found != nullptr;
}

bool ViewTree::set_interactive(NodeHandle node, bool interactive) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->interactive = interactive;
    }
    return found != nullptr;
}

bool ViewTree::set_focusable(NodeHandle node, bool focusable) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->focusable = focusable;
    }
    return found != nullptr;
}

bool ViewTree::set_inert(NodeHandle node, bool inert) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->inert = inert;
    }
    return found != nullptr;
}

bool ViewTree::set_scope(NodeHandle node, bool scope) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->scope = scope;
    }
    return found != nullptr;
}

bool ViewTree::set_sprite(NodeHandle node, const SpriteDrawable &sprite) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        set_drawable(*found, DrawableKind::Sprite);
        found->sprite = sprite;
    }
    return found != nullptr;
}

bool ViewTree::set_text(NodeHandle node, const TextStyle &style, std::string_view text) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        const TextStyle &old = found->text_style;
        if (!found->layout.is_null() &&
            (found->drawable != DrawableKind::Text || found->text != text ||
             old.font != style.font || old.size != style.size || old.wrap != style.wrap)) {
            layouts_.get(found->layout)->lines.clear(); // they are ranges of the old text
            ++layout_revision_;
        }
        found->drawable = DrawableKind::Text;
        found->text_style = style;
        found->text.assign(text);
    }
    return found != nullptr;
}

bool ViewTree::set_box(NodeHandle node, const BoxDrawable &box) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        set_drawable(*found, DrawableKind::Box);
        found->box = box;
    }
    return found != nullptr;
}

template <class AnyNode> auto &ViewTree::drawable_tint(AnyNode &node) {
    switch (node.drawable) {
    case DrawableKind::Text:
        return node.text_style.color;
    case DrawableKind::Box:
        return node.box.fill;
    default:
        return node.sprite.tint;
    }
}

bool ViewTree::set_tint(NodeHandle node, Color tint) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        drawable_tint(*found) = tint;
    }
    return found != nullptr;
}

bool ViewTree::clear_drawable(NodeHandle node) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        set_drawable(*found, DrawableKind::None);
    }
    return found != nullptr;
}

void ViewTree::set_drawable(Node &node, DrawableKind kind) {
    if (node.drawable == DrawableKind::Text && !node.layout.is_null()) {
        layouts_.get(node.layout)->lines.clear();
        ++layout_revision_;
    }
    node.drawable = kind;
    node.text.clear();
}

bool ViewTree::set_layout(NodeHandle node, const LayoutStyle &style) {
    Node *found = nodes_.get(node);
    if (found == nullptr) {
        return false;
    }
    LayoutStyle rounded = style;
    for (float *spacing : {&rounded.padding.left, &rounded.padding.top, &rounded.padding.right,
                           &rounded.padding.bottom, &rounded.gap}) {
        *spacing = whole_spacing(*spacing);
    }
    if (found->layout.is_null()) {
        found->layout = layouts_.emplace();
    } else if (layouts_.get(found->layout)->style == rounded) {
        return true;
    }
    layouts_.get(found->layout)->style = rounded;
    ++layout_revision_;
    return true;
}

bool ViewTree::clear_layout(NodeHandle node) {
    Node *found = nodes_.get(node);
    if (found != nullptr && !found->layout.is_null()) {
        layouts_.erase(found->layout);
        found->layout = {};
        ++layout_revision_;
    }
    return found != nullptr;
}

const LayoutStyle *ViewTree::layout(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    return found == nullptr || found->layout.is_null() ? nullptr
                                                       : &layouts_.get(found->layout)->style;
}

std::vector<LayoutItem> ViewTree::layout_items() {
    const auto parent_has_layout = [this](const Node &node) {
        return !node.parent.is_null() && !nodes_.get(node.parent)->layout.is_null();
    };
    scratch_nodes_.clear();
    for (NodeHandle root_handle : roots_) {
        walk(root_handle, [&](NodeHandle handle, const Node &node) {
            if (!node.layout.is_null() && !parent_has_layout(node)) {
                scratch_nodes_.push_back(handle);
            }
            return true;
        });
    }
    std::vector<LayoutItem> items;
    for (NodeHandle layout_root : scratch_nodes_) {
        walk(layout_root, [&](NodeHandle handle, const Node &node) {
            if (node.layout.is_null()) {
                return false;
            }
            NodeLayout &layout = *layouts_.get(node.layout);
            layout.depth = handle == layout_root
                               ? 0
                               : layouts_.get(nodes_.get(node.parent)->layout)->depth + 1;
            const bool is_text = node.drawable == DrawableKind::Text;
            items.push_back({handle, layout.depth, &layout.style,
                             is_text ? &node.text_style : nullptr, node.text});
            return !is_text;
        });
    }
    return items;
}

void ViewTree::set_layout_result(NodeHandle node, Vec2 position, Vec2 size,
                                 std::span<const TextLine> lines) {
    Node *found = changed(node);
    if (found != nullptr && !found->layout.is_null()) {
        found->local.position = position;
        found->size = size;
        layouts_.get(found->layout)->lines.assign(lines.begin(), lines.end());
    }
}

std::optional<Transform> ViewTree::local_transform(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    return found == nullptr ? std::nullopt : std::optional<Transform>(found->local);
}

std::optional<Vec2> ViewTree::node_size(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    return found == nullptr ? std::nullopt : found->size;
}

std::optional<float> ViewTree::opacity(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    return found == nullptr ? std::nullopt : std::optional<float>(found->opacity);
}

std::optional<Color> ViewTree::tint(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    if (found == nullptr) {
        return std::nullopt;
    }
    return drawable_tint(*found);
}

std::optional<NodeDescription> ViewTree::describe(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    if (found == nullptr) {
        return std::nullopt;
    }
    NodeDescription description;
    description.root = root_of(node);
    description.visible = found->visible;
    description.interactive = found->interactive;
    description.focusable = found->focusable;
    description.inert = found->inert;
    description.scope = found->scope;
    description.layer = found->layer;
    switch (found->drawable) {
    case DrawableKind::None:
        break;
    case DrawableKind::Sprite:
        description.sprite = &found->sprite;
        break;
    case DrawableKind::Text:
        description.text_style = &found->text_style;
        description.text = found->text;
        break;
    case DrawableKind::Box:
        description.box = &found->box;
        break;
    }
    return description;
}

std::optional<Transform> ViewTree::world_transform(NodeHandle node) {
    if (!nodes_.contains(node)) {
        nodes_.get(node); // reports the stale handle
        return std::nullopt;
    }
    update();
    return nodes_.get(node)->world;
}

std::optional<float> ViewTree::world_opacity(NodeHandle node) {
    if (!nodes_.contains(node)) {
        nodes_.get(node);
        return std::nullopt;
    }
    update();
    return nodes_.get(node)->world_opacity;
}

void ViewTree::update() {
    ++update_pass_;
    for (NodeHandle root_handle : roots_) {
        walk(root_handle, [this](NodeHandle, Node &node) {
            const Node *parent = node.parent.is_null() ? nullptr : nodes_.get(node.parent);
            if (!node.dirty && (parent == nullptr || parent->computed_pass != update_pass_)) {
                return true; // unchanged, though a descendant may have changed
            }
            Vec2 position = node.local.position;
            if (node.size) { // the box's centre is what rotation and scale leave in place
                position = {position.x + 0.5f * node.size->x, position.y + 0.5f * node.size->y};
            }
            if (parent == nullptr) {
                node.world = node.local;
                node.world.position = position;
                node.world_opacity = node.opacity;
            } else {
                const Transform &above = parent->world;
                const Vec2 scaled = {position.x * above.scale.x, position.y * above.scale.y};
                const Vec2 offset = rotated(scaled, parent->world_cosine, parent->world_sine);
                node.world.position = {above.position.x + offset.x, above.position.y + offset.y};
                node.world.rotation = above.rotation + node.local.rotation;
                node.world.scale = {above.scale.x * node.local.scale.x,
                                    above.scale.y * node.local.scale.y};
                node.world_opacity = parent->world_opacity * node.opacity;
            }
            node.world_cosine = std::cos(node.world.rotation);
            node.world_sine = std::sin(node.world.rotation);
            if (node.size) { // `position` is the box's centre so far: step back to its corner
                const Vec2 to_corner = rotated({-0.5f * node.size->x * node.world.scale.x,
                                                -0.5f * node.size->y * node.world.scale.y},
                                               node.world_cosine, node.world_sine);
                node.world.position = {node.world.position.x + to_corner.x,
                                       node.world.position.y + to_corner.y};
            }
            node.computed_pass = update_pass_;
            node.dirty = false;
            return true;
        });
    }
}

void ViewTree::set_metrics(const DisplayMetrics &metrics) {
    const DisplayMetrics old = metrics_;
    metrics_ = metrics;
    for (float *scale : {&metrics_.display_scale, &metrics_.ui_scale}) {
        if (!(*scale > 0.0f)) {
            *scale = 1.0f;
        }
    }
    if (metrics_ != old) {
        ++layout_revision_;
    }
}

Vec2 ViewTree::screen_size() const {
    return {metrics_.pixel_size.x / pixels_per_dp(), metrics_.pixel_size.y / pixels_per_dp()};
}

Rect ViewTree::safe_rect() const {
    const EdgeInsets &insets = metrics_.safe_insets;
    const Vec2 &window = metrics_.pixel_size;
    const float scale = pixels_per_dp();
    return {{insets.left / scale, insets.top / scale},
            {std::max(window.x - insets.left - insets.right, 0.0f) / scale,
             std::max(window.y - insets.top - insets.bottom, 0.0f) / scale}};
}

float ViewTree::fit_scale() const {
    if (design_size_.x <= 0.0f || design_size_.y <= 0.0f) {
        return 0.0f;
    }
    return std::min(metrics_.pixel_size.x / design_size_.x, metrics_.pixel_size.y / design_size_.y);
}

render::Camera2D ViewTree::camera(ViewRoot which) const {
    render::Camera2D result;
    result.viewport = metrics_.pixel_size;
    if (which == ViewRoot::World) {
        result.position = camera_.position;
        result.zoom = camera_.zoom * fit_scale();
    } else {
        const Vec2 size = screen_size();
        result.position = {size.x * 0.5f, size.y * 0.5f};
        result.zoom = pixels_per_dp();
    }
    return result;
}

Vec2 ViewTree::window_to_view(ViewRoot which, Vec2 pixel) const {
    return camera(which).screen_to_world(pixel);
}

ViewRoot ViewTree::root_of(NodeHandle node) const {
    NodeHandle top = node;
    for (NodeHandle above = node; !above.is_null(); above = nodes_.get(above)->parent) {
        top = above;
    }
    return top == root(ViewRoot::World) ? ViewRoot::World : ViewRoot::Screen;
}

template <class Visit> void ViewTree::walk_reachable(NodeHandle within, Visit visit) {
    const auto walk_from = [&](NodeHandle top, ViewRoot which) {
        walk(top, [&](NodeHandle handle, Node &node) {
            if (!node.visible || node.inert) {
                return false;
            }
            visit(handle, node, which);
            return true;
        });
    };
    if (!within.is_null()) {
        walk_from(within, root_of(within));
        return;
    }
    walk_from(root(ViewRoot::World), ViewRoot::World);
    walk_from(root(ViewRoot::Screen), ViewRoot::Screen);
}

NodeHandle ViewTree::top_scope() {
    NodeHandle top;
    ViewRoot top_root = ViewRoot::World;
    std::int32_t top_layer = 0;
    walk_reachable({}, [&](NodeHandle handle, const Node &node, ViewRoot which) {
        // ties go to the later node, as in drawing
        if (node.scope && (top.is_null() || which != top_root || node.layer >= top_layer)) {
            top = handle;
            top_root = which;
            top_layer = node.layer;
        }
    });
    return top;
}

bool ViewTree::box_contains(const Node &node, Vec2 point) {
    const Transform &world = node.world;
    if (!node.size || world.scale.x == 0.0f || world.scale.y == 0.0f) {
        return false;
    }
    const Vec2 local = rotated({point.x - world.position.x, point.y - world.position.y},
                               node.world_cosine, -node.world_sine);
    const Vec2 inside = {local.x / world.scale.x, local.y / world.scale.y};
    return inside.x >= 0.0f && inside.y >= 0.0f && inside.x < node.size->x &&
           inside.y < node.size->y;
}

NodeHandle ViewTree::hit_test(NodeHandle within, Vec2 pixel) {
    update();
    const Vec2 points[] = {window_to_view(ViewRoot::World, pixel),
                           window_to_view(ViewRoot::Screen, pixel)};
    NodeHandle hit;
    ViewRoot hit_root = ViewRoot::World;
    std::int32_t hit_layer = 0;
    walk_reachable(within, [&](NodeHandle handle, const Node &node, ViewRoot which) {
        if (node.interactive && (hit.is_null() || which != hit_root || node.layer >= hit_layer) &&
            box_contains(node, points[static_cast<std::size_t>(which)])) {
            hit = handle;
            hit_root = which;
            hit_layer = node.layer;
        }
    });
    return hit;
}

bool ViewTree::covers(NodeHandle node, Vec2 pixel) {
    const Node *found = nodes_.get(node);
    if (found == nullptr) {
        return false;
    }
    update();
    return !found->size || box_contains(*found, window_to_view(root_of(node), pixel));
}

bool ViewTree::can_focus(NodeHandle within, NodeHandle node) const {
    if (!nodes_.contains(node) || !nodes_.get(node)->focusable) {
        return false;
    }
    bool inside = within.is_null();
    for (NodeHandle above = node; !above.is_null(); above = nodes_.get(above)->parent) {
        const Node &ancestor = *nodes_.get(above);
        if (!ancestor.visible || ancestor.inert) {
            return false;
        }
        inside = inside || above == within;
    }
    return inside;
}

std::vector<ViewTree::FocusBox> ViewTree::focus_boxes(NodeHandle within) {
    update();
    std::vector<FocusBox> boxes;
    const render::Camera2D cameras[] = {camera(ViewRoot::World), camera(ViewRoot::Screen)};
    walk_reachable(within, [&](NodeHandle handle, const Node &node, ViewRoot which) {
        if (!node.focusable || !node.size) {
            return;
        }
        const Transform &world = node.world;
        const Vec2 size = {node.size->x * world.scale.x, node.size->y * world.scale.y};
        Vec2 low;
        Vec2 high;
        for (int corner = 0; corner < 4; ++corner) {
            const Vec2 local = {corner % 2 == 0 ? 0.0f : size.x, corner < 2 ? 0.0f : size.y};
            const Vec2 offset = rotated(local, node.world_cosine, node.world_sine);
            const Vec2 pixel = cameras[static_cast<std::size_t>(which)].world_to_screen(
                {world.position.x + offset.x, world.position.y + offset.y});
            low = corner == 0 ? pixel : Vec2{std::min(low.x, pixel.x), std::min(low.y, pixel.y)};
            high = corner == 0 ? pixel : Vec2{std::max(high.x, pixel.x), std::max(high.y, pixel.y)};
        }
        boxes.push_back({handle, {low, {high.x - low.x, high.y - low.y}}});
    });
    return boxes;
}

bool ViewTree::snaps(const Node &node, ViewRoot which) {
    return which == ViewRoot::Screen && node.size && node.world.rotation == 0.0f &&
           node.world.scale.x == 1.0f && node.world.scale.y == 1.0f;
}

render::Sprite ViewTree::box_sprite(const Node &node, ViewRoot which) const {
    const Transform &world = node.world;
    Vec2 corner = world.position;
    Vec2 size = {node.size->x * world.scale.x, node.size->y * world.scale.y};
    if (snaps(node, which)) {
        // the edges snap, not the size, so neighbours neither gap nor overlap
        const float scale = pixels_per_dp();
        const auto snap = [scale](float &start, float &length) {
            const float first = whole_pixel(start * scale);
            const float last = whole_pixel((start + length) * scale);
            start = first / scale;
            length = (length > 0.0f ? std::max(last - first, 1.0f) : 0.0f) / scale;
        };
        snap(corner.x, size.x);
        snap(corner.y, size.y);
    }
    const Vec2 to_centre =
        rotated({0.5f * size.x, 0.5f * size.y}, node.world_cosine, node.world_sine);
    render::Sprite sprite;
    sprite.position = {corner.x + to_centre.x, corner.y + to_centre.y};
    sprite.size = size;
    sprite.rotation = world.rotation;
    return sprite;
}

void ViewTree::add_sprite(const Node &node, const assets::Assets &assets, ViewRoot which,
                          std::int32_t layer, render::SpriteVector &sprites) const {
    const SpriteDrawable &drawable = node.sprite;
    render::Sprite sprite;
    if (node.size) {
        sprite = box_sprite(node, which);
    } else {
        const Transform &world = node.world;
        sprite.size = {drawable.size.x * world.scale.x, drawable.size.y * world.scale.y};
        const Vec2 centre_offset = rotated(
            {(0.5f - drawable.pivot.x) * sprite.size.x, (0.5f - drawable.pivot.y) * sprite.size.y},
            node.world_cosine, node.world_sine);
        sprite.position = {world.position.x + centre_offset.x, world.position.y + centre_offset.y};
        sprite.rotation = world.rotation;
    }
    sprite.uv = drawable.uv;
    sprite.color = drawable.tint;
    sprite.color.a *= node.world_opacity;
    sprite.layer = layer;
    sprite.texture = drawable.texture.is_null() ? nullptr : &assets.get(drawable.texture).gpu;
    sprites.push_back(sprite);
}

void ViewTree::add_box(const Node &node, ViewRoot which, std::int32_t layer,
                       render::SpriteVector &sprites) const {
    const BoxDrawable &box = node.box;
    // a border has one width, so a stretched box takes the smaller scale
    const float line_scale = std::min(std::abs(node.world.scale.x), std::abs(node.world.scale.y));
    render::Sprite sprite = box_sprite(node, which);
    sprite.shading = render::SpriteShading::Box;
    sprite.color = box.fill;
    sprite.color.a *= node.world_opacity;
    sprite.border_color = box.border_color;
    sprite.border_color.a *= node.world_opacity;
    sprite.corner_radius = box.corner_radius * line_scale;
    sprite.border_width = box.border_width * line_scale;
    if (snaps(node, which)) {
        sprite.border_width = whole_length(sprite.border_width * pixels_per_dp()) / pixels_per_dp();
    }
    sprite.layer = layer;
    sprites.push_back(sprite);
}

void ViewTree::add_text(const Node &node, const assets::Assets &assets, ViewRoot which,
                        std::int32_t layer, render::SpriteVector &sprites) {
    const TextStyle &style = node.text_style;
    if (assets.state(style.font) != assets::AssetState::Ready) {
        return;
    }
    const Vec2 box = node.size.value_or(Vec2{});
    if (node.layout.is_null()) {
        add_text_block(node, node.text, {{}, box}, assets, which, layer, sprites);
        return;
    }
    const NodeLayout &layout = *layouts_.get(node.layout);
    if (layout.lines.empty()) {
        return;
    }
    const EdgeInsets &padding = layout.style.padding;
    const Vec2 inside = {box.x - padding.left - padding.right,
                         box.y - padding.top - padding.bottom};
    const float line_height = assets.get(style.font).metrics.line_height() * style.size;
    const float first_top = padding.top + anchor_fraction(style.vertical) *
                                              (inside.y - layout.lines.back().top - line_height);
    for (const TextLine &line : layout.lines) {
        add_text_block(node, std::string_view(node.text).substr(line.begin, line.length),
                       {{padding.left, first_top + line.top}, {inside.x, line_height}}, assets,
                       which, layer, sprites);
    }
}

void ViewTree::add_text_block(const Node &node, std::string_view text, const Rect &area,
                              const assets::Assets &assets, ViewRoot which, std::int32_t layer,
                              render::SpriteVector &sprites) {
    const TextStyle &style = node.text_style;
    const assets::Font &font = assets.get(style.font);
    render::layout_text(font.metrics, text, {}, style.size, layout_);
    Vec2 anchor = {
        area.position.x + anchor_fraction(style.horizontal) * (area.size.x - layout_.size.x),
        area.position.y + anchor_fraction(style.vertical) * (area.size.y - layout_.size.y)};
    const Transform &world = node.world;
    if (snaps(node, which)) {
        // the first baseline snaps rather than the line's top: letters stand on it
        const float scale = pixels_per_dp();
        const float left = world.position.x + anchor.x;
        const float baseline = world.position.y + anchor.y + font.metrics.ascender() * style.size;
        anchor.x += whole_pixel(left * scale) / scale - left;
        anchor.y += whole_pixel(baseline * scale) / scale - baseline;
    }
    render::Sprite base;
    base.color = style.color;
    base.color.a *= node.world_opacity;
    base.layer = layer;
    glyphs_.clear();
    render::text_sprites(font.metrics, assets.get(font.atlas).gpu, layout_, style.size, base,
                         glyphs_);
    for (render::Sprite glyph : glyphs_) {
        const Vec2 local = {(glyph.position.x + anchor.x) * world.scale.x,
                            (glyph.position.y + anchor.y) * world.scale.y};
        const Vec2 offset = rotated(local, node.world_cosine, node.world_sine);
        glyph.position = {world.position.x + offset.x, world.position.y + offset.y};
        glyph.size = {glyph.size.x * world.scale.x, glyph.size.y * world.scale.y};
        glyph.rotation = world.rotation;
        sprites.push_back(glyph);
    }
}

void ViewTree::collect(ViewRoot which, const assets::Assets &assets, render::SpriteVector &sprites,
                       std::int32_t first_layer) {
    update();
    draw_entries_.clear();
    walk(root(which), [this](NodeHandle handle, Node &node) {
        if (!node.visible) {
            return false;
        }
        const bool unsized_box = node.drawable == DrawableKind::Box && !node.size;
        if (node.drawable != DrawableKind::None && !unsized_box) {
            draw_entries_.push_back(
                {node.layer, static_cast<std::uint32_t>(draw_entries_.size()), handle});
        }
        return true;
    });
    std::sort(draw_entries_.begin(), draw_entries_.end(),
              [](const DrawEntry &left, const DrawEntry &right) {
                  return left.layer != right.layer ? left.layer < right.layer
                                                   : left.sequence < right.sequence;
              });
    std::int32_t layer = first_layer;
    for (const DrawEntry &entry : draw_entries_) {
        const Node &node = *nodes_.get(entry.node);
        switch (node.drawable) {
        case DrawableKind::Sprite:
            add_sprite(node, assets, which, layer++, sprites);
            break;
        case DrawableKind::Text:
            add_text(node, assets, which, layer++, sprites);
            break;
        case DrawableKind::Box:
            add_box(node, which, layer++, sprites);
            break;
        case DrawableKind::None:
            break;
        }
    }
}

void ViewTree::draw(render::SpriteBatch &batch, const assets::Assets &assets, ViewRoot which) {
    sprites_.clear();
    collect(which, assets, sprites_);
    for (const render::Sprite &sprite : sprites_) {
        batch.draw(sprite);
    }
}

} // namespace cogs::view
