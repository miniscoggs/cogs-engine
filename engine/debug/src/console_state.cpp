#include "cogs/debug/console_state.h"

#include "cogs/core/json_text.h"
#include "cogs/input/binding_names.h"

#include <SDL3/SDL_log.h>
#include <json.h>

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <utility>

namespace cogs::debug {

namespace {

constexpr std::string_view file_name = "console.json";
constexpr std::size_t history_length = 200;

struct FreeJson {
    void operator()(json_value_s *value) const { std::free(value); }
};

json_value_s *member(const json_object_s &object, std::string_view name) {
    for (const json_object_element_s *element = object.start; element != nullptr;
         element = element->next) {
        if (name == element->name->string) {
            return element->value;
        }
    }
    return nullptr;
}

const json_array_s *array_member(const json_object_s &object, std::string_view name) {
    json_value_s *value = member(object, name);
    return value != nullptr ? json_value_as_array(value) : nullptr;
}

std::string text_member(const json_object_s &object, std::string_view name) {
    json_value_s *value = member(object, name);
    const json_string_s *text = value != nullptr ? json_value_as_string(value) : nullptr;
    return text != nullptr ? std::string(text->string, text->string_size) : std::string();
}

} // namespace

ConsoleState::ConsoleState() : binds_{{SDL_SCANCODE_F1, "toggle perf"}} {}

void ConsoleState::use_storage(std::string_view folder) {
    storage_.reset();
    if (folder.empty()) {
        return;
    }
    storage_.emplace(folder);
    const std::optional<std::string> text = storage_->read(file_name);
    if (text && !from_json(*text)) {
        SDL_Log("cogs-debug: console.json is damaged, so it was set aside");
        storage_->quarantine(file_name);
    }
}

void ConsoleState::remember(std::string_view line) {
    const bool repeated = !history_.empty() && history_.back() == line;
    if (!repeated && !line.empty()) {
        history_.emplace_back(line);
        if (history_.size() > history_length) {
            history_.erase(history_.begin());
        }
        save();
    }
    browsed_ = history_.size();
    typed_.clear();
}

std::optional<std::string> ConsoleState::older(std::string_view typed) {
    if (browsed_ == 0) {
        return std::nullopt;
    }
    if (browsed_ == history_.size()) {
        typed_ = typed;
    }
    return history_[--browsed_];
}

std::optional<std::string> ConsoleState::newer() {
    if (browsed_ == history_.size()) {
        return std::nullopt;
    }
    ++browsed_;
    return browsed_ == history_.size() ? typed_ : history_[browsed_];
}

bool ConsoleState::bind(SDL_Scancode key, std::string_view line) {
    if (key == SDL_SCANCODE_GRAVE) {
        return false;
    }
    binds_[key] = line;
    save();
    return true;
}

bool ConsoleState::unbind(SDL_Scancode key) {
    if (binds_.erase(key) == 0) {
        return false;
    }
    save();
    return true;
}

const std::string *ConsoleState::bound(SDL_Scancode key) const {
    const auto found = binds_.find(key);
    return found != binds_.end() ? &found->second : nullptr;
}

std::string ConsoleState::to_json() const {
    std::string text = "{\"history\":[";
    for (const std::string &line : history_) {
        text += (text.back() == '[' ? "\n" : ",\n") + json_string(line);
    }
    text += "],\n\"binds\":[";
    for (const auto &[key, line] : binds_) {
        const std::string name = input::binding_text(
            {input::InputSource::Key, static_cast<std::uint32_t>(key)});
        text += (text.back() == '[' ? "\n" : ",\n") + ("{\"key\":" + json_string(name)) +
                ",\"line\":" + json_string(line) + "}";
    }
    return text + "]}\n";
}

bool ConsoleState::from_json(std::string_view text) {
    const std::unique_ptr<json_value_s, FreeJson> document(json_parse(text.data(), text.size()));
    const json_object_s *root = document ? json_value_as_object(document.get()) : nullptr;
    const json_array_s *history = root != nullptr ? array_member(*root, "history") : nullptr;
    const json_array_s *binds = root != nullptr ? array_member(*root, "binds") : nullptr;
    if (history == nullptr || binds == nullptr) {
        return false;
    }
    history_.clear();
    for (const json_array_element_s *element = history->start; element != nullptr;
         element = element->next) {
        if (const json_string_s *line = json_value_as_string(element->value)) {
            history_.emplace_back(line->string, line->string_size);
        }
    }
    browsed_ = history_.size();
    binds_.clear();
    for (const json_array_element_s *element = binds->start; element != nullptr;
         element = element->next) {
        const json_object_s *entry = json_value_as_object(element->value);
        const std::optional<input::BindingSource> key =
            entry != nullptr ? input::parse_binding(text_member(*entry, "key")) : std::nullopt;
        if (key && key->source == input::InputSource::Key && key->code != SDL_SCANCODE_GRAVE) {
            binds_[static_cast<SDL_Scancode>(key->code)] = text_member(*entry, "line");
        }
    }
    return true;
}

void ConsoleState::save() {
    if (storage_) {
        storage_->write(file_name, to_json()); // logs a failure itself
    }
}

std::optional<LineCompleter::Result> LineCompleter::next(const CommandRegistry &commands,
                                                         std::string_view line,
                                                         std::size_t cursor) {
    const bool again =
        candidates_.size() > 1 && line == result_.line && cursor == result_.cursor;
    if (again) {
        selected_ = (selected_ + 1) % candidates_.size();
    } else {
        Completion completion = commands.complete(line.substr(0, cursor));
        candidates_ = std::move(completion.candidates);
        selected_ = 0;
        before_ = line.substr(0, completion.start);
        after_ = line.substr(cursor);
    }
    if (candidates_.empty()) {
        return std::nullopt;
    }
    // an only candidate is settled, so the next Tab goes on to the argument after it
    const char *gap = candidates_.size() == 1 && after_.empty() ? " " : "";
    result_.line = before_ + candidates_[selected_] + gap;
    result_.cursor = result_.line.size();
    result_.line += after_;
    return result_;
}

void LineCompleter::line_is(std::string_view line) {
    if (line != result_.line) {
        candidates_.clear();
    }
}

} // namespace cogs::debug
