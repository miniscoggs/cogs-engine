#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::script {

// A place in a script's TypeScript source. line is 1-based.
struct SourceLocation {
    std::string_view source; // relative to the repo, eg "apps/demo/src/rules/move.ts"
    std::uint32_t line = 0;
};

// The line mapping of a version 3 source map, as TypeScriptToLua writes beside a bundle. Only lines
// are kept: each generated line maps to the first segment on it that names a source, and an
// unmapped line directly before a mapped one takes that line's mapping.
class SourceMap {
  public:
    // map_directory is where the map lives relative to the repo; sources are resolved against it
    // and the map's sourceRoot so they come out relative to the repo. Empty on a malformed map,
    // with the reason in error.
    static std::optional<SourceMap> parse(std::string_view json, std::string_view map_directory,
                                          std::string &error);

    // generated_line is 1-based; empty when the line has no mapping, eg TSTL's helper library
    std::optional<SourceLocation> lookup(std::uint32_t generated_line) const;

    // Replaces each "chunk_name:LINE" in text with "source.ts:LINE" where the line is mapped.
    std::string rewrite(std::string_view text, std::string_view chunk_name) const;

    const std::vector<std::string> &sources() const { return sources_; }

  private:
    struct LineEntry {
        std::int32_t source = -1; // index into sources_, or -1 for an unmapped line
        std::uint32_t line = 0;
    };

    std::vector<std::string> sources_;
    std::vector<LineEntry> lines_; // indexed by generated line - 1
};

} // namespace cogs::script
