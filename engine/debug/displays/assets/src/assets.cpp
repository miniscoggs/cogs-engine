#include "cogs/debug/assets.h"

#include <SDL3/SDL_log.h>
#include <imgui.h>

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cogs::debug {

namespace {

using assets::AssetInfo;
using assets::AssetKind;
using assets::AssetScope;
using assets::AssetState;

constexpr float window_width = 520.0f;
constexpr float window_height = 420.0f;
constexpr ImVec4 failed_color(1.0f, 0.45f, 0.4f, 1.0f);

const char *state_name(AssetState state) {
    switch (state) {
    case AssetState::Loading:
        return "loading";
    case AssetState::Ready:
        return "ready";
    case AssetState::Failed:
        return "failed";
    case AssetState::Unloaded:
        break;
    }
    return "unloaded";
}

std::string scope_name(AssetScope scope) {
    if (scope == AssetScope::Global) {
        return "global";
    }
    return scope == AssetScope::Scene ? "scene" : "scope " + std::to_string(scope.handle().index());
}

void draw_table(const std::vector<AssetInfo> &held) {
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable("held", 3, flags)) {
        return;
    }
    ImGui::TableSetupColumn("path", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("state", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("references", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
    for (const AssetInfo &asset : held) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(asset.path.c_str());
        ImGui::TableNextColumn();
        if (asset.state == AssetState::Failed) {
            ImGui::TextColored(failed_color, "%s", state_name(asset.state));
            ImGui::SetItemTooltip("%s", asset.error.c_str());
        } else {
            ImGui::TextUnformatted(state_name(asset.state));
        }
        ImGui::TableNextColumn();
        ImGui::Text("%u", asset.references);
    }
    ImGui::EndTable();
}

void draw(const assets::Assets &assets) {
    struct ListedScope {
        AssetScope scope;
        std::vector<AssetInfo> held;
    };
    std::vector<ListedScope> scopes;
    std::set<std::pair<std::uint64_t, AssetKind>> failed; // once each, however many scopes hold it
    for (const AssetScope scope : assets.scopes()) {
        scopes.push_back({scope, assets.scope_assets(scope)});
        for (const AssetInfo &asset : scopes.back().held) {
            if (asset.state == AssetState::Failed) {
                failed.emplace(asset.id.value(), asset.kind);
            }
        }
    }
    const std::size_t loaded = assets.loaded_count();
    const std::size_t loading = assets.loading_count();
    ImGui::Text("%zu assets in %zu scopes: %zu ready, %zu loading, %zu failed", loaded,
                scopes.size(), loaded - loading - failed.size(), loading, failed.size());
    ImGui::Separator();
    for (const ListedScope &listed : scopes) {
        const assets::ScopeProgress progress = assets.progress(listed.scope);
        // by the whole handle, so a scope made in a released one's slot does not take its state
        const std::string label = "###" + std::to_string(listed.scope.handle().value());
        const std::string text = scope_name(listed.scope) + ": " + std::to_string(progress.ready) +
                                 " ready, " + std::to_string(progress.loading) + " loading, " +
                                 std::to_string(progress.failed) + " failed" + label;
        if (!ImGui::TreeNodeEx(text.c_str(),
                               ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            continue;
        }
        if (listed.held.empty()) {
            ImGui::TextDisabled("holds nothing");
        } else {
            draw_table(listed.held);
        }
        ImGui::TreePop();
    }
}

} // namespace

void register_assets(DebugHost &host, const assets::Assets &assets) {
    SDL_Log("cogs-debug: assets");
    host.register_window({std::string(assets_window), "Assets", Tier::Display,
                          [&assets] { draw(assets); }, {}, window_width, window_height});
}

} // namespace cogs::debug
