#include "host_commands.h"

#include "cogs/core/version.h"
#include "cogs/debug/console_state.h"
#include "cogs/debug/debug_host.h"
#include "cogs/input/binding_names.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cogs::debug {

namespace {

using Values = std::vector<CommandValue>;

void add_help(CommandRegistry &commands) {
    const auto names = [&commands](std::string_view) {
        std::vector<std::string> all;
        for (const Command *command : commands.commands()) {
            all.push_back(command->name);
        }
        return all;
    };
    commands.add({"help",
                  "says how to use a command",
                  Tier::Display,
                  {{"command", ArgumentType::Choice, true, names}},
                  [&commands](const Values &values, const CommandOutput &print) {
                      if (values.empty()) {
                          print("list shows every command, help <command> says how to use one");
                          return;
                      }
                      const Command &command = *commands.find(std::get<std::string>(values[0]));
                      print("usage: " + usage(command));
                      print(command.help);
                  }});
}

void add_list(CommandRegistry &commands) {
    commands.add({"list", "lists every command", Tier::Display, {},
                  [&commands](const Values &, const CommandOutput &print) {
                      for (const Command *command : commands.commands()) {
                          print(command->name + " (" + tier_name(command->tier) +
                                "): " + command->help);
                      }
                  }});
}

// `show`, `hide` or, for no `visibility`, `toggle`
void add_visibility(DebugHost &host, std::string name, std::string help,
                    std::optional<bool> visibility) {
    const auto displays = [&host](std::string_view) {
        std::vector<std::string> all;
        for (WindowInfo &window : host.windows()) {
            all.push_back(std::move(window.name));
        }
        return all;
    };
    host.commands().add({std::move(name),
                         std::move(help),
                         Tier::Display,
                         {{"display", ArgumentType::Choice, false, displays}},
                         [&host, visibility](const Values &values, const CommandOutput &print) {
                             const auto &display = std::get<std::string>(values[0]);
                             const bool visible =
                                 visibility.value_or(!host.window_visible(display));
                             host.show_window(display, visible);
                             print(display + (visible ? " shown" : " hidden"));
                         }});
}

void add_stat(DebugHost &host) {
    host.commands().add({"stat",
                         "turns a small readout on or off, or with neither the other way",
                         Tier::Display,
                         {{"name", ArgumentType::Choice, false,
                           [&host](std::string_view) { return host.stats(); }},
                          {"on|off", ArgumentType::Bool, true}},
                         [&host](const Values &values, const CommandOutput &print) {
                             const auto &name = std::get<std::string>(values[0]);
                             const bool visible = values.size() > 1 ? std::get<bool>(values[1])
                                                                    : !host.stat_visible(name);
                             host.show_stat(name, visible);
                             print(name + (visible ? " on" : " off"));
                         }});
}

std::string key_name(SDL_Scancode key) {
    return input::binding_text({input::InputSource::Key, static_cast<std::uint32_t>(key)});
}

SDL_Scancode key_value(const CommandValue &value) {
    return static_cast<SDL_Scancode>(std::get<std::int64_t>(value));
}

void add_binds(DebugHost &host) {
    host.commands().add(
        {"bind",
         "has a key run a line while the console is closed; with no line says what it runs, with no "
         "key lists every bind",
         Tier::Display,
         {{"key", ArgumentType::Key, true}, {"line", ArgumentType::Rest, true}},
         [&host](const Values &values, const CommandOutput &print) {
             ConsoleState &console = host.console();
             if (values.empty()) {
                 for (const auto &[key, line] : console.binds()) {
                     print(key_name(key) + " runs " + line);
                 }
                 return;
             }
             const SDL_Scancode key = key_value(values[0]);
             if (values.size() > 1 && !console.bind(key, std::get<std::string>(values[1]))) {
                 print("the grave key opens the console, so it cannot be bound");
                 return;
             }
             const std::string *line = console.bound(key);
             print(key_name(key) + (line != nullptr ? " runs " + *line : " is not bound"));
         }});
    host.commands().add({"unbind",
                         "has a key run nothing",
                         Tier::Display,
                         {{"key", ArgumentType::Key}},
                         [&host](const Values &values, const CommandOutput &print) {
                             const SDL_Scancode key = key_value(values[0]);
                             const bool was_bound = host.console().unbind(key);
                             print(key_name(key) + (was_bound ? " unbound" : " is not bound"));
                         }});
}

} // namespace

void add_host_commands(DebugHost &host) {
    CommandRegistry &commands = host.commands();
    add_help(commands);
    add_list(commands);
    add_visibility(host, "show", "shows a display", true);
    add_visibility(host, "hide", "hides a display", false);
    add_visibility(host, "toggle", "shows or hides a display", std::nullopt);
    add_stat(host);
    add_binds(host);
    commands.add({"clear", "empties the console", Tier::Display, {},
                  [&commands](const Values &, const CommandOutput &) {
                      commands.clear_scrollback();
                  }});
    commands.add({"report", "saves a report from which the game can be played again", Tier::Display,
                  {},
                  [&host](const Values &, const CommandOutput &print) {
                      print(host.save_report("command"));
                  }});
    commands.add({"version", "prints the engine's version", Tier::Display, {},
                  [](const Values &, const CommandOutput &print) {
                      print(std::string("Cogs ") + version());
                  }});
}

} // namespace cogs::debug
