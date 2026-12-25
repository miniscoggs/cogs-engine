#include "host_commands.h"

#include "cogs/core/version.h"
#include "cogs/debug/debug_host.h"

#include <string>
#include <utility>
#include <vector>

namespace cogs::debug {

namespace {

using Values = std::vector<CommandValue>;

void add_help(CommandRegistry &commands) {
    const auto names = [&commands] {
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

// `show` or `hide`
void add_visibility(DebugHost &host, std::string name, std::string help, bool visible) {
    const auto displays = [&host] {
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
                         [&host, visible](const Values &values, const CommandOutput &print) {
                             const auto &display = std::get<std::string>(values[0]);
                             host.show_window(display, visible);
                             print(display + (visible ? " shown" : " hidden"));
                         }});
}

} // namespace

void add_host_commands(DebugHost &host) {
    CommandRegistry &commands = host.commands();
    add_help(commands);
    add_list(commands);
    add_visibility(host, "show", "shows a display", true);
    add_visibility(host, "hide", "hides a display", false);
    commands.add({"clear", "empties the console", Tier::Display, {},
                  [&commands](const Values &, const CommandOutput &) {
                      commands.clear_scrollback();
                  }});
    commands.add({"version", "prints the engine's version", Tier::Display, {},
                  [](const Values &, const CommandOutput &print) {
                      print(std::string("Cogs ") + version());
                  }});
}

} // namespace cogs::debug
