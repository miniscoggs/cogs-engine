#include "cogs/debug/view.h"

#include <SDL3/SDL_log.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cogs::debug {

namespace {

using view::NodeDescription;
using view::NodeHandle;
using view::Transform;
using view::Vec2;
using view::ViewRoot;
using view::ViewTree;

using Corners = std::array<Vec2, 4>; // window pixels, clockwise from the box's own top left

constexpr float window_width = 460.0f;
constexpr float window_height = 560.0f;
constexpr float properties_share = 0.45f; // of the window's height, with a node selected
constexpr std::size_t label_text_length = 40;
constexpr float degrees_per_radian = 57.2957795f;
constexpr float outline_width = 2.0f;
constexpr ImU32 outline_color = IM_COL32(255, 210, 0, 255);
constexpr int color_flags =
    ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_NoDragDrop;

// One line of at most label_text_length bytes, cut between UTF-8 characters.
std::string short_text(std::string_view text) {
    std::size_t length = std::min(text.size(), label_text_length);
    while (length > 0 && length < text.size() &&
           (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
        --length;
    }
    std::string result(text.substr(0, length));
    std::replace(result.begin(), result.end(), '\n', ' ');
    return result + (length < text.size() ? "..." : "");
}

std::string texture_name(const NodeDescription &node, const assets::Assets &assets) {
    if (node.sprite->texture.is_null()) {
        return "no texture";
    }
    const std::string path = assets.path(node.sprite->texture);
    return path.empty() ? "unloaded texture" : path;
}

const char *kind_name(const NodeDescription &node) {
    if (node.sprite != nullptr) {
        return "sprite";
    }
    if (node.text_style != nullptr) {
        return "text";
    }
    return node.box != nullptr ? "box" : "node";
}

// Where the node's box is or, for a node without a size, the sprite it draws; nullopt for one with
// neither.
std::optional<Corners> corners_of(ViewTree &tree, NodeHandle handle) {
    const std::optional<NodeDescription> node = tree.describe(handle);
    const std::optional<Transform> world = tree.world_transform(handle);
    if (!node || !world) {
        return std::nullopt;
    }
    std::optional<Vec2> size = tree.node_size(handle);
    Vec2 start; // the top left from the node's origin, in its own units
    if (!size && node->sprite != nullptr) {
        size = node->sprite->size;
        start = {-node->sprite->pivot.x * size->x, -node->sprite->pivot.y * size->y};
    }
    if (!size) {
        return std::nullopt;
    }
    const render::Camera2D camera = tree.camera(node->root);
    const float cosine = std::cos(world->rotation);
    const float sine = std::sin(world->rotation);
    const auto to_window = [&](float x, float y) {
        const Vec2 scaled = {x * world->scale.x, y * world->scale.y};
        return camera.world_to_screen({world->position.x + scaled.x * cosine - scaled.y * sine,
                                       world->position.y + scaled.x * sine + scaled.y * cosine});
    };
    const Vec2 end = {start.x + size->x, start.y + size->y};
    return Corners{to_window(start.x, start.y), to_window(end.x, start.y),
                   to_window(end.x, end.y), to_window(start.x, end.y)};
}

// Whether the point is on the same side of all four edges, which either winding allows, as a
// negative scale turns the corners round.
bool contains(const Corners &corners, Vec2 point) {
    int left = 0;
    int right = 0;
    for (std::size_t index = 0; index < corners.size(); ++index) {
        const Vec2 from = corners[index];
        const Vec2 to = corners[(index + 1) % corners.size()];
        const float side =
            (to.x - from.x) * (point.y - from.y) - (to.y - from.y) * (point.x - from.x);
        left += side < 0.0f ? 1 : 0;
        right += side > 0.0f ? 1 : 0;
    }
    return (left == 0) != (right == 0);
}

struct Picked {
    NodeHandle node;
    std::int32_t layer = 0;
};

// The node of the subtree drawn last at a window pixel, interactive or not. Nodes that draw nothing
// are passed over, or a full-screen container would hide what is behind it.
void pick_in(ViewTree &tree, NodeHandle handle, Vec2 pixel, Picked &picked) {
    const std::optional<NodeDescription> node = tree.describe(handle);
    if (!node || !node->visible) {
        return;
    }
    const bool draws =
        node->sprite != nullptr || node->text_style != nullptr || node->box != nullptr;
    if (draws && (picked.node.is_null() || node->layer >= picked.layer)) {
        const std::optional<Corners> corners = corners_of(tree, handle);
        if (corners && contains(*corners, pixel)) {
            picked = {handle, node->layer};
        }
    }
    for (const NodeHandle child : tree.children(handle)) {
        pick_in(tree, child, pixel, picked);
    }
}

NodeHandle pick(ViewTree &tree, Vec2 pixel) {
    for (const ViewRoot root : {ViewRoot::Screen, ViewRoot::World}) { // the screen is over the world
        Picked picked;
        pick_in(tree, tree.root(root), pixel, picked);
        if (!picked.node.is_null()) {
            return picked.node;
        }
    }
    return {};
}

void draw_color(const char *label, const view::Color &color) {
    const ImVec4 value(static_cast<float>(color.r), static_cast<float>(color.g),
                       static_cast<float>(color.b), static_cast<float>(color.a));
    const float side = ImGui::GetTextLineHeight();
    ImGui::ColorButton(label, value, color_flags, ImVec2(side, side));
    ImGui::SameLine();
    ImGui::Text("%s %.2f, %.2f, %.2f, %.2f", label, color.r, color.g, color.b, color.a);
}

class ViewDisplay {
  public:
    ViewDisplay(ViewTreeSource source, const assets::Assets &assets)
        : source_(std::move(source)), assets_(assets) {}

    void draw() {
        ViewTree *tree = source_ ? source_() : nullptr;
        if (tree != tree_) { // eg after a hot reload: a handle may name another node there
            tree_ = tree;
            selected_ = {};
        }
        if (tree == nullptr) {
            ImGui::TextUnformatted("No view tree.");
            return;
        }
        if (!tree->contains(selected_)) {
            selected_ = {};
        }
        ImGui::Checkbox("Select by clicking the game", &picking_);
        ImGui::SameLine();
        ImGui::TextDisabled("%zu nodes", tree->size());
        if (picking_) {
            take_click(*tree);
        }
        const float properties_height =
            selected_.is_null() ? 0.0f : ImGui::GetContentRegionAvail().y * properties_share;
        const float gap = selected_.is_null() ? 0.0f : ImGui::GetStyle().ItemSpacing.y;
        if (ImGui::BeginChild("tree", ImVec2(0.0f, -properties_height - gap),
                              ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
            draw_node(*tree, tree->root(ViewRoot::World), "world", true);
            draw_node(*tree, tree->root(ViewRoot::Screen), "screen", true);
        }
        ImGui::EndChild();
        revealing_.clear();
        // the height the child above left room for, though a click in it may have selected a node
        if (properties_height > 0.0f) {
            if (ImGui::BeginChild("properties", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
                draw_properties(*tree);
            }
            ImGui::EndChild();
        }
        draw_outline(*tree);
    }

  private:
    // Covers the game, behind every other window, so a click selects a node and stays from the game.
    void take_click(ViewTree &tree) {
        const ImGuiIO &io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##pick a node", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            selected_ = pick(tree, {io.MousePos.x * io.DisplayFramebufferScale.x,
                                    io.MousePos.y * io.DisplayFramebufferScale.y});
            for (NodeHandle above = selected_; !above.is_null(); above = tree.parent(above)) {
                revealing_.push_back(above);
            }
        }
        ImGui::End();
    }

    void draw_node(const ViewTree &tree, NodeHandle handle, const char *name, bool shown) {
        const NodeDescription node = *tree.describe(handle);
        const std::vector<NodeHandle> children = tree.children(handle);
        std::string label = name != nullptr ? name : kind_name(node);
        if (node.text_style != nullptr) {
            label += " \"" + short_text(node.text) + "\"";
        } else if (node.sprite != nullptr) {
            label += " " + texture_name(node, assets_);
        }
        shown = shown && node.visible;
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                   ImGuiTreeNodeFlags_OpenOnDoubleClick |
                                   ImGuiTreeNodeFlags_SpanAvailWidth;
        flags |= handle == selected_ ? ImGuiTreeNodeFlags_Selected : 0;
        flags |= children.empty() ? ImGuiTreeNodeFlags_Leaf : 0;
        flags |= name != nullptr ? ImGuiTreeNodeFlags_DefaultOpen : 0;
        const bool on_path =
            std::find(revealing_.begin(), revealing_.end(), handle) != revealing_.end();
        if (on_path && handle != selected_) {
            ImGui::SetNextItemOpen(true);
        }
        ImGui::PushStyleColor(
            ImGuiCol_Text, ImGui::GetStyleColorVec4(shown ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        const bool open = ImGui::TreeNodeEx(
            reinterpret_cast<const void *>(static_cast<std::uintptr_t>(handle.value())), flags, "%s",
            label.c_str());
        ImGui::PopStyleColor();
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            selected_ = handle;
        }
        if (on_path && handle == selected_) {
            ImGui::SetScrollHereY();
        }
        if (open) {
            for (const NodeHandle child : children) {
                draw_node(tree, child, nullptr, shown);
            }
            ImGui::TreePop();
        }
    }

    void draw_properties(ViewTree &tree) const {
        const NodeDescription node = *tree.describe(selected_);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::Text("%s %u, layer %d, opacity %.2f (%.2f on screen)", kind_name(node),
                    selected_.index(), node.layer, *tree.opacity(selected_),
                    *tree.world_opacity(selected_));
        std::string flags = node.visible ? "visible" : "hidden";
        for (const auto &[set, name] : {std::pair{node.interactive, ", interactive"},
                                        std::pair{node.focusable, ", focusable"},
                                        std::pair{node.inert, ", inert"},
                                        std::pair{node.scope, ", scope"}}) {
            flags += set ? name : "";
        }
        ImGui::TextUnformatted(flags.c_str());
        ImGui::Separator();
        if (const std::optional<Corners> corners = corners_of(tree, selected_)) {
            const auto [left, right] = std::minmax_element(
                corners->begin(), corners->end(), [](Vec2 one, Vec2 two) { return one.x < two.x; });
            const auto [top, bottom] = std::minmax_element(
                corners->begin(), corners->end(), [](Vec2 one, Vec2 two) { return one.y < two.y; });
            const float scale = tree.pixels_per_dp();
            ImGui::Text("box %.1f, %.1f, %.1f x %.1f dp", left->x / scale, top->y / scale,
                        (right->x - left->x) / scale, (bottom->y - top->y) / scale);
        } else {
            ImGui::TextUnformatted("no box");
        }
        const Transform local = *tree.local_transform(selected_);
        const Transform world = *tree.world_transform(selected_);
        for (const auto &[name, transform] :
             {std::pair{"local", local}, std::pair{"world", world}}) {
            ImGui::Text("%s %.1f, %.1f, turned %.1f degrees, scale %.2f, %.2f", name,
                        transform.position.x, transform.position.y,
                        transform.rotation * degrees_per_radian, transform.scale.x,
                        transform.scale.y);
        }
        if (node.sprite != nullptr) {
            ImGui::Separator();
            ImGui::TextUnformatted(texture_name(node, assets_).c_str());
            draw_color("tint", node.sprite->tint);
        } else if (node.text_style != nullptr) {
            ImGui::Separator();
            ImGui::TextUnformatted(node.text.data(), node.text.data() + node.text.size());
            ImGui::Text("size %.1f", node.text_style->size);
            draw_color("colour", node.text_style->color);
        } else if (node.box != nullptr) {
            ImGui::Separator();
            draw_color("fill", node.box->fill);
            draw_color("border", node.box->border_color);
            ImGui::Text("border %.1f wide, corners of %.1f", node.box->border_width,
                        node.box->corner_radius);
        }
        ImGui::PopTextWrapPos();
    }

    void draw_outline(ViewTree &tree) const {
        if (selected_.is_null()) {
            return;
        }
        const std::optional<Corners> corners = corners_of(tree, selected_);
        if (!corners) {
            return;
        }
        const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
        std::array<ImVec2, 4> points;
        std::transform(corners->begin(), corners->end(), points.begin(), [scale](Vec2 corner) {
            return ImVec2(corner.x / scale.x, corner.y / scale.y);
        });
        ImGui::GetBackgroundDrawList()->AddQuad(points[0], points[1], points[2], points[3],
                                                outline_color, outline_width);
    }

    ViewTreeSource source_;
    const assets::Assets &assets_;
    const ViewTree *tree_ = nullptr; // the one `selected_` is in; compared, never followed
    NodeHandle selected_;
    bool picking_ = false;
    std::vector<NodeHandle> revealing_; // a node just picked and those above it, to be opened
};

} // namespace

void register_view(DebugHost &host, ViewTreeSource tree, const assets::Assets &assets) {
    SDL_Log("cogs-debug: view");
    const auto display = std::make_shared<ViewDisplay>(std::move(tree), assets);
    host.register_window({std::string(view_window), "View tree", Tier::Display,
                          [display] { display->draw(); }, {}, window_width, window_height});
}

} // namespace cogs::debug
