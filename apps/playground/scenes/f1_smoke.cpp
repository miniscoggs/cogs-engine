#include "f1_smoke.h"

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>

namespace playground {

namespace {

constexpr double clear_cycle_seconds = 6.0; // one trip round the colour wheel
constexpr double two_pi = 6.283185307179586;
constexpr double cog_spins_per_orbit = 3.0;
constexpr std::int32_t cog_layers = 3;              // above the background's layer 0
constexpr std::int32_t text_layer = cog_layers + 2; // its shadow one below, over every cog
constexpr float text_size = 40.0f;                  // world units per em
constexpr cogs::render::Vec2 text_position = {-F1SmokeScene::scene_width * 0.5f + 24.0f,
                                              -F1SmokeScene::scene_height * 0.5f + 16.0f};
constexpr float text_shadow_offset = 2.0f;

// A colour that moves round the hue wheel as the simulation ticks, so a frozen loop shows.
cogs::render::Color cycling_color(double seconds) {
    double phase = two_pi * seconds / clear_cycle_seconds;
    auto channel = [phase](double offset) { return 0.5 + 0.4 * std::sin(phase + offset); };
    return {channel(0.0), channel(two_pi / 3.0), channel(2.0 * two_pi / 3.0), 1.0};
}

const char *asset_state_name(cogs::assets::AssetState state) {
    switch (state) {
    case cogs::assets::AssetState::Loading:
        return "loading";
    case cogs::assets::AssetState::Ready:
        return "ready";
    case cogs::assets::AssetState::Failed:
        return "failed";
    case cogs::assets::AssetState::Unloaded:
        break;
    }
    return "unloaded";
}

} // namespace

F1SmokeScene::F1SmokeScene(const SceneServices &services)
    : services_(services), text_(services.sprites), quit_action_(services.actions.find("quit")),
      confirm_action_(services.actions.find("confirm")),
      cancel_action_(services.actions.find("cancel")),
      pause_action_(services.actions.find("pause")) {
    using namespace cogs::literals;
    using cogs::assets::AssetScope;
    cogs::assets::Assets &assets = services_.assets;
    background_ = assets.load<cogs::assets::Texture>("sprites/background"_asset, AssetScope::Scene);
    cog_ = assets.load<cogs::assets::Texture>("sprites/cog"_asset, AssetScope::Scene);
    font_ = assets.load<cogs::assets::Font>("fonts/inter"_asset, AssetScope::Scene);
    click_ = assets.load<cogs::assets::Sound>("audio/click"_asset, AssetScope::Scene);
    chime_ = assets.load<cogs::assets::Sound>("audio/confirmation_001"_asset, AssetScope::Scene);
    services_.renderer.set_clear_color(cycling_color(0.0));
}

std::array<F1SmokeScene::OrbitingCog, F1SmokeScene::cog_count> F1SmokeScene::make_cogs() {
    // per layer, bottom first: rings overlap so the layers show
    constexpr std::array<float, cog_layers> radii = {180.0f, 220.0f, 260.0f};
    constexpr std::array<float, cog_layers> sizes = {56.0f, 72.0f, 88.0f};
    constexpr std::array<double, cog_layers> speeds = {0.5, -0.35, 0.2};
    std::array<OrbitingCog, cog_count> cogs;
    for (std::size_t index = 0; index < cog_count; ++index) {
        const auto ring = static_cast<std::size_t>(index % cog_layers);
        const std::size_t ring_count = (cog_count + cog_layers - 1 - ring) / cog_layers;
        OrbitingCog &cog = cogs[index];
        cog.layer = static_cast<std::int32_t>(ring) + 1;
        cog.radius = radii[ring];
        cog.size = sizes[ring];
        cog.angular_speed = speeds[ring];
        cog.angle =
            two_pi * static_cast<double>(index / cog_layers) / static_cast<double>(ring_count);
        cog.previous_angle = cog.angle;
    }
    return cogs;
}

bool F1SmokeScene::tick(const cogs::input::InputFrame &input, double tick_seconds) {
    if (input.pressed(confirm_action_)) {
        ++stats_.confirms;
        play(click_);
    }
    if (input.pressed(cancel_action_)) {
        play(chime_);
    }
    paused_ = paused_ != input.pressed(pause_action_);
    ++ticks_;
    for (OrbitingCog &cog : cogs_) {
        cog.previous_angle = cog.angle;
        cog.angle += paused_ ? 0.0 : cog.angular_speed * tick_seconds;
    }
    for (const cogs::input::PointerEvent &event : input.pointer_events()) {
        if (event.kind == cogs::input::PointerKind::Down) {
            move_nearest_cog(event.position);
        }
    }
    services_.renderer.set_clear_color(cycling_color(static_cast<double>(ticks_) * tick_seconds));
    return !input.pressed(quit_action_);
}

// fits the scene to the target, letterboxed, with world 0,0 at the centre
cogs::render::Camera2D F1SmokeScene::camera(std::uint32_t width, std::uint32_t height) const {
    cogs::render::Camera2D camera;
    camera.viewport = {static_cast<float>(width), static_cast<float>(height)};
    camera.zoom = std::min(camera.viewport.x / scene_width, camera.viewport.y / scene_height);
    return camera;
}

void F1SmokeScene::draw(double alpha) {
    cogs::assets::Assets &assets = services_.assets;
    cogs::render::Sprite background;
    background.size = {scene_width, scene_height};
    background.texture = &assets.get(background_).gpu;
    services_.sprites.draw(background);
    const cogs::render::Texture *cog_texture = &assets.get(cog_).gpu;
    for (const OrbitingCog &cog : cogs_) {
        const double angle = cog.previous_angle + (cog.angle - cog.previous_angle) * alpha;
        cogs::render::Sprite sprite;
        sprite.position = {cog.radius * static_cast<float>(std::cos(angle)),
                           cog.radius * static_cast<float>(std::sin(angle))};
        sprite.size = {cog.size, cog.size};
        sprite.rotation = static_cast<float>(angle * cog_spins_per_orbit);
        const double shade = 0.55 + 0.15 * cog.layer; // nearer layers are brighter
        sprite.color = {shade, shade, shade, 1.0};
        sprite.layer = cog.layer;
        sprite.texture = cog_texture;
        services_.sprites.draw(sprite);
    }
    draw_text();
}

// "Cogs . tick N" with a middle dot over a drop shadow, which batches into the same draw
void F1SmokeScene::draw_text() {
    cogs::assets::Assets &assets = services_.assets;
    if (assets.state(font_) != cogs::assets::AssetState::Ready) {
        return;
    }
    const cogs::assets::Font &font = assets.get(font_);
    text_.set_font(font.metrics, assets.get(font.atlas).gpu);
    char line[64];
    std::snprintf(line, sizeof(line), "Cogs \xC2\xB7 tick %" PRIu64, ticks_);
    text_.draw(line, {text_position.x + text_shadow_offset, text_position.y + text_shadow_offset},
               text_size, {0.0, 0.0, 0.0, 0.6}, text_layer - 1);
    text_box_.position = text_position;
    text_box_.size = text_.draw(line, text_position, text_size, {1.0, 1.0, 1.0, 1.0}, text_layer);
}

void F1SmokeScene::play(cogs::assets::AssetHandle<cogs::assets::Sound> sound) {
    stats_.voices_played += services_.audio.play(services_.assets.get(sound)).is_null() ? 0 : 1;
}

// puts the cog nearest the pointer under it, on the orbit through that point
void F1SmokeScene::move_nearest_cog(cogs::input::PointerPosition position) {
    const cogs::render::Renderer &renderer = services_.renderer;
    cogs::render::Vec2 world =
        camera(renderer.width(), renderer.height()).screen_to_world({position.x, position.y});
    OrbitingCog *nearest = nullptr;
    double nearest_distance = 0.0;
    for (OrbitingCog &cog : cogs_) {
        double delta_x = world.x - cog.radius * std::cos(cog.angle);
        double delta_y = world.y - cog.radius * std::sin(cog.angle);
        double distance = delta_x * delta_x + delta_y * delta_y;
        if (nearest == nullptr || distance < nearest_distance) {
            nearest = &cog;
            nearest_distance = distance;
        }
    }
    nearest->radius = std::hypot(world.x, world.y);
    nearest->angle = std::atan2(world.y, world.x);
    nearest->previous_angle = nearest->angle; // a jump, not a sweep across the scene
    ++stats_.pointer_moves;
}

void F1SmokeScene::print_sound(const char *name,
                               cogs::assets::AssetHandle<cogs::assets::Sound> handle) const {
    const cogs::assets::Assets &assets = services_.assets;
    const cogs::assets::Sound &sound = assets.get(handle);
    std::printf("playground: sound %s %s, %" PRIu64 " frames at %u Hz, %u channels\n", name,
                asset_state_name(assets.state(handle)), sound.frame_count(), sound.sample_rate,
                sound.channels);
}

void F1SmokeScene::print_report() const {
    const cogs::assets::Assets &assets = services_.assets;
    std::printf("playground: confirm pressed %" PRIu64 " times\n", stats_.confirms);
    // tools/verify.py expects "texture sprites/cog ready"
    std::printf("playground: texture sprites/cog %s %ux%u\n", asset_state_name(assets.state(cog_)),
                assets.get(cog_).width, assets.get(cog_).height);
    // tools/verify.py expects "font fonts/inter ready"
    std::printf("playground: font fonts/inter %s, %zu glyphs\n",
                asset_state_name(assets.state(font_)), assets.get(font_).metrics.glyph_count());
    // tools/verify.py expects "sound audio/click ready"
    print_sound("audio/click", click_);
    print_sound("audio/confirmation_001", chime_);
}

} // namespace playground
