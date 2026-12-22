#include "cogs/game/scripted_app.h"

#include "cogs/core/memory.h"
#include "cogs/core/version.h"
#include "cogs/render/message_screen.h"
#include "cogs/render/render.h"

#ifdef COGS_DEV_TOOLS
#include "cogs/dev/hot_reload.h"
#else
namespace cogs::dev {
class HotReload {}; // never made: hot reload is compiled out
} // namespace cogs::dev
#endif

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#ifdef SDL_PLATFORM_EMSCRIPTEN
#include <emscripten/html5.h>
#endif

#include <array>
#include <cinttypes>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>

namespace cogs::game {

namespace {

constexpr std::string_view failure_lines[] = {
    "SOMETHING WENT WRONG", "THE GAME HAS TO CLOSE.", "PRESS ANY KEY OR TAP TO CLOSE IT."};
constexpr float failure_letter_dp = 3.0f;
// so that a press meant for the game does not close the message before it is seen
constexpr std::uint64_t failure_least_frames = 20;

std::string bundle_name(const std::string &bundle_path) {
    std::size_t slash = bundle_path.find_last_of("/\\");
    std::string name = slash == std::string::npos ? bundle_path : bundle_path.substr(slash + 1);
    std::size_t dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

AppConfig scripted_config(const std::string &name) {
    AppConfig config;
    config.title = name; // until startGame names the game
    // the script reads input once a frame and keeps its own clock, paused or not
    config.input_every_frame = true;
    return config;
}

// Phones have only fullscreen; a browser says whether its pages may ask, as some phones' may not.
bool supports_fullscreen() {
#if defined(SDL_PLATFORM_EMSCRIPTEN)
    EmscriptenFullscreenChangeEvent status{};
    return emscripten_get_fullscreen_status(&status) == EMSCRIPTEN_RESULT_SUCCESS &&
           status.fullscreenEnabled;
#elif defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    return false;
#else
    return true;
#endif
}

// Whether a game may close itself: a page cannot, and phones leave it to the system.
constexpr bool supports_quit() {
#if defined(SDL_PLATFORM_EMSCRIPTEN) || defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    return false;
#else
    return true;
#endif
}

std::uint32_t button_bit(std::uint8_t button) {
    return button >= 1 && button <= 32 ? std::uint32_t{1} << (button - 1) : 0;
}

// `text` as a JSON string, quotes included.
std::string json_string(std::string_view text) {
    std::string quoted = "\"";
    for (char character : text) {
        if (character == '"' || character == '\\') {
            quoted += '\\';
            quoted += character;
        } else if (static_cast<unsigned char>(character) < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof(escaped), "\\u%04x", character);
            quoted += escaped;
        } else {
            quoted += character;
        }
    }
    return quoted + "\"";
}

} // namespace

ScriptedApp::ScriptedApp(ScriptedAppConfig config)
    : App(scripted_config(bundle_name(config.bundle_path))), app_config_(std::move(config)),
      name_(bundle_name(app_config_.bundle_path)) {
    input_source().set_pointer_claim([this](input::PointerPosition position) {
        return runtime_ != nullptr && runtime_->claims_pointer(position);
    });
}

ScriptedApp::~ScriptedApp() = default;

AppResult ScriptedApp::init() {
    std::printf("Cogs %s (%s): %s\n", version(), render::backend_name(), name_.c_str());
    const CommandLine &command_line = config().command_line;
    render::RenderOptions options;
    options.software = command_line.software;
    options.capture = !command_line.capture_path.empty();
    debug_.set_visible(command_line.overlay); // F1 toggles it
    if (!renderer_.init(window(), options) || !vfs_.mount(app_config_.assets_dir)) {
        return AppResult::Failure;
    }
    audio_.init(); // a machine with no playback device runs silent
    GameRuntimeOptions runtime_options;
    runtime_options.storage_dir = command_line.storage_dir;
    runtime_options.use_player_folder = true;
    runtime_options.modules = app_config_.modules;
    runtime_options.supports_fullscreen = supports_fullscreen();
    runtime_options.supports_quit = supports_quit();
    runtime_options.pause_on_error = debug::debug_host_built && !command_line.no_error_pause;
    runtime_ = std::make_unique<GameRuntime>(assets_, audio_, runtime_options);
    runtime_->connect_input(input_source());
    update_metrics(); // start() may place things by them
    if (!runtime_->load_file(app_config_.bundle_path)) {
        SDL_Log("%s: the game did not start", name_.c_str());
        if (runtime_options.pause_on_error && runtime_->last_error()) {
            show_error(*runtime_->last_error());
        }
        set_quit_result(AppResult::Failure);
        return AppResult::Continue; // to say so on screen
    }
    adopt_setup();
#ifdef COGS_DEV_TOOLS
    hot_reload_ = std::make_unique<dev::HotReload>(assets_, audio_, app_config_.bundle_path);
#endif
    return AppResult::Continue;
}

void ScriptedApp::adopt_setup() {
    const GameSetup &setup = runtime_->setup();
    if (!setup.title.empty()) {
        SDL_SetWindowTitle(window(), setup.title.c_str());
    }
    // the runtime has set this map already; again here to drop a frame gathered under the last
    // script's action ids
    set_action_map(runtime_->action_map());
    apply_fullscreen();
}

void ScriptedApp::apply_fullscreen() {
    const std::optional<bool> wanted = runtime_->take_fullscreen_request();
    if (!wanted || !runtime_->options().supports_fullscreen) {
        return;
    }
    const bool is_fullscreen = (SDL_GetWindowFlags(window()) & SDL_WINDOW_FULLSCREEN) != 0;
    if (*wanted != is_fullscreen && !SDL_SetWindowFullscreen(window(), *wanted)) {
        SDL_Log("%s: cannot change fullscreen: %s", name_.c_str(), SDL_GetError());
    }
}

bool ScriptedApp::over_overlay(float x, float y) const {
    // both all zero while hidden
    for (const debug::PanelRect &panel : {debug_.panel_rect(), debug_.error_panel_rect()}) {
        if (panel.width > 0.0f && x >= panel.x && y >= panel.y && x < panel.x + panel.width &&
            y < panel.y + panel.height) {
            return true;
        }
    }
    return false;
}

void ScriptedApp::show_error(const script::ScriptError &error) {
    debug_.show_error({error.label, error.message, error.traceback});
}

// A key, a button or a tap once the failure message has been up a moment, but not on a panel.
bool ScriptedApp::closes_failed_game(const SDL_Event &event) const {
    if (runtime_ == nullptr || !runtime_->failed() || failure_frames_ < failure_least_frames) {
        return false;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        return !event.key.repeat;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        const float density = SDL_GetWindowPixelDensity(window());
        return !over_overlay(event.button.x * density, event.button.y * density);
    }
    case SDL_EVENT_FINGER_DOWN: {
        const view::Vec2 pixels = window_pixels();
        return !over_overlay(event.tfinger.x * pixels.x, event.tfinger.y * pixels.y);
    }
    default:
        return false;
    }
}

// A press that begins on the overlay's panel belongs to the overlay until it is released, and a
// press that begins on the game to the game, wherever the pointer then goes.
bool ScriptedApp::claims_input(const SDL_Event &event) {
    float density = window() != nullptr ? SDL_GetWindowPixelDensity(window()) : 1.0f;
    switch (event.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        std::uint32_t bit = button_bit(event.button.button);
        if (game_buttons_ == 0 &&
            (overlay_buttons_ != 0 ||
             over_overlay(event.button.x * density, event.button.y * density))) {
            overlay_buttons_ |= bit;
            return true;
        }
        game_buttons_ |= bit;
        return false;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        std::uint32_t bit = button_bit(event.button.button);
        if ((overlay_buttons_ & bit) != 0) {
            overlay_buttons_ &= ~bit;
            return true;
        }
        game_buttons_ &= ~bit;
        return false;
    }
    case SDL_EVENT_MOUSE_MOTION:
        if (overlay_buttons_ != 0) {
            return true;
        }
        return game_buttons_ == 0 &&
               over_overlay(event.motion.x * density, event.motion.y * density);
    case SDL_EVENT_FINGER_DOWN: {
        view::Vec2 window = window_pixels();
        if (over_overlay(event.tfinger.x * window.x, event.tfinger.y * window.y)) {
            overlay_fingers_.push_back(event.tfinger.fingerID);
            return true;
        }
        return false;
    }
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        for (std::size_t index = 0; index < overlay_fingers_.size(); ++index) {
            if (overlay_fingers_[index] == event.tfinger.fingerID) {
                if (event.type != SDL_EVENT_FINGER_MOTION) {
                    overlay_fingers_.erase(overlay_fingers_.begin() +
                                           static_cast<std::ptrdiff_t>(index));
                }
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

AppResult ScriptedApp::event(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        renderer_.resize(static_cast<std::uint32_t>(event.window.data1),
                         static_cast<std::uint32_t>(event.window.data2));
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        if (runtime_ != nullptr) {
            runtime_->set_backgrounded(true);
        }
        break;
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        if (runtime_ != nullptr) {
            runtime_->set_backgrounded(false);
        }
        break;
    default:
        break;
    }
    if (debug_.process_event(event)) {
        return AppResult::Continue;
    }
    if (closes_failed_game(event)) {
        request_quit(AppResult::Failure);
    }
    return App::event(event);
}

view::Vec2 ScriptedApp::window_pixels() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window(), &width, &height);
    return {static_cast<float>(width), static_cast<float>(height)};
}

void ScriptedApp::update_metrics() {
    const CommandLine &command_line = config().command_line;
    const float density = SDL_GetWindowPixelDensity(window());
    view::DisplayMetrics metrics = runtime_->tree().metrics(); // keeps the UI scale
    metrics.pixel_size = window_pixels();
    if (!(density > 0.0f) || metrics.pixel_size.x <= 0.0f || metrics.pixel_size.y <= 0.0f) {
        return; // eg minimised: the last layout stands
    }
    metrics.display_scale = command_line.display_scale > 0.0f
                                ? command_line.display_scale
                                : SDL_GetWindowDisplayScale(window());
    view::EdgeInsets insets; // in points until scaled below
    int width = 0;
    int height = 0;
    SDL_Rect safe{};
    if (command_line.safe_area) {
        const std::array<float, 4> &edges = *command_line.safe_area;
        insets = {edges[0], edges[1], edges[2], edges[3]};
    } else if (SDL_GetWindowSize(window(), &width, &height) &&
               SDL_GetWindowSafeArea(window(), &safe)) {
        insets = {static_cast<float>(safe.x), static_cast<float>(safe.y),
                  static_cast<float>(width - safe.x - safe.w),
                  static_cast<float>(height - safe.y - safe.h)};
    }
    metrics.safe_insets = {insets.left * density, insets.top * density, insets.right * density,
                           insets.bottom * density};
    runtime_->tree().set_metrics(metrics);
}

void ScriptedApp::frame(std::uint64_t real_delta_ns) {
    if (debug_.take_resume()) {
        runtime_->resume_from_error();
    }
#ifdef COGS_DEV_TOOLS
    if (!runtime_->failed()) {
        const dev::ReloadResult reload = hot_reload_->update(runtime_, SDL_GetTicksNS());
        if (reload == dev::ReloadResult::Reloaded) {
            debug_.hide_error(); // the new version may have fixed it
            adopt_setup();
        } else if (reload == dev::ReloadResult::Failed) {
            show_error(hot_reload_->failure());
        }
    }
#endif
    assets_.pump();
    audio_.pump();
    update_metrics(); // read every frame, so no size, scale or safe-area event is missed
    if (runtime_->failed()) {
        return;
    }
    runtime_->queue_input(input());
    bool paused = runtime_->clock().paused();
    const bool was_held = runtime_->held_by_error();
    FrameReport report = runtime_->frame(real_delta_ns);
    if (!was_held && runtime_->held_by_error()) {
        show_error(*runtime_->last_error());
    }
    if (runtime_->failed()) {
        set_quit_result(AppResult::Failure); // however it then closes
    }
    if (paused) {
        ++paused_frames_;
        paused_ticks_ += report.ticks;
    }
    apply_fullscreen();
    if (runtime_->quit_requested()) {
        request_quit();
    }
}

void ScriptedApp::draw_failure() {
    ++failure_frames_;
    const render::Vec2 viewport = {static_cast<float>(renderer_.width()),
                                   static_cast<float>(renderer_.height())};
    render::draw_message_screen(sprites_, renderer_.pass(), viewport,
                                failure_letter_dp * runtime_->tree().pixels_per_dp(),
                                failure_lines);
}

void ScriptedApp::render(double /*alpha*/) {
    ++frames_;
    if (renderer_.state() == render::RendererState::Failed) {
        // nothing can draw again, eg the device was lost or never came on web
        SDL_Log("%s: the renderer failed; quitting", name_.c_str());
        request_quit(AppResult::Failure);
        return;
    }
    if (!renderer_.begin_frame()) {
        return;
    }
    if (!gpu_created_) { // begin_frame() is true only once the renderer is Ready
        sprites_.create(renderer_);
        debug_.init(window(), renderer_); // without it the game runs on, with no overlay
        gpu_created_ = true;
    }
    if (runtime_->failed()) {
        draw_failure();
    } else {
        runtime_->tree().render(renderer_.pass(), sprites_, assets_);
    }
    debug_.begin_frame(last_step());
    debug_.end_frame(renderer_.pass()); // last, over the game
    error_panel_frames_ += debug_.error_panel_rect().width > 0.0f ? 1 : 0;
    renderer_.end_frame();
    ++frames_drawn_;
}

void ScriptedApp::quit() {
    if (runtime_ != nullptr) {
        runtime_->flush_files(); // first, however the app came to close
    }
    const char *name = name_.c_str();
    const std::string &capture_path = config().command_line.capture_path;
    if (!capture_path.empty() && render::write_png(renderer_.capture(), capture_path.c_str())) {
        std::printf("%s: wrote %s\n", name, capture_path.c_str());
    }
    render::FrameStats last_frame = renderer_.frame_stats();
    std::printf("%s: last frame %u draw calls, %u sprites\n", name, last_frame.draw_calls,
                last_frame.sprites);
    std::uint64_t gpu_errors = renderer_.error_count();
    if (gpu_errors != 0) {
        std::printf("%s: %" PRIu64 " WebGPU errors\n", name, gpu_errors);
    }
    std::uint64_t ticks = 0;
    std::uint64_t script_errors = 0;
    std::size_t nodes = 0;
    view::Vec2 screen;
    view::EdgeInsets safe; // dp
    std::string scenes = "[";
    std::string rungs = "[";
    std::uint64_t error_holds = 0;
    if (runtime_ != nullptr) {
        ticks = runtime_->clock().tick_count();
        script_errors = runtime_->error_count();
        nodes = runtime_->node_count();
        screen = runtime_->tree().screen_size();
        const float scale = runtime_->tree().pixels_per_dp();
        const view::EdgeInsets &insets = runtime_->tree().metrics().safe_insets;
        safe = {insets.left / scale, insets.top / scale, insets.right / scale,
                insets.bottom / scale};
        for (const std::string &scene : runtime_->scene_stack()) {
            scenes += (scenes.size() > 1 ? "," : "") + json_string(scene);
        }
        for (int rung : runtime_->recovery_rungs()) {
            rungs += (rungs.size() > 1 ? "," : "") + std::to_string(rung);
        }
        error_holds = runtime_->error_holds();
        if (runtime_->setup().tick_rate == 0) {
            ticks = 0; // a turn-based game's clock runs no ticks it uses
        }
    }
    scenes += "]";
    rungs += "]";
    std::printf("%s: %" PRIu64 " script errors, %zu nodes, %" PRIu64 " ticks, %" PRIu64
                " frames (%" PRIu64 " drawn, %" PRIu64 " paused) in %.3f s\n",
                name, script_errors, nodes, ticks, frames_, frames_drawn_, paused_frames_,
                static_cast<double>(clock().elapsed_ns()) / nanoseconds_per_second);
    hot_reload_.reset();
    runtime_.reset(); // closes the script before the services it used go
    audio_.shutdown();
    assets_.release_scope(assets::AssetScope::Scene);
    debug_.shutdown();
    renderer_.shutdown(); // before the host destroys the window

    const MemoryStats memory = memory::stats(); // before the host frees the window and SDL quits
    for (std::size_t index = 0; index < mem_category_count; ++index) {
        const CategoryStats &category = memory.categories[index];
        std::printf("%s: memory %-7s %10" PRIu64 " bytes now, %10" PRIu64 " peak\n", name,
                    mem_category_name(static_cast<MemCategory>(index)), category.current_bytes,
                    category.peak_bytes);
    }
    // one JSON line, last of all, for tools that read the run
    std::printf("{\"app\":%s,\"frames\":%" PRIu64 ",\"frames_drawn\":%" PRIu64 ",\"ticks\":%" PRIu64
                ",\"paused_frames\":%" PRIu64 ",\"paused_ticks\":%" PRIu64
                ",\"draw_calls\":%u,\"sprites\":%u,\"script_errors\":%" PRIu64
                ",\"recovery_rungs\":%s,\"error_holds\":%" PRIu64 ",\"error_panel_frames\":%" PRIu64
                ",\"nodes\":%zu,\"scenes\":%s,\"screen_width\":%g,\"screen_height\":%g"
                ",\"safe_area\":[%g,%g,%g,%g],\"gpu_errors\":%" PRIu64 ",\"memory_peak_bytes\":{",
                json_string(name_).c_str(), frames_, frames_drawn_, ticks, paused_frames_,
                paused_ticks_, last_frame.draw_calls, last_frame.sprites, script_errors,
                rungs.c_str(), error_holds, error_panel_frames_, nodes,
                scenes.c_str(), screen.x, screen.y, safe.left, safe.top, safe.right, safe.bottom,
                gpu_errors);
    for (std::size_t index = 0; index < mem_category_count; ++index) {
        std::printf("%s\"%s\":%" PRIu64, index == 0 ? "" : ",",
                    mem_category_name(static_cast<MemCategory>(index)),
                    memory.categories[index].peak_bytes);
    }
    std::printf("}}\n");
}

} // namespace cogs::game
