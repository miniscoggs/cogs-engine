#pragma once

#include <string>
#include <string_view>

namespace cogs {

// `text` as a JSON string, quotes included.
std::string json_string(std::string_view text);

} // namespace cogs
