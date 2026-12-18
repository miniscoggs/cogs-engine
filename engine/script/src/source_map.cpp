#include "cogs/script/source_map.h"

#include "cogs/core/memory.h"

#include <json.h>

#include <charconv>

namespace cogs::script {

namespace {

// The JSON parse's one allocation, counted as scripts memory.
class JsonDocument {
  public:
    explicit JsonDocument(std::string_view json) {
        json_parse_result_s result{};
        root_ = json_parse_ex(json.data(), json.size(), json_parse_flags_default, allocate, this,
                              &result);
    }
    ~JsonDocument() {
        if (block_ != nullptr) {
            memory::allocator(MemCategory::scripts).deallocate(block_, block_size_, alignment);
        }
    }
    JsonDocument(const JsonDocument &) = delete;
    JsonDocument &operator=(const JsonDocument &) = delete;

    json_object_s *root() const {
        return root_ != nullptr ? json_value_as_object(root_) : nullptr;
    }

  private:
    static constexpr std::size_t alignment = alignof(std::max_align_t);

    static void *allocate(void *user_data, std::size_t size) {
        auto *document = static_cast<JsonDocument *>(user_data);
        document->block_ = memory::allocator(MemCategory::scripts).allocate(size, alignment);
        document->block_size_ = size;
        return document->block_;
    }

    json_value_s *root_ = nullptr;
    void *block_ = nullptr;
    std::size_t block_size_ = 0;
};

json_value_s *member(const json_object_s *object, std::string_view name) {
    for (json_object_element_s *element = object->start; element != nullptr;
         element = element->next) {
        if (std::string_view(element->name->string, element->name->string_size) == name) {
            return element->value;
        }
    }
    return nullptr;
}

std::optional<std::string_view> as_string(json_value_s *value) {
    json_string_s *string = value != nullptr ? json_value_as_string(value) : nullptr;
    if (string == nullptr) {
        return std::nullopt;
    }
    return std::string_view(string->string, string->string_size);
}

int base64_digit(char character) {
    if (character >= 'A' && character <= 'Z') {
        return character - 'A';
    }
    if (character >= 'a' && character <= 'z') {
        return character - 'a' + 26;
    }
    if (character >= '0' && character <= '9') {
        return character - '0' + 52;
    }
    if (character == '+') {
        return 62;
    }
    return character == '/' ? 63 : -1;
}

// One base64 VLQ field: 5 bits a digit, least significant first, bit 5 continues, bit 0 of the
// whole value is the sign.
bool decode_vlq(std::string_view mappings, std::size_t &position, std::int32_t &value) {
    std::int64_t accumulated = 0;
    for (int shift = 0; position < mappings.size() && shift <= 30; shift += 5) {
        int digit = base64_digit(mappings[position++]);
        if (digit < 0) {
            return false;
        }
        accumulated |= static_cast<std::int64_t>(digit & 31) << shift;
        if ((digit & 32) == 0) {
            auto magnitude = static_cast<std::int32_t>(accumulated >> 1);
            value = (accumulated & 1) != 0 ? -magnitude : magnitude;
            return true;
        }
    }
    return false;
}

bool is_absolute(std::string_view path) {
    return path.starts_with('/') || path.starts_with('\\') ||
           (path.size() > 1 && path[1] == ':') || path.find("://") != std::string_view::npos;
}

// Joins the parts and resolves "." and ".." lexically, eg "a/out" + "../src/b.ts" is "a/src/b.ts".
std::string normalise_path(std::string_view directory, std::string_view root,
                           std::string_view source) {
    std::string joined;
    if (!is_absolute(source)) {
        // an empty part adds no "/": with no directory the result must stay relative
        for (std::string_view part : {directory, root}) {
            if (!part.empty()) {
                joined.append(part).append("/");
            }
        }
    }
    joined.append(source);
    for (char &character : joined) {
        if (character == '\\') {
            character = '/';
        }
    }
    if (joined.find("://") != std::string::npos) {
        return joined;
    }

    std::vector<std::string_view> parts;
    std::string_view rest = joined;
    while (!rest.empty()) {
        std::size_t slash = rest.find('/');
        std::string_view part = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
        if (part.empty() || part == ".") {
            continue;
        }
        if (part == ".." && !parts.empty() && parts.back() != "..") {
            parts.pop_back();
        } else {
            parts.push_back(part);
        }
    }
    std::string normalised = joined.starts_with('/') ? "/" : "";
    for (std::size_t index = 0; index < parts.size(); ++index) {
        normalised.append(index > 0 ? "/" : "").append(parts[index]);
    }
    return normalised;
}

} // namespace

std::optional<SourceMap> SourceMap::parse(std::string_view json, std::string_view map_directory,
                                          std::string &error) {
    JsonDocument document(json);
    const json_object_s *root = document.root();
    if (root == nullptr) {
        error = "not a JSON object";
        return std::nullopt;
    }
    json_value_s *version = member(root, "version");
    json_number_s *version_number = version != nullptr ? json_value_as_number(version) : nullptr;
    if (version_number == nullptr ||
        std::string_view(version_number->number, version_number->number_size) != "3") {
        error = "not a version 3 source map";
        return std::nullopt;
    }
    json_value_s *sources_value = member(root, "sources");
    json_array_s *sources = sources_value != nullptr ? json_value_as_array(sources_value) : nullptr;
    std::optional<std::string_view> mappings = as_string(member(root, "mappings"));
    if (sources == nullptr || !mappings) {
        error = "missing sources or mappings";
        return std::nullopt;
    }
    std::string_view source_root = as_string(member(root, "sourceRoot")).value_or("");

    SourceMap map;
    for (json_array_element_s *element = sources->start; element != nullptr;
         element = element->next) {
        std::optional<std::string_view> source = as_string(element->value);
        if (!source) {
            error = "a source is not a string";
            return std::nullopt;
        }
        map.sources_.push_back(normalise_path(map_directory, source_root, *source));
    }

    // every field but the generated column is a delta from the previous segment in the whole map
    std::int32_t source = 0;
    std::int32_t source_line = 0;
    map.lines_.emplace_back();
    std::size_t position = 0;
    while (position < mappings->size()) {
        char separator = (*mappings)[position];
        if (separator == ';' || separator == ',') {
            if (separator == ';') {
                map.lines_.emplace_back();
            }
            ++position;
            continue;
        }
        std::int32_t fields[5] = {};
        int field_count = 0;
        while (position < mappings->size() && (*mappings)[position] != ',' &&
               (*mappings)[position] != ';') {
            if (field_count == 5 || !decode_vlq(*mappings, position, fields[field_count])) {
                error = "malformed mappings";
                return std::nullopt;
            }
            ++field_count;
        }
        if (field_count != 1 && field_count != 4 && field_count != 5) {
            error = "malformed mappings";
            return std::nullopt;
        }
        if (field_count == 1) {
            continue; // a generated column with no source
        }
        source += fields[1];
        source_line += fields[2];
        if (source < 0 || static_cast<std::size_t>(source) >= map.sources_.size() ||
            source_line < 0) {
            error = "a mapping points outside the sources";
            return std::nullopt;
        }
        LineEntry &line = map.lines_.back();
        if (line.source < 0) {
            line = {source, static_cast<std::uint32_t>(source_line) + 1};
        }
    }
    // TSTL leaves the opening line of a multi-line call unmapped, and Lua reports the call there
    for (std::size_t index = 0; index + 1 < map.lines_.size(); ++index) {
        if (map.lines_[index].source < 0 && map.lines_[index + 1].source >= 0) {
            map.lines_[index] = map.lines_[index + 1];
        }
    }
    return map;
}

std::optional<SourceLocation> SourceMap::lookup(std::uint32_t generated_line) const {
    if (generated_line == 0 || generated_line > lines_.size()) {
        return std::nullopt;
    }
    const LineEntry &entry = lines_[generated_line - 1];
    if (entry.source < 0) {
        return std::nullopt;
    }
    return SourceLocation{sources_[static_cast<std::size_t>(entry.source)], entry.line};
}

std::string SourceMap::rewrite(std::string_view text, std::string_view chunk_name) const {
    if (chunk_name.empty()) {
        return std::string(text);
    }
    std::string rewritten;
    std::size_t position = 0;
    for (std::size_t found = text.find(chunk_name, position); found != std::string_view::npos;
         found = text.find(chunk_name, position)) {
        std::size_t colon = found + chunk_name.size();
        std::size_t digits_end = colon + 1;
        while (digits_end < text.size() && text[digits_end] >= '0' && text[digits_end] <= '9') {
            ++digits_end;
        }
        std::uint32_t line = 0;
        std::optional<SourceLocation> location;
        if (colon < text.size() && text[colon] == ':' && digits_end > colon + 1 &&
            std::from_chars(text.data() + colon + 1, text.data() + digits_end, line).ec ==
                std::errc()) {
            location = lookup(line);
        }
        if (location) {
            rewritten.append(text.substr(position, found - position))
                .append(location->source)
                .append(":")
                .append(std::to_string(location->line));
            position = digits_end;
        } else {
            rewritten.append(text.substr(position, colon - position));
            position = colon;
        }
    }
    rewritten.append(text.substr(position));
    return rewritten;
}

} // namespace cogs::script
