#include "cogs/debug/script_displays.h"

#include "cogs/game/native_args.h"
#include "imgui_natives.h"
#include "script_definitions.h"

#include <imgui.h>
#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cogs::debug {

struct ScriptDisplays::Shared {
    DebugHost &host;
    std::vector<std::string> shown; // when their runtime went, for the next one's of the same name
    DefinitionTarget<DebugWindow> target;
};

namespace {

// One runtime's half: the natives and the displays its script defined.
class DisplayModule final : public DrawingModule {
  public:
    explicit DisplayModule(std::shared_ptr<ScriptDisplays::Shared> shared)
        : shared_(std::move(shared)), definitions_(shared_->target) {}

    std::span<const game::ModuleNative> natives() const override;
    std::span<const std::string_view> declared_natives() const override {
        return declared_display_natives();
    }
    void after_script(view::ViewTree &, const assets::Assets &) override {}

    bool taken(const std::string &name) const { return definitions_.taken(name); }
    void define(DebugWindow window) { definitions_.define(std::move(window)); }

    void draw(const std::string &name, int draw_ref);

  private:
    std::shared_ptr<ScriptDisplays::Shared> shared_;
    ScriptDefinitions<DebugWindow> definitions_;
};

struct DrawCall {
    const DrawingModule &module;
    int draw_ref = LUA_NOREF;
};

// Run protected: a display's draw function.
int call_draw(lua_State *state) {
    const auto &call = *static_cast<const DrawCall *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, call.draw_ref);
    lua_call(state, 0, 0);
    check_scopes_closed(state, call.module);
    return 0;
}

void DisplayModule::draw(const std::string &name, int draw_ref) {
    game::GameRuntime &runtime = *shared_->target.runtime;
    if (runtime.failed()) {
        ImGui::TextUnformatted("The script has stopped.");
        return;
    }
    DebugHost &host = shared_->host;
    DrawCall call{*this, draw_ref};
    begin_drawing();
    const bool drawn = call_script(
        runtime, [&host](std::string_view text) { host.commands().print(text); }, name, "display",
        call_draw, &call);
    end_drawing();
    if (!drawn) {
        host.show_window(name, false); // or it would throw again every frame
    }
}

// display_define(name, title, width, height, draw)
int display_define(lua_State *state) {
    auto &module = static_cast<DisplayModule &>(game::native_module(state));
    DebugWindow window;
    window.name = luaL_checkstring(state, 1);
    window.title = luaL_checkstring(state, 2);
    window.width = static_cast<float>(luaL_optnumber(state, 3, window.width));
    window.height = static_cast<float>(luaL_optnumber(state, 4, window.height));
    luaL_argcheck(state, window.width > 0.0f, 3, "must be above 0");
    luaL_argcheck(state, window.height > 0.0f, 4, "must be above 0");
    luaL_checktype(state, 5, LUA_TFUNCTION);
    const bool one_word = !window.name.empty() &&
                          window.name.find_first_of(" \t\r\n\"") == std::string::npos;
    if (!one_word || module.taken(window.name)) {
        return luaL_error(state, "cannot define the display '%s': %s", window.name.c_str(),
                          one_word ? "there is already one of that name"
                                   : "its name is not one word");
    }
    lua_settop(state, 5);
    const int draw_ref = luaL_ref(state, LUA_REGISTRYINDEX); // for as long as the script lives
    window.draw = [&module, name = window.name, draw_ref] { module.draw(name, draw_ref); };
    module.define(std::move(window));
    return 0;
}

std::span<const game::ModuleNative> DisplayModule::natives() const {
    static const std::vector<game::ModuleNative> all = [] {
        std::vector<game::ModuleNative> list = {{"display_define", display_define}};
        const std::span<const game::ModuleNative> drawing = imgui_natives();
        list.insert(list.end(), drawing.begin(), drawing.end());
        return list;
    }();
    return all;
}

} // namespace

ScriptDisplays::ScriptDisplays(DebugHost &host, const std::unique_ptr<game::GameRuntime> &runtime)
    : shared_(std::make_shared<Shared>(Shared{host, {}, {runtime, {}, {}, {}}})) {
    Shared &shared = *shared_;
    shared.target.taken = [&host](const std::string &name) {
        const std::vector<WindowInfo> windows = host.windows();
        return std::any_of(windows.begin(), windows.end(),
                           [&name](const WindowInfo &window) { return window.name == name; });
    };
    shared.target.add = [&shared](DebugWindow window) {
        const std::string name = window.name;
        shared.host.register_window(std::move(window));
        if (std::find(shared.shown.begin(), shared.shown.end(), name) != shared.shown.end()) {
            shared.host.show_window(name);
        }
    };
    shared.target.remove = [&shared](const std::string &name) {
        if (shared.host.window_visible(name)) {
            shared.shown.push_back(name);
        }
        shared.host.unregister_window(name);
    };
}

game::RuntimeModuleFactory ScriptDisplays::module_factory() const {
    return [shared = shared_] { return std::make_unique<DisplayModule>(shared); };
}

void ScriptDisplays::adopt() {
    shared_->target.adopt();
    shared_->shown.clear();
}

} // namespace cogs::debug
