// The only file that uses Clay, which solves the boxes. Clay keeps its context in a global, so it
// is set up afresh for each solve and unset afterwards; that also keeps its caches, which never
// forget an element id, from filling up.

#include "cogs/ui/layout_pass.h"

#include "cogs/core/memory.h"
#include "cogs/render/text.h"

#include <SDL3/SDL_log.h>
#include <clay.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace cogs::ui {

namespace {

using view::LayoutLength;
using view::LayoutStyle;
using view::Rect;
using view::Vec2;

constexpr std::int32_t smallest_capacity = 512; // elements; Clay's own default takes 6 MB
constexpr std::int32_t spare_elements = 16;     // for Clay's root and its off-by-one limits
constexpr std::size_t arena_alignment = 64;     // a cache line, as Clay expects
constexpr float tolerance = 0.01f;              // dp, Clay's own
constexpr float no_length = 1.0f / 1024.0f;     // Clay takes a maximum of 0 as no maximum

template <class T> using UiVector = std::vector<T, StdAllocator<T>>;
template <class T> UiVector<T> ui_vector() { return UiVector<T>(StdAllocator<T>(MemCategory::ui)); }

// Text measurements go up to a 64th of a dp, which floats add exactly: a text would otherwise
// wrap in a box fitted to it, by a rounding error.
float round_up(float length) { return std::ceil(length * 64.0f) / 64.0f; }

struct Item {
    view::LayoutItem source;
    std::uint32_t parent = 0;                     // index of the item it is in, unless a root
    const render::FontMetrics *metrics = nullptr; // null unless a text whose font is ready
    float line_height = 0.0f;
    float text_height = 0.0f; // of the wrapped lines
    float min_height = 0.0f;  // on top of the style's
    std::size_t first_line = 0;
    std::size_t line_count = 0;
    Rect box; // from the top left of its layout root
};

struct Limits {
    float low;
    float high;
};

// One axis of a style for Clay. `available` is what a root's lengths are relative to, and null for
// any other node, which Clay sizes from its parent.
Clay_SizingAxis sizing_axis(LayoutLength length, Limits limits, const float *available) {
    const float low = std::max(limits.low, 0.0f);
    const float high =
        std::min(std::max({limits.high, low, no_length}), std::numeric_limits<float>::max());
    if (available != nullptr && length.kind == LayoutLength::Kind::Grow) {
        length = LayoutLength::fixed(*available);
    } else if (available != nullptr && length.kind == LayoutLength::Kind::Percent) {
        length = LayoutLength::fixed(*available * length.value / 100.0f);
    }
    Clay_SizingAxis axis{};
    switch (length.kind) {
    case LayoutLength::Kind::Fit:
        axis.type = CLAY__SIZING_TYPE_FIT;
        axis.size.minMax = {low, high};
        break;
    case LayoutLength::Kind::Grow:
        axis.type = CLAY__SIZING_TYPE_GROW;
        axis.size.minMax = {low, high};
        break;
    case LayoutLength::Kind::Fixed: {
        const float exact = std::max(std::clamp(length.value, low, high), no_length);
        axis.type = CLAY__SIZING_TYPE_FIXED;
        axis.size.minMax = {exact, exact};
        break;
    }
    case LayoutLength::Kind::Percent:
        axis.type = CLAY__SIZING_TYPE_PERCENT;
        axis.size.percent = length.value / 100.0f;
        break;
    }
    return axis;
}

Clay_LayoutAlignmentX clay_align(view::HorizontalAnchor anchor) {
    switch (anchor) {
    case view::HorizontalAnchor::Centre:
        return CLAY_ALIGN_X_CENTER;
    case view::HorizontalAnchor::Right:
        return CLAY_ALIGN_X_RIGHT;
    default:
        return CLAY_ALIGN_X_LEFT;
    }
}

Clay_LayoutAlignmentY clay_align(view::VerticalAnchor anchor) {
    switch (anchor) {
    case view::VerticalAnchor::Middle:
        return CLAY_ALIGN_Y_CENTER;
    case view::VerticalAnchor::Bottom:
        return CLAY_ALIGN_Y_BOTTOM;
    default:
        return CLAY_ALIGN_Y_TOP;
    }
}

Clay_ElementId element_id(std::size_t item_index) {
    Clay_ElementId id{};
    id.id = static_cast<std::uint32_t>(item_index) + 1; // 0 is no id
    return id;
}

std::size_t count_newlines(std::string_view text) {
    return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
}

} // namespace

struct LayoutPass::Impl {
    std::optional<std::uint64_t> laid_out_revision;
    UiVector<assets::AssetHandle<assets::Font>> awaited_fonts =
        ui_vector<assets::AssetHandle<assets::Font>>();
    UiVector<Item> items = ui_vector<Item>();
    UiVector<view::TextLine> lines = ui_vector<view::TextLine>();
    void *arena = nullptr;
    std::size_t arena_bytes = 0;
    std::int32_t capacity = 0;
    std::uint32_t reported_errors = 0; // a bit for each Clay_ErrorType

    ~Impl() { free_arena(); }

    void free_arena() {
        if (arena != nullptr) {
            memory::allocator(MemCategory::ui).deallocate(arena, arena_bytes, arena_alignment);
            arena = nullptr;
        }
    }

    static void report_error(Clay_ErrorData error) {
        auto *impl = static_cast<Impl *>(error.userData);
        const std::uint32_t bit = 1u << static_cast<unsigned>(error.errorType);
        if ((impl->reported_errors & bit) == 0) {
            impl->reported_errors |= bit;
            SDL_Log("cogs: ui: layout: %.*s", static_cast<int>(error.errorText.length),
                    error.errorText.chars);
        }
    }

    // the item a text element belongs to travels in its user data
    static void *text_user_data(std::size_t item_index) {
        return reinterpret_cast<void *>(static_cast<std::uintptr_t>(item_index + 1));
    }
    static std::size_t text_item_index(const void *user_data) {
        return static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(user_data)) - 1;
    }

    static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config,
                                   void *user_data) {
        const Item &item = static_cast<Impl *>(user_data)->items[text_item_index(config->userData)];
        const std::string_view word(text.chars, static_cast<std::size_t>(text.length));
        const Vec2 size = render::measure_text(*item.metrics, word, item.source.text_style->size);
        return {round_up(size.x), item.line_height};
    }

    bool font_loaded(const assets::Assets &assets) const {
        return std::any_of(awaited_fonts.begin(), awaited_fonts.end(), [&](const auto &font) {
            return assets.state(font) != assets::AssetState::Loading;
        });
    }

    void gather(view::ViewTree &tree, const assets::Assets &assets) {
        items.clear();
        awaited_fonts.clear();
        std::uint32_t previous = 0;
        for (const view::LayoutItem &source : tree.layout_items()) {
            Item item;
            item.source = source;
            // the last item one level up, found from the previous item
            item.parent = previous;
            while (source.depth > 0 && items[item.parent].source.depth >= source.depth) {
                item.parent = items[item.parent].parent;
            }
            if (source.text_style != nullptr) {
                const auto font = source.text_style->font;
                const assets::AssetState state = assets.state(font);
                if (state == assets::AssetState::Ready) {
                    item.metrics = &assets.get(font).metrics;
                    item.line_height =
                        round_up(item.metrics->line_height() * source.text_style->size);
                } else if (state == assets::AssetState::Loading) {
                    awaited_fonts.push_back(font);
                }
            }
            previous = static_cast<std::uint32_t>(items.size());
            items.push_back(item);
        }
    }

    // Makes the arena big enough for the items, with a word of text counted as an element: each
    // may end up on a line of its own.
    void reserve() {
        std::size_t needed = items.size() + spare_elements;
        for (const Item &item : items) {
            if (item.metrics != nullptr) {
                const std::string_view text = item.source.text;
                const auto breaks = std::count_if(text.begin(), text.end(), [](char character) {
                    return character == ' ' || character == '\n';
                });
                needed += 2 * (static_cast<std::size_t>(breaks) + 1); // paragraphs and words
            }
        }
        std::int32_t wanted = std::max(capacity, smallest_capacity);
        while (static_cast<std::size_t>(wanted) < needed) {
            wanted *= 2;
        }
        if (arena != nullptr && wanted == capacity) {
            return;
        }
        free_arena();
        capacity = wanted;
        set_clay_limits();
        arena_bytes = Clay_MinMemorySize();
        arena = memory::allocator(MemCategory::ui).allocate(arena_bytes, arena_alignment);
    }

    // With no context these are the defaults that Clay_MinMemorySize and Clay_Initialize use.
    void set_clay_limits() const {
        Clay_SetCurrentContext(nullptr);
        Clay_SetMaxElementCount(capacity);
        Clay_SetMaxMeasureTextCacheWordCount(capacity);
    }

    static Rect root_area(const view::ViewTree &tree, const LayoutStyle &style) {
        return style.edge_to_edge ? Rect{{}, tree.screen_size()} : tree.safe_rect();
    }

    void open(std::size_t index, const view::ViewTree &tree) const {
        const Item &item = items[index];
        const LayoutStyle &style = *item.source.style;
        Clay_ElementDeclaration declaration{};
        declaration.id = element_id(index);
        Limits width_limits{style.min_width, style.max_width};
        Limits height_limits{style.min_height, style.max_height};
        if (style.height.kind == LayoutLength::Kind::Fit) {
            height_limits.low =
                std::max(height_limits.low, std::min(item.min_height, height_limits.high));
        }
        const float *available_width = nullptr;
        const float *available_height = nullptr;
        Rect area;
        if (item.source.depth == 0) {
            area = root_area(tree, style);
            available_width = &area.size.x;
            available_height = &area.size.y;
            if (style.width.kind == LayoutLength::Kind::Fit) { // so that its text wraps
                width_limits.high = std::min(width_limits.high, area.size.x);
            }
            declaration.floating.attachTo = CLAY_ATTACH_TO_ROOT;
        }
        Clay_LayoutConfig &layout = declaration.layout;
        layout.sizing.width = sizing_axis(style.width, width_limits, available_width);
        layout.sizing.height = sizing_axis(style.height, height_limits, available_height);
        layout.padding.left = static_cast<std::uint16_t>(style.padding.left);
        layout.padding.top = static_cast<std::uint16_t>(style.padding.top);
        layout.padding.right = static_cast<std::uint16_t>(style.padding.right);
        layout.padding.bottom = static_cast<std::uint16_t>(style.padding.bottom);
        if (item.source.text_style != nullptr) {
            layout.layoutDirection = CLAY_TOP_TO_BOTTOM; // of paragraphs
        } else {
            layout.childGap = static_cast<std::uint16_t>(style.gap);
            layout.childAlignment.x = clay_align(style.align_x);
            layout.childAlignment.y = clay_align(style.align_y);
            layout.layoutDirection = style.direction == view::LayoutDirection::Row
                                         ? CLAY_LEFT_TO_RIGHT
                                         : CLAY_TOP_TO_BOTTOM;
        }
        Clay__OpenElement();
        Clay__ConfigureOpenElementPtr(&declaration);
        if (item.metrics != nullptr && !item.source.text.empty()) {
            declare_text(index);
        }
    }

    // Each paragraph is an element: Clay miscounts the lines of a text with newlines in it, and
    // reads before the start of one that begins with a newline.
    void declare_text(std::size_t index) const {
        const Item &item = items[index];
        std::string_view rest = item.source.text;
        while (true) {
            const std::size_t end = rest.find('\n');
            const std::string_view paragraph = rest.substr(0, end);
            if (paragraph.empty()) {
                Clay_ElementDeclaration blank_line{};
                blank_line.layout.sizing.height = sizing_axis(
                    LayoutLength::fixed(item.line_height), {0.0f, LayoutStyle::unlimited}, nullptr);
                Clay__OpenElement();
                Clay__ConfigureOpenElementPtr(&blank_line);
                Clay__CloseElement();
            } else {
                Clay_TextElementConfig config{};
                config.userData = text_user_data(index);
                // Clay reuses the measurements of equal texts with equal numbers here, so each
                // item has its own
                config.fontId = static_cast<std::uint16_t>(index & 0xFFFF);
                config.fontSize = static_cast<std::uint16_t>(index >> 16);
                config.wrapMode =
                    item.source.text_style->wrap ? CLAY_TEXT_WRAP_WORDS : CLAY_TEXT_WRAP_NONE;
                Clay_String text{};
                text.length = static_cast<std::int32_t>(paragraph.size());
                text.chars = paragraph.data();
                Clay__OpenTextElement(text, Clay__StoreTextElementConfig(config));
            }
            if (end == std::string_view::npos) {
                return;
            }
            rest.remove_prefix(end + 1);
        }
    }

    void solve(const view::ViewTree &tree) {
        set_clay_limits();
        const Vec2 window = tree.screen_size();
        Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(arena_bytes, arena),
                        {window.x, window.y}, {&report_error, this});
        Clay_SetMeasureTextFunction(&measure, this);
        Clay_SetCullingEnabled(false); // lines outside the window count too
        Clay_BeginLayout();
        std::uint32_t open_count = 0;
        for (std::size_t index = 0; index < items.size(); ++index) {
            for (; open_count > items[index].source.depth; --open_count) {
                Clay__CloseElement();
            }
            open(index, tree);
            ++open_count;
        }
        for (; open_count > 0; --open_count) {
            Clay__CloseElement();
        }
        const Clay_RenderCommandArray commands = Clay_EndLayout();
        for (std::size_t index = 0; index < items.size(); ++index) {
            const Clay_BoundingBox box = Clay_GetElementData(element_id(index)).boundingBox;
            const auto length = [](float value) { return value > no_length ? value : 0.0f; };
            items[index].box = {{box.x, box.y}, {length(box.width), length(box.height)}};
        }
        read_lines(commands);
        Clay_SetCurrentContext(nullptr);
    }

    // The wrapped lines, which Clay gives as draw commands: in text order and leaving out blank
    // ones, which the newlines between two commands count.
    void read_lines(const Clay_RenderCommandArray &commands) {
        lines.clear();
        for (Item &item : items) {
            item.line_count = 0;
            const bool has_lines = item.metrics != nullptr && !item.source.text.empty();
            item.text_height = has_lines ? item.line_height : 0.0f;
        }
        std::size_t text_end = 0; // of the previous line
        for (std::int32_t command_index = 0; command_index < commands.length; ++command_index) {
            const Clay_RenderCommand &command = commands.internalArray[command_index];
            if (command.commandType != CLAY_RENDER_COMMAND_TYPE_TEXT ||
                command.userData == nullptr) {
                continue;
            }
            Item &item = items[text_item_index(command.userData)];
            const std::string_view text = item.source.text;
            const Clay_StringSlice &slice = command.renderData.text.stringContents;
            view::TextLine line;
            line.begin = static_cast<std::size_t>(slice.chars - text.data());
            line.length = static_cast<std::size_t>(slice.length);
            std::size_t breaks = 0;
            float previous_top = 0.0f;
            if (item.line_count == 0) {
                item.first_line = lines.size();
                breaks = count_newlines(text.substr(0, line.begin));
            } else {
                breaks = std::max<std::size_t>(
                    count_newlines(text.substr(text_end, line.begin - text_end)), 1);
                previous_top = lines.back().top;
            }
            line.top = previous_top + static_cast<float>(breaks) * item.line_height;
            text_end = line.begin + line.length;
            const std::size_t newlines_left = count_newlines(text.substr(text_end));
            item.text_height = line.top + static_cast<float>(newlines_left + 1) * item.line_height;
            while (line.length > 0 && text[line.begin + line.length - 1] == ' ') {
                --line.length; // a space at the end would put the line off centre
            }
            lines.push_back(line);
            ++item.line_count;
        }
    }

    // When a column is too full Clay squeezes the texts in it to a line each. Asks for their
    // whole height instead; false when none was squeezed.
    bool protect_text_heights() {
        bool squeezed = false;
        for (Item &item : items) {
            const LayoutStyle &style = *item.source.style;
            const float height = item.text_height + style.padding.top + style.padding.bottom;
            if (item.metrics != nullptr && style.height.kind == LayoutLength::Kind::Fit &&
                item.box.size.y + tolerance < std::min(height, style.max_height)) {
                item.min_height = height;
                squeezed = true;
            }
        }
        return squeezed;
    }

    void write_back(view::ViewTree &tree) const {
        for (const Item &item : items) {
            Vec2 position;
            if (item.source.depth == 0) {
                const LayoutStyle &style = *item.source.style;
                const Rect area = root_area(tree, style);
                const view::LayoutPoint pivot = style.pivot.value_or(style.anchor);
                position = {area.position.x + style.offset.x +
                                anchor_fraction(style.anchor.horizontal) * area.size.x -
                                anchor_fraction(pivot.horizontal) * item.box.size.x,
                            area.position.y + style.offset.y +
                                anchor_fraction(style.anchor.vertical) * area.size.y -
                                anchor_fraction(pivot.vertical) * item.box.size.y};
            } else {
                const Vec2 &parent = items[item.parent].box.position;
                position = {item.box.position.x - parent.x, item.box.position.y - parent.y};
            }
            const std::span<const view::TextLine> all_lines(lines.data(), lines.size());
            tree.set_layout_result(item.source.node, position, item.box.size,
                                   item.line_count == 0
                                       ? std::span<const view::TextLine>{}
                                       : all_lines.subspan(item.first_line, item.line_count));
        }
    }
};

LayoutPass::LayoutPass() : impl_(std::make_unique<Impl>()) {}

LayoutPass::~LayoutPass() = default;

bool LayoutPass::run(view::ViewTree &tree, const assets::Assets &assets) {
    Impl &impl = *impl_;
    if (impl.laid_out_revision == tree.layout_revision() && !impl.font_loaded(assets)) {
        return false;
    }
    impl.laid_out_revision = tree.layout_revision();
    impl.gather(tree, assets);
    if (impl.items.empty()) {
        return false;
    }
    impl.reserve();
    if (impl.arena == nullptr) {
        SDL_Log("cogs: ui: layout: out of memory for %d elements", static_cast<int>(impl.capacity));
        return false;
    }
    impl.solve(tree);
    if (impl.protect_text_heights()) {
        impl.solve(tree);
    }
    impl.write_back(tree);
    return true;
}

} // namespace cogs::ui
