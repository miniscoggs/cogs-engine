#include "cogs/game/scripted_app.h"

#include "cogs/core/json_text.h"
#include "cogs/core/memory.h"
#include "cogs/core/version.h"
#include "cogs/render/message_screen.h"
#include "cogs/render/render.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_video.h>

#ifdef SDL_PLATFORM_EMSCRIPTEN
#include <emscripten/html5.h>
#endif

#include <array>
#include <cinttypes>
#include <cstdio>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace cogs::game {

namespace {

constexpr std::string_view failure_lines[] = {
    "SOMETHING WENT WRONG", "THE GAME HAS TO CLOSE.", "PRESS ANY KEY OR TAP TO CLOSE IT."};
constexpr std::string_view reported_failure_lines[] = {
    failure_lines[0], failure_lines[1], "A REPORT WAS SAVED.", failure_lines[2]};
constexpr float failure_letter_dp = 3.0f;
// so that a press meant for the game does not close the message before it is seen
constexpr std::uint64_t failure_least_frames = 20;

std::string bundle_name(const std::string &bundle_path) {
    std::size_t slash = bundle_path.find_last_of("/\\");
    std::string name = slash == std::string::npos ? bundle_path : bundle_path.substr(slash + 1);
    std::size_t dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

bool is_absolute(const std::string &path) {
    return path.starts_with('/') || path.starts_with('\\') || path.find(':') == 1; // eg C:/game
}

// The config with its relative paths, which a staged build has, made absolute: the player may start
// it from any folder.
ScriptedAppConfig located(ScriptedAppConfig config) {
    const char *folder = SDL_GetBasePath(); // ends in a separator
    if (folder == nullptr) {
        return config;
    }
    const auto locate = [folder](std::string &path) {
        if (!is_absolute(path)) {
            path.insert(0, folder);
        }
    };
    locate(config.bundle_path);
    for (std::string &directory : config.asset_dirs) {
        locate(directory);
    }
    return config;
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

} // namespace

ScriptedApp::ScriptedApp(ScriptedAppConfig config)
    : App(scripted_config(bundle_name(config.bundle_path))), app_config_(located(std::move(config))),
      name_(bundle_name(app_config_.bundle_path)) {
    input_source().set_pointer_claim([this](input::PointerPosition position) {
        return runtime_ != nullptr && runtime_->claims_pointer(position);
    });
}

ScriptedApp::~ScriptedApp() = default;

AppResult ScriptedApp::init() {
    log_tail_.start();
    std::printf("Cogs %s (%s): %s\n", version(), render::backend_name(), name_.c_str());
    const CommandLine &command_line = config().command_line;
    render::RenderOptions options;
    options.software = command_line.software;
    options.capture = !command_line.capture_path.empty();
    if (!renderer_.init(window(), options) || !vfs_.mount_all(app_config_.asset_dirs)) {
        return AppResult::Failure;
    }
    audio_.init(); // a machine with no playback device runs silent
    if (app_config_.needs_debug_flag && !command_line.debug) {
        debug_.disable();
    }
    if (command_line.debug && !debug::debug_host_built) {
        SDL_Log("%s: '--debug': not in this build", name_.c_str());
    }
    replay_path_ = command_line.replay_path;
    resume_ = command_line.resume;
    for (const DebugRegistration register_library : app_config_.debug_libraries) {
        register_library({debug_, runtime_, assets_, audio_, app_config_.bundle_path,
                          before_load_, before_frame_, [this] { adopt_setup(); }, after_load_,
                          before_close_, app_config_.modules, replay_path_, resume_, summary_});
    }
    if (!replay_path_.empty()) { // no library took it
        SDL_Log("%s: '--replay': not in this build", name_.c_str());
    }
    if (resume_) {
        SDL_Log("%s: '--resume': not in this build", name_.c_str());
    }
    GameRuntimeOptions runtime_options;
    runtime_options.storage_dir = command_line.storage_dir;
    runtime_options.use_player_folder = true;
    runtime_options.modules = app_config_.modules;
    runtime_options.log_tail = &log_tail_;
    runtime_options.supports_fullscreen = supports_fullscreen();
    runtime_options.supports_quit = supports_quit();
    runtime_options.pause_on_error = debug_.enabled() && !command_line.no_error_pause;
    runtime_ = std::make_unique<GameRuntime>(assets_, audio_, runtime_options);
    runtime_->connect_input(input_source());
    update_metrics(); // start() may place things by them
    for (const std::function<void()> &step : before_load_) {
        step();
    }
    if (!runtime_->load_file(app_config_.bundle_path)) {
        SDL_Log("%s: the game did not start", name_.c_str());
        if (runtime_options.pause_on_error && runtime_->last_error()) {
            show_error(*runtime_->last_error());
        }
        set_quit_result(AppResult::Failure);
        return AppResult::Continue; // to say so on screen
    }
    adopt_setup();
    if (debug_.enabled()) {
        debug_.use_storage(runtime_->storage_folder());
        debug_.set_reporter([this](std::string_view reason, const debug::ErrorReport *error) {
            return save_report(reason, error);
        });
    }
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
    for (const std::function<void()> &step : after_load_) {
        step();
    }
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

void ScriptedApp::show_error(const script::ScriptError &error) {
    debug_.show_error({error.label, error.message, error.traceback});
}

std::optional<debug::SavedReport> ScriptedApp::save_report(std::string_view reason,
                                                           const debug::ErrorReport *error) {
    script::ScriptError about;
    if (error != nullptr) {
        about = {error->what, error->message, error->traceback};
    }
    std::optional<SavedReport> saved =
        runtime_->save_report(reason, error != nullptr ? &about : nullptr);
    if (!saved) {
        return std::nullopt;
    }
    return debug::SavedReport{std::move(saved->name), std::move(saved->path)};
}

// A key, a button or a tap once the failure message has been up a moment.
bool ScriptedApp::closes_failed_game(const SDL_Event &event) const {
    if (runtime_ == nullptr || !runtime_->failed() || failure_frames_ < failure_least_frames) {
        return false;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        return !event.key.repeat;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_FINGER_DOWN:
        return true;
    default:
        return false;
    }
}

bool ScriptedApp::claims_input(const SDL_Event &event) {
    event_claimed_ = debug_.claims_input(event);
    return event_claimed_;
}

void ScriptedApp::command(std::string_view line) {
    if (!debug_.run_command(line)) {
        App::command(line);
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
    if (!event_claimed_ && closes_failed_game(event)) {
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
    if (!runtime_->failed()) {
        for (const std::function<void()> &step : before_frame_) {
            step();
        }
    }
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
    const auto lines = runtime_->final_report() ? std::span<const std::string_view>(reported_failure_lines)
                                                : std::span<const std::string_view>(failure_lines);
    render::draw_message_screen(sprites_, renderer_.pass(), viewport,
                                failure_letter_dp * runtime_->tree().pixels_per_dp(),
                                lines);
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
    for (const std::function<void()> &step : before_close_) {
        step();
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
        if (runtime_->final_report()) {
            summary_["report"] = runtime_->final_report()->name;
        }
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
    std::string panels = "["; // those in the last frame
    for (const debug::WindowInfo &window : debug_.windows()) {
        if (debug_.window_rect(window.name).width > 0.0f) {
            panels += (panels.size() > 1 ? "," : "") + json_string(window.name);
        }
    }
    panels += "]";
    before_load_.clear();
    before_frame_.clear();
    after_load_.clear();
    before_close_.clear();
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
                ",\"panels_drawn\":%s"
                ",\"nodes\":%zu,\"scenes\":%s,\"screen_width\":%g,\"screen_height\":%g"
                ",\"safe_area\":[%g,%g,%g,%g],\"gpu_errors\":%" PRIu64 ",\"memory_peak_bytes\":{",
                json_string(name_).c_str(), frames_, frames_drawn_, ticks, paused_frames_,
                paused_ticks_, last_frame.draw_calls, last_frame.sprites, script_errors,
                rungs.c_str(), error_holds, error_panel_frames_, panels.c_str(), nodes,
                scenes.c_str(), screen.x, screen.y, safe.left, safe.top, safe.right, safe.bottom,
                gpu_errors);
    for (std::size_t index = 0; index < mem_category_count; ++index) {
        std::printf("%s\"%s\":%" PRIu64, index == 0 ? "" : ",",
                    mem_category_name(static_cast<MemCategory>(index)),
                    memory.categories[index].peak_bytes);
    }
    std::printf("}");
    for (const auto &[field, value] : summary_) {
        std::printf(",%s:%s", json_string(field).c_str(), json_string(value).c_str());
    }
    std::printf("}\n");
    log_tail_.stop(); // before SDL quits
}

} // namespace cogs::game
