#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cogs::crash {

#ifdef _WIN32
using PathText = std::wstring;
#else
using PathText = std::string;
#endif

PathText path_text(const std::string &path); // from UTF-8

// A file written by unbuffered system calls alone, as a crashed process may neither allocate nor
// lock. The first write makes it, over any earlier one.
class File {
  public:
    explicit File(const PathText &path) : path_(path.c_str()) {}
    ~File();
    File(const File &) = delete;
    File &operator=(const File &) = delete;

    void write(std::string_view text);
    void write(std::uint64_t number); // in decimal

  private:
    const PathText::value_type *path_;
#ifdef _WIN32
    void *file_ = nullptr;
#else
    int file_ = -1;
#endif
    bool failed_ = false; // the rest is then left out
};

// Runs in the crashed process, on whichever thread crashed: no allocation, no lock, no Lua. `what`
// names what happened, eg "access violation". One that writes nothing leaves no file.
using Writer = void (*)(const void *context, File &file, std::string_view what);

// Desktop builds of the optimised profiles only, elsewhere nothing: from now on an unhandled
// exception, a terminate or a fatal signal has the target written, once, and then ends the process
// as it would have without this.
void install();
bool installed();

// What a crash writes and where, in place of any earlier target. The context must stay as it is
// until clear_target(), which does nothing once another has taken its place.
void set_target(const std::string &path, Writer writer, const void *context);
void clear_target(const void *context);

} // namespace cogs::crash
