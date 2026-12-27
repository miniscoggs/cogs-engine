#include "gpu_test_support.h"

#include "cogs/core/arena.h"
#include "cogs/core/memory.h"
#include "cogs/debug/debug_host.h"
#include "cogs/debug/perf.h"
#include "cogs/input/input.h"
#include "cogs/render/sprite_batch.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <doctest/doctest.h>
#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint32_t frame_width = 640;
constexpr std::uint32_t frame_height = 480;
constexpr cogs::render::Color clear_color = {0.1, 0.2, 0.3, 1.0};
constexpr int settle_frames = 3;     // an auto-sized ImGui window measures itself before it shows
constexpr int panel_edge_pixels = 2; // the panel border's anti-aliased fringe

// A static scene, a backdrop and two squares, with the overlay drawn over it when it is visible.
struct OverlayScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    cogs::render::Camera2D camera;
    cogs::debug::DebugHost host;

    OverlayScene() {
        cogs::test::init_software_renderer(renderer, clear_color, frame_width, frame_height);
        REQUIRE(batch.create(renderer));
        camera.viewport = {static_cast<float>(frame_width), static_cast<float>(frame_height)};
        cogs::debug::register_perf(host);
        REQUIRE(host.init(nullptr, renderer));
    }

    cogs::render::Image draw() {
        arena.reset();
        for (int index = 0; index < 2; ++index) {
            cogs::render::Sprite square;
            square.position = {index == 0 ? 200.0f : -200.0f, index == 0 ? -150.0f : 100.0f};
            square.size = {160.0f, 120.0f};
            square.color = index == 0 ? cogs::render::Color{1.0, 0.5, 0.0, 1.0}
                                      : cogs::render::Color{0.2, 0.9, 0.4, 1.0};
            batch.draw(square);
        }
        cogs::StepResult step;
        step.ticks = 1;
        step.frame_ns = 16'666'667;
        return cogs::test::draw_frame(renderer, [this, &step](cogs::render::RenderPass &pass) {
            batch.flush(pass, camera);
            host.begin_frame(step);
            host.end_frame(pass);
        });
    }
};

bool inside(const cogs::debug::PanelRect &panel, std::uint32_t x, std::uint32_t y, int grow) {
    const float pixel_x = static_cast<float>(x) + 0.5f;
    const float pixel_y = static_cast<float>(y) + 0.5f;
    return pixel_x >= panel.x - grow && pixel_x < panel.x + panel.width + grow &&
           pixel_y >= panel.y - grow && pixel_y < panel.y + panel.height + grow;
}

bool same_pixel(const cogs::render::Image &first, const cogs::render::Image &second,
                std::uint32_t x, std::uint32_t y) {
    const std::size_t offset = (std::size_t{y} * first.width + x) * 4;
    return std::memcmp(&first.pixels[offset], &second.pixels[offset], 4) == 0;
}

SDL_Event key_down(SDL_Keycode key, bool repeat) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = key;
    event.key.repeat = repeat;
    return event;
}

SDL_Event scancode_event(SDL_Scancode scancode, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = scancode;
    event.key.down = down;
    return event;
}

SDL_Event button_event(bool down, float x, float y) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = down;
    event.button.x = x;
    event.button.y = y;
    return event;
}

SDL_Event motion_event(float x, float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = x;
    event.motion.y = y;
    return event;
}

SDL_Event wheel_event(float x, float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.y = 1.0f;
    event.wheel.mouse_x = x;
    event.wheel.mouse_y = y;
    return event;
}

// a finger at a point of the frame, which SDL gives as fractions of it
SDL_Event finger_event(SDL_EventType type, float x, float y) {
    SDL_Event event{};
    event.type = type;
    event.tfinger.touchID = 1;
    event.tfinger.fingerID = 1;
    event.tfinger.x = x / static_cast<float>(frame_width);
    event.tfinger.y = y / static_cast<float>(frame_height);
    return event;
}

constexpr float probe_x = 100.0f; // where the probe window is, and its size
constexpr float probe_y = 60.0f;
constexpr float probe_width = 200.0f;
constexpr float probe_height = 150.0f;

int place_probe() {
    ImGui::SetNextWindowPos(ImVec2(probe_x, probe_y));
    ImGui::SetNextWindowSize(ImVec2(probe_width, probe_height));
    return ImGuiWindowFlags_NoResize;
}

} // namespace

TEST_CASE("the overlay changes the frame inside its panel and nothing outside it") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    CHECK(scene.host.window_rect("perf").width == 0.0f);

    scene.host.show_window("perf");
    cogs::render::Image with;
    for (int frame = 0; frame < settle_frames; ++frame) {
        with = scene.draw();
    }
    const cogs::debug::PanelRect panel = scene.host.window_rect("perf");
    CAPTURE(panel.x);
    CAPTURE(panel.y);
    CAPTURE(panel.width);
    CAPTURE(panel.height);
    REQUIRE(panel.width > 100.0f);
    REQUIRE(panel.height > 100.0f);
    REQUIRE(panel.x + panel.width <= frame_width);
    REQUIRE(panel.y + panel.height <= frame_height);
    REQUIRE(without.width == with.width);
    REQUIRE(without.height == with.height);

    std::uint64_t inside_pixels = 0;
    std::uint64_t inside_changed = 0;
    std::uint64_t outside_changed = 0;
    for (std::uint32_t y = 0; y < with.height; ++y) {
        for (std::uint32_t x = 0; x < with.width; ++x) {
            const bool changed = !same_pixel(without, with, x, y);
            if (inside(panel, x, y, 0)) {
                ++inside_pixels;
                inside_changed += changed ? 1 : 0;
            } else if (!inside(panel, x, y, panel_edge_pixels)) {
                outside_changed += changed ? 1 : 0;
            }
        }
    }
    CHECK(outside_changed == 0);
    // the panel's translucent background darkens every pixel under it
    CHECK(inside_changed * 10 >= inside_pixels * 9);

    scene.host.show_window("perf", false);
    const cogs::render::Image hidden_again = scene.draw();
    CHECK(hidden_again.pixels == without.pixels);
    CHECK(scene.host.window_rect("perf").width == 0.0f);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("the error panel shows with the overlay hidden, until it is hidden") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    scene.host.show_error({"scene play update", "it broke", "stack traceback:\n\tplay.ts:3"});
    CHECK_FALSE(scene.host.window_visible("perf"));
    const cogs::render::Image with = scene.draw();
    CHECK(scene.host.error_panel_rect().width > 100.0f);
    CHECK(scene.host.window_rect("perf").width == 0.0f);
    CHECK(with.pixels != without.pixels);
    CHECK_FALSE(scene.host.take_resume());

    scene.host.hide_error();
    CHECK(scene.draw().pixels == without.pixels);
    CHECK(scene.host.error_panel_rect().width == 0.0f);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("ImGui's memory counts as ui and is returned at shutdown") {
    const std::uint64_t baseline = cogs::memory::stats()[cogs::MemCategory::ui].current_bytes;
    {
        OverlayScene scene;
        scene.host.show_window("perf");
        scene.draw();
        CHECK(cogs::memory::stats()[cogs::MemCategory::ui].current_bytes > baseline);
        scene.host.shutdown();
        CHECK(cogs::memory::stats()[cogs::MemCategory::ui].current_bytes == baseline);
        cogs::test::check_no_device_errors(scene.renderer);
    }
}

TEST_CASE("F1 toggles the overlay; a held key's repeats do not") {
    cogs::debug::DebugHost host;
    cogs::debug::register_perf(host);
    CHECK_FALSE(host.window_visible("perf"));
    CHECK(host.process_event(key_down(SDLK_F1, false)));
    CHECK(host.window_visible("perf"));
    CHECK(host.process_event(key_down(SDLK_F1, true)) == false);
    CHECK(host.window_visible("perf"));
    CHECK_FALSE(host.process_event(key_down(SDLK_F2, false)));
    CHECK(host.process_event(key_down(SDLK_F1, false)));
    CHECK_FALSE(host.window_visible("perf"));
}

TEST_CASE("a disabled host draws nothing, runs no command and leaves every key to the game") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color, frame_width, frame_height);
    cogs::debug::DebugHost host;
    CHECK(host.enabled());
    host.disable();
    CHECK_FALSE(host.enabled());
    int frames_heard = 0;
    int commands_run = 0;
    host.on_frame([&frames_heard](const cogs::StepResult &) { ++frames_heard; });
    cogs::debug::Command count;
    count.name = "count";
    count.run = [&commands_run](const auto &...) { ++commands_run; };
    CHECK(host.commands().add(count));
    CHECK(host.register_window({"probe", "Probe", {}, [] {}, place_probe}));
    CHECK(host.init(nullptr, renderer));
    CHECK_FALSE(host.initialised());

    CHECK(host.run_command("count")); // taken, so that the app does not report it as well
    CHECK(commands_run == 0);
    host.show_window("probe");
    host.show_error({"what", "message", "traceback"});
    for (const SDL_Scancode key : {SDL_SCANCODE_F1, SDL_SCANCODE_GRAVE}) {
        CHECK_FALSE(host.claims_input(scancode_event(key, true)));
        CHECK_FALSE(host.process_event(scancode_event(key, true)));
        CHECK_FALSE(host.claims_input(scancode_event(key, false)));
    }
    CHECK_FALSE(host.window_visible("console"));
    CHECK_FALSE(host.begin_frame({}));
    CHECK(frames_heard == 0);
    CHECK(host.window_rect("probe").width == 0.0f);
    CHECK(host.error_panel_rect().width == 0.0f);
}

TEST_CASE("the overlay needs a ready renderer") {
    cogs::render::Renderer renderer; // never initialised
    cogs::debug::DebugHost host;
    CHECK_FALSE(host.init(nullptr, renderer));
    CHECK_FALSE(host.initialised());
    host.show_window("error");
    CHECK_FALSE(host.begin_frame(cogs::StepResult{}));
}

TEST_CASE("a registered window is listed, and draws and reports its rectangle while shown") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    int draws = 0;
    const auto draw_probe = [&draws] {
        ++draws;
        ImGui::TextUnformatted("probe");
    };
    CHECK(scene.host.register_window(
        {"probe", "Probe", cogs::debug::Tier::Dev, draw_probe, place_probe}));
    CHECK_FALSE(scene.host.register_window({"probe", "Another", {}, {}, {}}));
    const std::vector<cogs::debug::WindowInfo> windows = scene.host.windows();
    REQUIRE(windows.size() == 4);
    CHECK(windows[0].name == "error");
    CHECK(windows[1].name == "console");
    CHECK(windows[2].name == "perf");
    CHECK(windows[3].name == "probe");
    CHECK(windows[3].title == "Probe");
    CHECK(windows[3].tier == cogs::debug::Tier::Dev);
    CHECK_FALSE(windows[3].visible);
    CHECK(scene.draw().pixels == without.pixels);
    CHECK(draws == 0);

    CHECK(scene.host.show_window("probe"));
    CHECK_FALSE(scene.host.show_window("nothing"));
    CHECK(scene.host.window_visible("probe"));
    const cogs::render::Image with = scene.draw();
    CHECK(draws == 1);
    const cogs::debug::PanelRect rect = scene.host.window_rect("probe");
    CHECK(rect.x == probe_x);
    CHECK(rect.y == probe_y);
    CHECK(rect.width == probe_width);
    CHECK(rect.height == probe_height);
    CHECK_FALSE(same_pixel(without, with, 200, 150)); // its background, over the clear colour
    CHECK(same_pixel(without, with, 50, 30));

    CHECK(scene.host.show_window("probe", false));
    CHECK(scene.host.window_rect("probe").width == 0.0f);
    CHECK(scene.draw().pixels == without.pixels);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a stat that is on is drawn along the bottom and takes no presses") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    int asked = 0;
    const auto read_probe = [&asked] {
        ++asked;
        return std::string("probe 12345");
    };
    CHECK(scene.host.register_stat({"probe", read_probe}));
    CHECK_FALSE(scene.host.register_stat({"probe", {}}));
    CHECK(scene.host.stats() ==
          std::vector<std::string>{"fps", "frame", "draws", "memory", "ticks", "probe"});
    CHECK_FALSE(scene.host.show_stat("nothing"));
    CHECK(scene.draw().pixels == without.pixels);
    CHECK(asked == 0);

    const auto output = [&scene](const std::string &line) {
        scene.host.run_command(line);
        return scene.host.commands().scrollback().back();
    };
    CHECK(output("stat probe") == "probe on");
    CHECK(output("stat probe on") == "probe on");
    CHECK(scene.host.stat_visible("probe"));
    cogs::render::Image with;
    for (int frame = 0; frame < settle_frames; ++frame) {
        with = scene.draw();
    }
    CHECK(asked == settle_frames);
    CHECK_FALSE(same_pixel(without, with, 14, frame_height - 14));
    CHECK(same_pixel(without, with, 14, frame_height / 2));
    CHECK_FALSE(scene.host.claims_input(button_event(true, 14, frame_height - 14)));

    CHECK(output("stat probe") == "probe off");
    CHECK(output("stat nothing") == "usage: stat <name> [on|off]");
    CHECK(scene.draw().pixels == without.pixels);
    for (const std::string &name : scene.host.stats()) {
        scene.host.show_stat(name);
    }
    scene.draw(); // every one of the performance display's reads without a game
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("with a game the performance display reads its clock and calls") {
    OverlayScene scene;
    cogs::GameClock clock(30, 8);
    const std::map<std::string, std::uint32_t> calls = {{"node", 5}, {"tween", 2}};
    cogs::debug::DebugHost host;
    cogs::debug::register_perf(host, [&]() -> std::optional<cogs::debug::GameFigures> {
        return cogs::debug::GameFigures{clock, true, 2048, calls};
    });
    CHECK(host.stats().back() == "calls");
    scene.host.shutdown(); // one host at a time
    REQUIRE(host.init(nullptr, scene.renderer));
    host.show_window("perf");
    host.show_stat("ticks");
    host.show_stat("calls");
    clock.pause(cogs::PauseReason::Menu);
    clock.set_time_scale(0.5);
    for (int frame = 0; frame < settle_frames; ++frame) {
        cogs::test::draw_frame(scene.renderer, [&host](cogs::render::RenderPass &pass) {
            host.begin_frame(cogs::StepResult{});
            host.end_frame(pass);
        });
    }
    CHECK(host.window_rect("perf").height > 100.0f);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a press on a registered window stays from the game and one beside it does not") {
    OverlayScene scene;
    scene.host.register_window({"probe", "Probe", {}, {}, place_probe});
    scene.host.show_window("probe");
    for (int frame = 0; frame < settle_frames; ++frame) {
        scene.draw();
    }
    cogs::input::Input input;
    input.set_pointer_space(static_cast<float>(frame_width), static_cast<float>(frame_height),
                            1.0f);
    cogs::input::InputFrame frame;
    // hands the events over as the app host does; how many pointer events reached the game
    const auto pointer_events = [&](const std::vector<SDL_Event> &events) {
        for (const SDL_Event &event : events) {
            if (!scene.host.claims_input(event)) {
                input.handle_event(event);
            }
        }
        input.end_frame(frame);
        return frame.pointer_events().size();
    };
    CHECK(pointer_events({button_event(true, 150, 100), button_event(false, 150, 100)}) == 0);
    CHECK(pointer_events({button_event(true, 20, 20), button_event(false, 20, 20)}) == 2);
    // a press keeps to where it began until it is released
    CHECK(pointer_events({button_event(true, 150, 100), motion_event(20, 20),
                          button_event(false, 20, 20)}) == 0);
    CHECK(pointer_events({button_event(true, 20, 20), motion_event(150, 100),
                          button_event(false, 150, 100)}) == 3);
    CHECK(pointer_events({finger_event(SDL_EVENT_FINGER_DOWN, 150, 100),
                          finger_event(SDL_EVENT_FINGER_UP, 20, 20)}) == 0);
    CHECK(pointer_events({finger_event(SDL_EVENT_FINGER_DOWN, 20, 20),
                          finger_event(SDL_EVENT_FINGER_UP, 20, 20)}) == 2);
    CHECK(scene.host.claims_input(wheel_event(150, 100)));
    CHECK_FALSE(scene.host.claims_input(wheel_event(20, 20)));

    scene.host.show_window("probe", false);
    CHECK(pointer_events({button_event(true, 150, 100), button_event(false, 150, 100)}) == 2);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("keys are the host's while a window wants text, and F1 and the grave key always") {
    OverlayScene scene;
    char typed[16] = "";
    bool wants_text = false;
    const auto draw_field = [&typed, &wants_text] {
        if (wants_text) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::InputText("field", typed, sizeof(typed));
    };
    scene.host.register_window({"probe", "Probe", {}, draw_field, place_probe});
    scene.host.show_window("probe");
    scene.draw();
    SDL_Event text{};
    text.type = SDL_EVENT_TEXT_INPUT;
    CHECK(scene.host.claims_input(scancode_event(SDL_SCANCODE_F1, true)));
    CHECK(scene.host.claims_input(scancode_event(SDL_SCANCODE_F1, false)));
    CHECK(scene.host.claims_input(scancode_event(SDL_SCANCODE_GRAVE, true)));
    CHECK_FALSE(scene.host.claims_input(scancode_event(SDL_SCANCODE_A, true)));
    CHECK_FALSE(scene.host.claims_input(text));

    wants_text = true;
    for (int frame = 0; frame < settle_frames; ++frame) {
        scene.draw();
    }
    CHECK(scene.host.claims_input(text));
    CHECK_FALSE(scene.host.claims_input(scancode_event(SDL_SCANCODE_A, false))); // held before
    CHECK(scene.host.claims_input(scancode_event(SDL_SCANCODE_B, true)));
    scene.host.show_window("probe", false);
    CHECK(scene.host.claims_input(scancode_event(SDL_SCANCODE_B, false))); // its press was too
    CHECK_FALSE(scene.host.claims_input(scancode_event(SDL_SCANCODE_B, true)));
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("the grave key opens the console across the top, which runs what is typed") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    SDL_Event text{};
    text.type = SDL_EVENT_TEXT_INPUT;
    text.text.text = "`";
    const auto send = [&scene](const SDL_Event &event) {
        const bool claimed = scene.host.claims_input(event);
        scene.host.process_event(event);
        return claimed;
    };
    const auto draw_frames = [&scene] {
        cogs::render::Image image;
        for (int frame = 0; frame < settle_frames; ++frame) {
            image = scene.draw();
        }
        return image;
    };
    CHECK(send(scancode_event(SDL_SCANCODE_GRAVE, true)));
    CHECK(send(text)); // the character the key itself types
    CHECK(send(scancode_event(SDL_SCANCODE_GRAVE, false)));
    CHECK_FALSE(scene.host.process_event(text)); // from elsewhere, so it goes to the console
    CHECK(scene.host.window_visible("console"));
    CHECK(send(scancode_event(SDL_SCANCODE_A, true))); // before its first frame, too

    const cogs::render::Image with = draw_frames();
    const cogs::debug::PanelRect rect = scene.host.window_rect("console");
    CHECK(rect.x == 0.0f);
    CHECK(rect.y == 0.0f);
    CHECK(rect.width == frame_width);
    CHECK(rect.height > 100.0f);
    CHECK(rect.height < frame_height / 2.0f);
    CHECK_FALSE(same_pixel(without, with, 300, 50));
    CHECK(same_pixel(without, with, 300, static_cast<std::uint32_t>(rect.height) + 5));

    ImGuiIO &io = ImGui::GetIO(); // offscreen there is no SDL backend to hand it events
    CHECK(io.WantTextInput);      // the input line has the keyboard
    const auto press = [&io, &draw_frames](ImGuiKey key) {
        io.AddKeyEvent(key, true);
        io.AddKeyEvent(key, false);
        draw_frames();
    };
    io.AddInputCharactersUTF8("vers");
    press(ImGuiKey_Tab);
    press(ImGuiKey_Enter);
    const auto &scrollback = scene.host.commands().scrollback();
    REQUIRE(scrollback.size() == 2);
    CHECK(scrollback[0] == "> version");
    io.AddInputCharactersUTF8("help");
    press(ImGuiKey_Enter); // still typing into the line
    CHECK(scrollback.size() == 4);
    press(ImGuiKey_UpArrow);
    press(ImGuiKey_UpArrow);
    press(ImGuiKey_Enter);
    CHECK(scrollback.back() == scrollback[1]);

    scene.host.show_window("perf"); // the stats keep clear of it
    draw_frames();
    CHECK(scene.host.window_rect("perf").y >= rect.height);
    CHECK(send(scancode_event(SDL_SCANCODE_GRAVE, true)));
    CHECK_FALSE(scene.host.window_visible("console"));
    CHECK_FALSE(send(scancode_event(SDL_SCANCODE_B, true))); // the game's again at once
    CHECK_FALSE(send(text));
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a bound key runs its line while the console is closed, and the game never sees it") {
    OverlayScene scene;
    const auto press = [&scene](SDL_Scancode scancode) {
        const SDL_Event down = scancode_event(scancode, true);
        const bool claimed = scene.host.claims_input(down);
        CHECK(scene.host.process_event(down) == claimed);
        const SDL_Event up = scancode_event(scancode, false);
        CHECK(scene.host.claims_input(up) == claimed);
        scene.host.process_event(up);
        return claimed;
    };
    const auto output = [&scene](const std::string &line) {
        scene.host.commands().clear_scrollback();
        scene.host.run_command(line);
        return scene.host.commands().scrollback().back();
    };
    CHECK_FALSE(press(SDL_SCANCODE_F5));
    CHECK(output("bind F5 show error") == "F5 runs show error");
    CHECK(press(SDL_SCANCODE_F5));
    CHECK(scene.host.window_visible("error"));
    CHECK(output("bind F5") == "F5 runs show error");
    CHECK(output("bind") == "F5 runs show error");
    CHECK(output("bind ` version") == "the grave key opens the console, so it cannot be bound");

    CHECK(output("bind F5 bind F5 hide error") == "F5 runs bind F5 hide error");
    CHECK(press(SDL_SCANCODE_F5)); // a line that binds its own key anew
    CHECK(output("bind F5") == "F5 runs hide error");
    scene.host.show_window("console");
    CHECK(scene.host.claims_input(scancode_event(SDL_SCANCODE_F5, true)));
    CHECK_FALSE(scene.host.process_event(scancode_event(SDL_SCANCODE_F5, true)));
    CHECK(scene.host.window_visible("error"));
    scene.host.show_window("console", false);
    CHECK(output("unbind F5") == "F5 unbound");
    CHECK(output("unbind F5") == "F5 is not bound");
    CHECK_FALSE(scene.host.process_event(scancode_event(SDL_SCANCODE_F5, true)));
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("the host's commands show and hide windows and describe the rest") {
    using Lines = std::vector<std::string>;
    cogs::debug::DebugHost host; // needs no renderer until it draws
    cogs::debug::register_perf(host);
    cogs::debug::CommandRegistry &commands = host.commands();
    const auto output = [&commands](const std::string &line) {
        commands.clear_scrollback();
        commands.run(line);
        const auto &scrollback = commands.scrollback(); // the line itself comes first
        return Lines(scrollback.begin() + (scrollback.empty() ? 0 : 1), scrollback.end());
    };
    CHECK(host.run_command("show perf"));
    CHECK(host.window_visible("perf"));
    CHECK(output("hide perf") == Lines{"perf hidden"});
    CHECK_FALSE(host.window_visible("perf"));
    CHECK(output("toggle perf") == Lines{"perf shown"});
    CHECK(output("toggle perf") == Lines{"perf hidden"});
    CHECK(output("show nothing").back() == "usage: show <display>");
    host.register_window({"probe", "Probe", {}, {}, {}});
    CHECK(commands.complete("show p").candidates == Lines{"perf", "probe"});

    CHECK(output("help show") == Lines{"usage: show <display>", "shows a display"});
    CHECK(output("help").size() == 1);
    CHECK(commands.complete("help h").candidates == Lines{"help", "hide"});
    const Lines listed = output("list");
    CHECK(listed.size() == commands.commands().size());
    CHECK(std::find(listed.begin(), listed.end(), "hide (display): hides a display") !=
          listed.end());
    CHECK(output("version").front().substr(0, 5) == "Cogs ");
    CHECK(output("clear").empty());
    CHECK(commands.scrollback().empty());
}

TEST_CASE("the report command prints where the report is, or why there is none") {
    OverlayScene scene;
    const auto output = [&scene] {
        scene.host.run_command("report");
        return scene.host.commands().scrollback().back();
    };
    CHECK(output() == "there is no game to report on");
    bool succeeds = false;
    scene.host.set_reporter(
        [&succeeds](std::string_view reason, const cogs::debug::ErrorReport *error)
            -> std::optional<cogs::debug::SavedReport> {
            CHECK(std::string(reason) == "command");
            CHECK(error == nullptr);
            if (!succeeds) {
                return std::nullopt;
            }
            return cogs::debug::SavedReport{"reports/a.json", "somewhere/reports/a.json"};
        });
    CHECK(output() == "the report could not be saved; the log says why");
    succeeds = true;
    CHECK(output() == "somewhere/reports/a.json");
}

TEST_CASE("a host started again keeps its commands") {
    OverlayScene scene; // init() begins with a shutdown()
    CHECK(scene.host.run_command("show error"));
    CHECK(scene.host.window_visible("error"));
    cogs::test::check_no_device_errors(scene.renderer);
}
