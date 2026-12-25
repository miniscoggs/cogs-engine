#include "time_tools.h"

#include "cogs/debug/debug_host.h"
#include "cogs/game/game_runtime.h"

#include <SDL3/SDL_stdinc.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cogs::debug {

namespace {

using Values = std::vector<CommandValue>;

constexpr double max_time_scale = 8.0;

// The time commands' shared state: how many ticks are still to be stepped, one a frame.
class TimeTools {
  public:
    explicit TimeTools(const game::DebugTarget &target) : runtime_(target.runtime) {}

    void before_frame() {
        if (steps_left_ == 0 || runtime_ == nullptr || runtime_->held_by_error()) {
            return; // the hold for an error runs no ticks, so the steps wait
        }
        if (!runtime_->held_by_tools()) { // the script let go of the pause
            steps_left_ = 0;
            return;
        }
        runtime_->clock().request_step();
        --steps_left_;
    }

    std::string pause() {
        steps_left_ = 0;
        runtime_->hold_for_tools(true);
        return "paused";
    }

    std::string resume() {
        steps_left_ = 0;
        runtime_->hold_for_tools(false);
        if (runtime_->held_by_error()) {
            return "still held by the error: press Resume in its panel";
        }
        return runtime_->clock().paused() ? "resumed, but the game itself is paused" : "resumed";
    }

    std::string step(std::int64_t count) {
        if (count < 1) {
            return "step: <count> must be at least 1";
        }
        runtime_->hold_for_tools(true);
        steps_left_ += count;
        return "stepping " + std::to_string(count) + (count == 1 ? " tick" : " ticks");
    }

    std::string set_time_scale(double factor) {
        if (factor < 0.0 || factor > max_time_scale) {
            return "timescale: <factor> must be from 0 to 8";
        }
        runtime_->clock().set_time_scale(factor);
        std::array<char, 32> text{};
        SDL_snprintf(text.data(), text.size(), "time scale %g", factor);
        return text.data();
    }

    bool has_game() const { return runtime_ != nullptr; }

  private:
    std::unique_ptr<game::GameRuntime> &runtime_;
    std::int64_t steps_left_ = 0;
};

} // namespace

void add_time_tools(const game::DebugTarget &target) {
    const auto tools = std::make_shared<TimeTools>(target);
    target.before_frame.push_back([tools] { tools->before_frame(); });
    CommandRegistry &commands = target.host.commands();
    // `act` does what the command is for and returns what to print
    const auto add = [&](std::string name, std::string help, std::vector<CommandArgument> arguments,
                         std::function<std::string(const Values &)> act) {
        commands.add({std::move(name), std::move(help), Tier::Dev, std::move(arguments),
                      [tools, act = std::move(act)](const Values &values,
                                                    const CommandOutput &print) {
                          print(tools->has_game() ? act(values) : "there is no game running");
                      }});
    };
    add("pause", "stops the game's ticks and tweens until resume", {},
        [tools](const Values &) { return tools->pause(); });
    add("resume", "ends the pause of the pause and step commands", {},
        [tools](const Values &) { return tools->resume(); });
    add("step", "runs a number of ticks, one by default, a frame each, and stays paused",
        {{"count", ArgumentType::Int, true}}, [tools](const Values &values) {
            return tools->step(values.empty() ? 1 : std::get<std::int64_t>(values[0]));
        });
    add("timescale", "sets how fast the game's ticks run, from 0 to 8; 1 is real time",
        {{"factor", ArgumentType::Number}}, [tools](const Values &values) {
            return tools->set_time_scale(std::get<double>(values[0]));
        });
}

} // namespace cogs::debug
