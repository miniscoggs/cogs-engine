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

float anchor_fraction(HorizontalAnchor anchor) {
    return anchor == HorizontalAnchor::Left ? 0.0f
                                            : (anchor == HorizontalAnchor::Centre ? 0.5f : 1.0f);
}

float anchor_fraction(VerticalAnchor anchor) {
    return anchor == VerticalAnchor::Top ? 0.0f : (anchor == VerticalAnchor::Middle ? 0.5f : 1.0f);
}

} // namespace

ViewTree::ViewTree()
    : nodes_(memory::allocator(MemCategory::scenes)),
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

bool ViewTree::set_sprite(NodeHandle node, const SpriteDrawable &sprite) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->drawable = DrawableKind::Sprite;
        found->sprite = sprite;
        found->text.clear();
    }
    return found != nullptr;
}

bool ViewTree::set_text(NodeHandle node, const TextStyle &style, std::string_view text) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->drawable = DrawableKind::Text;
        found->text_style = style;
        found->text.assign(text);
    }
    return found != nullptr;
}

bool ViewTree::set_tint(NodeHandle node, Color tint) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        (found->drawable == DrawableKind::Text ? found->text_style.color : found->sprite.tint) =
            tint;
    }
    return found != nullptr;
}

bool ViewTree::clear_drawable(NodeHandle node) {
    Node *found = nodes_.get(node);
    if (found != nullptr) {
        found->drawable = DrawableKind::None;
        found->text.clear();
    }
    return found != nullptr;
}

std::optional<Transform> ViewTree::local_transform(NodeHandle node) const {
    const Node *found = nodes_.get(node);
    return found == nullptr ? std::nullopt : std::optional<Transform>(found->local);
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
    return found->drawable == DrawableKind::Text ? found->text_style.color : found->sprite.tint;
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
            if (parent == nullptr) {
                node.world = node.local;
                node.world_opacity = node.opacity;
            } else {
                const Transform &above = parent->world;
                const Vec2 scaled = {node.local.position.x * above.scale.x,
                                     node.local.position.y * above.scale.y};
                const Vec2 offset = rotated(scaled, parent->world_cosine, parent->world_sine);
                node.world.position = {above.position.x + offset.x, above.position.y + offset.y};
                node.world.rotation = above.rotation + node.local.rotation;
                node.world.scale = {above.scale.x * node.local.scale.x,
                                    above.scale.y * node.local.scale.y};
                node.world_opacity = parent->world_opacity * node.opacity;
            }
            node.world_cosine = std::cos(node.world.rotation);
            node.world_sine = std::sin(node.world.rotation);
            node.computed_pass = update_pass_;
            node.dirty = false;
            return true;
        });
    }
}

float ViewTree::fit_scale(Vec2 window) const {
    if (design_size_.x <= 0.0f || design_size_.y <= 0.0f) {
        return 0.0f;
    }
    return std::min(window.x / design_size_.x, window.y / design_size_.y);
}

render::Camera2D ViewTree::camera(ViewRoot which, Vec2 window) const {
    render::Camera2D result;
    result.viewport = window;
    if (which == ViewRoot::World) {
        result.position = camera_.position;
        result.zoom = camera_.zoom * fit_scale(window);
    } else {
        result.position = {design_size_.x * 0.5f, design_size_.y * 0.5f};
        result.zoom = fit_scale(window);
    }
    return result;
}

Vec2 ViewTree::window_to_view(ViewRoot which, Vec2 pixel, Vec2 window) const {
    return camera(which, window).screen_to_world(pixel);
}

void ViewTree::add_sprite(const Node &node, const assets::Assets &assets, std::int32_t layer,
                          render::SpriteVector &sprites) const {
    const SpriteDrawable &drawable = node.sprite;
    const Transform &world = node.world;
    const Vec2 size = {drawable.size.x * world.scale.x, drawable.size.y * world.scale.y};
    const Vec2 centre_offset =
        rotated({(0.5f - drawable.pivot.x) * size.x, (0.5f - drawable.pivot.y) * size.y},
                node.world_cosine, node.world_sine);
    render::Sprite sprite;
    sprite.position = {world.position.x + centre_offset.x, world.position.y + centre_offset.y};
    sprite.size = size;
    sprite.rotation = world.rotation;
    sprite.uv = drawable.uv;
    sprite.color = drawable.tint;
    sprite.color.a *= node.world_opacity;
    sprite.layer = layer;
    sprite.texture = drawable.texture.is_null() ? nullptr : &assets.get(drawable.texture).gpu;
    sprites.push_back(sprite);
}

void ViewTree::add_text(const Node &node, const assets::Assets &assets, std::int32_t layer,
                        render::SpriteVector &sprites) {
    const TextStyle &style = node.text_style;
    if (assets.state(style.font) != assets::AssetState::Ready) {
        return;
    }
    const assets::Font &font = assets.get(style.font);
    render::layout_text(font.metrics, node.text, {}, style.size, layout_);
    const Vec2 anchor = {-anchor_fraction(style.horizontal) * layout_.size.x,
                         -anchor_fraction(style.vertical) * layout_.size.y};
    render::Sprite base;
    base.color = style.color;
    base.color.a *= node.world_opacity;
    base.layer = layer;
    glyphs_.clear();
    render::text_sprites(font.metrics, assets.get(font.atlas).gpu, layout_, style.size, base,
                         glyphs_);
    const Transform &world = node.world;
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
        if (node.drawable != DrawableKind::None) {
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
        if (node.drawable == DrawableKind::Sprite) {
            add_sprite(node, assets, layer++, sprites);
        } else {
            add_text(node, assets, layer++, sprites);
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
