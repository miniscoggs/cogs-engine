#pragma once

#include "cogs/assets/assets.h"
#include "cogs/core/handle.h"
#include "cogs/core/memory.h"
#include "cogs/core/slot_map.h"
#include "cogs/render/render_pass.h"
#include "cogs/render/sprite_batch.h"
#include "cogs/render/text.h"
#include "cogs/view/layout_style.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::view {

using render::Color;
using render::Vec2;

struct NodeTag;
using NodeHandle = Handle<NodeTag>;

// The two trees a view draws: the world under the world camera, then the screen over it.
enum class ViewRoot : std::uint8_t { World, Screen };

// A node's place relative to its parent. Rotation is radians, clockwise on screen. A child's
// world transform is its parent's applied to its own: position scaled, rotated and offset by the
// parent's, rotations added and scales multiplied, so a non-uniform scale never shears a
// rotated child.
struct Transform {
    Vec2 position;
    float rotation = 0.0f;
    Vec2 scale{1.0f, 1.0f};
};

struct Rect {
    Vec2 position; // top left
    Vec2 size;
};

// The window a tree draws in. The screen root is measured in dp, each covering
// `display_scale` x `ui_scale` pixels.
struct DisplayMetrics {
    Vec2 pixel_size{1280.0f, 720.0f};
    float display_scale = 1.0f; // the system's, eg 1.5
    float ui_scale = 1.0f;      // the player's setting
    EdgeInsets safe_insets;     // pixels from each edge that a notch or system bar may cover

    bool operator==(const DisplayMetrics &) const = default;
};

// On a node with a size the sprite fills the node's box, and `size` and `pivot` go unused.
struct SpriteDrawable {
    assets::AssetHandle<assets::Texture> texture; // null draws `tint` alone
    Vec2 size;                                    // local units
    Color tint{1.0, 1.0, 1.0, 1.0};               // straight alpha
    render::UvRect uv;
    Vec2 pivot{0.5f, 0.5f}; // the point of the sprite at the node's origin; 0,0 is the top left
};

struct TextStyle {
    assets::AssetHandle<assets::Font> font; // nothing draws until it is Ready
    float size = 16.0f;                     // em size, local units
    Color color{1.0, 1.0, 1.0, 1.0};
    // which edge of the text sits at the node's origin or, on a sized node, at the same edge of
    // the node's box
    HorizontalAnchor horizontal = HorizontalAnchor::Left;
    VerticalAnchor vertical = VerticalAnchor::Top;
    // On a node with a layout, whether a line too wide for the node breaks between words; each
    // line is then aligned by `horizontal` on its own.
    bool wrap = true;
};

// One line of a laid-out text: a range of its bytes and how far it is below the first line.
struct TextLine {
    std::size_t begin = 0;
    std::size_t length = 0;
    float top = 0.0f; // dp
};

// A node for a layout solver to place, see ViewTree::layout_items().
struct LayoutItem {
    NodeHandle node;
    std::uint32_t depth = 0; // 0 for a layout root
    const LayoutStyle *style = nullptr;
    const TextStyle *text_style = nullptr; // null unless the node draws text
    std::string_view text;
};

// A rounded, bordered rectangle filling a sized node; a node without a size draws none.
struct BoxDrawable {
    Color fill{1.0, 1.0, 1.0, 1.0}; // straight alpha, as is the border's
    float corner_radius = 0.0f;     // local units
    float border_width = 0.0f;      // local units, drawn inside the box
    Color border_color{0.0, 0.0, 0.0, 1.0};
};

// What a node is and draws, see ViewTree::describe().
struct NodeDescription {
    ViewRoot root = ViewRoot::World; // whose tree it is in
    bool visible = true;             // its own, whatever its ancestors are, as are the rest
    bool interactive = false;
    bool focusable = false;
    bool inert = false;
    bool scope = false;
    std::int32_t layer = 0;
    // the one it draws; all null for a node that draws nothing
    const SpriteDrawable *sprite = nullptr;
    const TextStyle *text_style = nullptr;
    const BoxDrawable *box = nullptr;
    std::string_view text; // with `text_style`
};

// Where the world camera looks: `position` is the world point at the centre of the design area,
// `zoom` how many design pixels a world unit covers.
struct WorldCamera {
    Vec2 position;
    float zoom = 1.0f;
};

// A tree of view nodes in two roots, drawn through a SpriteBatch. Transforms and opacity
// multiply down the tree and a hidden node hides its subtree. Layers order drawing within a root,
// ties going to tree order (a parent before its children, children in order); the screen root
// always draws over the world. The world shows a design size fitted to the window and centred; the
// screen covers the whole window in dp from its top left.
//
// A node may have a size: its position is then its box's top left, where its children are placed
// from, its drawable fills the box, and it rotates and scales about the box's centre. On the
// screen, what a sized node draws snaps to whole pixels while it is unrotated and unscaled.
// A stale handle is reported (see SlotMap) and the call does nothing.
class ViewTree {
  public:
    ViewTree();

    NodeHandle root(ViewRoot which) const { return roots_[static_cast<std::size_t>(which)]; }

    // A node appended as `parent`'s last child; null when the parent is stale.
    NodeHandle create(NodeHandle parent);
    // Destroys the node and its subtree; false for a root or a stale handle.
    bool destroy(NodeHandle node);
    // Moves the node, with its subtree, to the end of `parent`'s children. False, having logged,
    // for a root, a stale handle, or a parent inside the node's own subtree.
    bool set_parent(NodeHandle node, NodeHandle parent);

    bool contains(NodeHandle node) const { return nodes_.contains(node); }
    std::size_t size() const { return nodes_.size(); } // the roots included
    NodeHandle parent(NodeHandle node) const;
    std::vector<NodeHandle> children(NodeHandle node) const; // in order

    // Setters return false for a stale handle.
    bool set_transform(NodeHandle node, const Transform &transform);
    bool set_position(NodeHandle node, Vec2 position);
    bool set_rotation(NodeHandle node, float rotation);
    bool set_scale(NodeHandle node, Vec2 scale);
    bool set_size(NodeHandle node, std::optional<Vec2> size); // local units; nullopt removes it
    bool set_visible(NodeHandle node, bool visible);
    bool set_opacity(NodeHandle node, float opacity);
    bool set_layer(NodeHandle node, std::int32_t layer);
    bool set_sprite(NodeHandle node, const SpriteDrawable &sprite);
    bool set_text(NodeHandle node, const TextStyle &style, std::string_view text);
    bool set_box(NodeHandle node, const BoxDrawable &box);
    // A sprite's tint, a text's colour or a box's fill; with no drawable, the tint a sprite set
    // later replaces.
    bool set_tint(NodeHandle node, Color tint);
    bool clear_drawable(NodeHandle node);

    // What the UI router may do with a node, all off at first.
    bool set_interactive(NodeHandle node, bool interactive); // takes pointers
    bool set_focusable(NodeHandle node, bool focusable);
    bool set_inert(NodeHandle node, bool inert); // keeps pointers and focus off its subtree
    bool set_scope(NodeHandle node, bool scope); // see top_scope()

    // Gives the node a layout style, for a solver (cogs_ui's LayoutPass) to set its position and
    // size from, over any set by hand. Children with a style of their own are laid out inside it,
    // hidden ones too; the others stay where they are put. A node with a style whose parent has
    // none is a layout root, placed against the window as if its parent were at the window's top
    // left. Text wraps to its node, and the children of a text node are not laid out.
    bool set_layout(NodeHandle node, const LayoutStyle &style);
    bool clear_layout(NodeHandle node);               // the node keeps the box it has
    const LayoutStyle *layout(NodeHandle node) const; // null for a node without one

    // Changes whenever laying the tree out again could give a different result.
    std::uint64_t layout_revision() const { return layout_revision_; }
    // Every node to lay out, each layout root followed by its subtree in tree order. The pointers
    // and text last until the tree next changes, set_layout_result() aside.
    std::vector<LayoutItem> layout_items();
    // Where the solver put a node, relative to its parent, and the lines its text wrapped to.
    void set_layout_result(NodeHandle node, Vec2 position, Vec2 size,
                           std::span<const TextLine> lines);

    std::optional<Transform> local_transform(NodeHandle node) const;
    std::optional<Vec2> node_size(NodeHandle node) const; // nullopt for a node without one too
    std::optional<float> opacity(NodeHandle node) const;  // the node's own, not multiplied down
    std::optional<Color> tint(NodeHandle node) const;     // as set_tint() sets it
    // The pointers and text last until the tree next changes; nullopt for a stale handle.
    std::optional<NodeDescription> describe(NodeHandle node) const;
    // Brings changed subtrees up to date first. A sized node's position is where its box's top
    // left corner lands.
    std::optional<Transform> world_transform(NodeHandle node);
    std::optional<float> world_opacity(NodeHandle node);

    // Recomputes the world transform and opacity of every changed node and its subtree.
    void update();

    void set_design_size(Vec2 size) { design_size_ = size; }
    Vec2 design_size() const { return design_size_; }
    void set_camera(const WorldCamera &camera) { camera_ = camera; }
    const WorldCamera &camera() const { return camera_; }

    // Set whenever the window changes. A scale that is not positive, as SDL reports when it cannot
    // tell, counts as 1.
    void set_metrics(const DisplayMetrics &metrics);
    const DisplayMetrics &metrics() const { return metrics_; }
    float pixels_per_dp() const { return metrics_.display_scale * metrics_.ui_scale; }
    Vec2 screen_size() const; // the window in dp, the screen root's extent
    Rect safe_rect() const;   // the part of it inside the safe insets, in dp

    // The camera a root draws through.
    render::Camera2D camera(ViewRoot which) const;
    // A window pixel, eg a pointer, in a root's coordinates.
    Vec2 window_to_view(ViewRoot which, Vec2 pixel) const;

    // The scope node drawn last, visible and not inert, which confines pointers and focus to its
    // subtree, eg an open modal; null when there is none.
    NodeHandle top_scope();
    // The interactive node with a size drawn last under a window pixel, in the subtree of
    // `within` or, when that is null, in both roots; null when there is none.
    NodeHandle hit_test(NodeHandle within, Vec2 pixel);
    // Whether a window pixel is in the node's box. A node without a size covers everything.
    bool covers(NodeHandle node, Vec2 pixel);
    // Whether the node is alive, focusable, visible, not inert and in the subtree of `within`,
    // null being both roots.
    bool can_focus(NodeHandle within, NodeHandle node) const;
    struct FocusBox {
        NodeHandle node;
        Rect bounds; // window pixels, around the box however it is rotated
    };
    // The nodes can_focus() allows that have a size, in tree order.
    std::vector<FocusBox> focus_boxes(NodeHandle within);

    // Appends the root's visible drawables as sprites in draw order, their layers renumbered
    // from `first_layer` so the batch keeps that order. A texture that is not Ready draws the
    // placeholder.
    void collect(ViewRoot which, const assets::Assets &assets, render::SpriteVector &sprites,
                 std::int32_t first_layer = 0);
    // collect() into the batch, to be flushed through camera(which).
    void draw(render::SpriteBatch &batch, const assets::Assets &assets, ViewRoot which);
    // Draws and flushes the world, then the screen over it.
    void render(render::RenderPass &pass, render::SpriteBatch &batch, const assets::Assets &assets);

  private:
    using ViewString = std::basic_string<char, std::char_traits<char>, StdAllocator<char>>;
    enum class DrawableKind : std::uint8_t { None, Sprite, Text, Box };

    // kept apart from Node, as most nodes have none
    struct NodeLayout {
        LayoutStyle style;
        std::uint32_t depth = 0; // scratch for layout_items()
        std::vector<TextLine, StdAllocator<TextLine>> lines{
            StdAllocator<TextLine>(MemCategory::scenes)};
    };
    struct LayoutTag;
    using LayoutHandle = Handle<LayoutTag>;

    struct Node {
        NodeHandle parent;
        NodeHandle first_child;
        NodeHandle last_child;
        NodeHandle previous_sibling;
        NodeHandle next_sibling;
        Transform local;
        std::optional<Vec2> size;
        LayoutHandle layout; // null without a style
        float opacity = 1.0f;
        Transform world;
        float world_cosine = 1.0f;
        float world_sine = 0.0f;
        float world_opacity = 1.0f;
        std::uint64_t computed_pass = 0; // the update() pass that last recomputed `world`
        std::int32_t layer = 0;
        bool visible = true;
        bool interactive = false;
        bool focusable = false;
        bool inert = false;
        bool scope = false;
        bool dirty = true; // `local`, `size` or `opacity` changed since `world` was computed
        DrawableKind drawable = DrawableKind::None;
        SpriteDrawable sprite;
        TextStyle text_style;
        BoxDrawable box;
        ViewString text{StdAllocator<char>(MemCategory::scenes)};
    };

    // what collect() sorts: a drawable node by layer, then tree order
    struct DrawEntry {
        std::int32_t layer;
        std::uint32_t sequence;
        NodeHandle node;
    };

    Node *changed(NodeHandle node); // the node, marked dirty; null when stale
    void unlink(Node &node);
    void append_child(NodeHandle parent, Node &parent_node, NodeHandle child, Node &child_node);
    // Visits `top` and its subtree in tree order; `visit(handle, node)` returns whether to visit
    // the node's children. Iterative, so depth is not limited by the stack.
    template <class Visit> void walk(NodeHandle top, Visit visit);
    // Calls `visit(node handle, node, root)` for the visible nodes outside inert subtrees, in
    // `within` or, when it is null, in the world and then the screen.
    template <class Visit> void walk_reachable(NodeHandle within, Visit visit);
    ViewRoot root_of(NodeHandle node) const;
    static bool box_contains(const Node &node, Vec2 point); // in the node's root's coordinates
    // The colour set_tint() sets, const when the node is.
    template <class AnyNode> static auto &drawable_tint(AnyNode &node);
    // Whether what the node draws in `which` snaps to whole pixels.
    static bool snaps(const Node &node, ViewRoot which);
    // The node's box as an untextured sprite, snapped where it should be; it must have a size.
    render::Sprite box_sprite(const Node &node, ViewRoot which) const;
    void add_sprite(const Node &node, const assets::Assets &assets, ViewRoot which,
                    std::int32_t layer, render::SpriteVector &sprites) const;
    void add_box(const Node &node, ViewRoot which, std::int32_t layer,
                 render::SpriteVector &sprites) const;
    void add_text(const Node &node, const assets::Assets &assets, ViewRoot which,
                  std::int32_t layer, render::SpriteVector &sprites);
    // Text inside `area`, a part of the node's box, placed by the text style's anchors.
    void add_text_block(const Node &node, std::string_view text, const Rect &area,
                        const assets::Assets &assets, ViewRoot which, std::int32_t layer,
                        render::SpriteVector &sprites);
    // For a change to what the node draws, which matters to layout only when text is involved.
    void set_drawable(Node &node, DrawableKind kind);
    float fit_scale() const;

    SlotMap<Node, NodeTag> nodes_;
    SlotMap<NodeLayout, LayoutTag> layouts_;
    std::uint64_t layout_revision_ = 0;
    NodeHandle roots_[2];
    Vec2 design_size_{1280.0f, 720.0f};
    WorldCamera camera_;
    DisplayMetrics metrics_;
    std::uint64_t update_pass_ = 0;
    // reused from call to call
    std::vector<NodeHandle, StdAllocator<NodeHandle>> scratch_nodes_;
    std::vector<DrawEntry, StdAllocator<DrawEntry>> draw_entries_;
    render::SpriteVector sprites_;
    render::SpriteVector glyphs_;
    render::TextLayout layout_;
};

} // namespace cogs::view
