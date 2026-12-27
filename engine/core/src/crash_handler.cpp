#include "cogs/core/crash_handler.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <exception>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace cogs::crash {

#ifdef _WIN32

PathText path_text(const std::string &path) {
    const int size = static_cast<int>(path.size());
    PathText text(static_cast<std::size_t>(
                      MultiByteToWideChar(CP_UTF8, 0, path.data(), size, nullptr, 0)),
                  L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.data(), size, text.data(), static_cast<int>(text.size()));
    return text;
}

File::~File() {
    if (file_ != nullptr) {
        CloseHandle(file_);
    }
}

void File::write(std::string_view text) {
    if (file_ == nullptr && !failed_) {
        file_ = CreateFileW(path_, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) {
            file_ = nullptr;
            failed_ = true;
        }
    }
    while (!text.empty() && !failed_) {
        constexpr std::size_t most = 1u << 30;
        DWORD written = 0;
        failed_ = WriteFile(file_, text.data(), static_cast<DWORD>(std::min(text.size(), most)),
                            &written, nullptr) == 0 ||
                  written == 0;
        text.remove_prefix(written);
    }
}

#else

PathText path_text(const std::string &path) { return path; }

File::~File() {
    if (file_ >= 0) {
        close(file_);
    }
}

void File::write(std::string_view text) {
    if (file_ < 0 && !failed_) {
        file_ = open(path_, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        failed_ = file_ < 0;
    }
    while (!text.empty() && !failed_) {
        const ssize_t written = ::write(file_, text.data(), text.size());
        failed_ = written <= 0;
        text.remove_prefix(failed_ ? 0 : static_cast<std::size_t>(written));
    }
}

#endif

void File::write(std::uint64_t number) {
    std::array<char, 20> digits; // enough for any
    std::size_t begin = digits.size();
    do {
        digits[--begin] = static_cast<char>('0' + number % 10);
        number /= 10;
    } while (number > 0);
    write(std::string_view(digits.data() + begin, digits.size() - begin));
}

namespace {

struct Target {
    PathText path;
    Writer writer = nullptr;
    std::atomic<const void *> context = nullptr; // null while there is no target
};

Target &target() {
    static auto *const kept = new Target; // never destroyed, as a crash may come after main
    return *kept;
}

} // namespace

void set_target(const std::string &path, Writer writer, const void *context) {
    Target &current = target();
    current.context = nullptr;
    current.path = path_text(path);
    current.writer = writer;
    current.context = context;
}

void clear_target(const void *context) {
    target().context.compare_exchange_strong(context, nullptr);
}

#ifdef COGS_CRASH_HANDLER

namespace {

bool is_installed = false;
std::atomic_flag crashed; // a crash often comes with a second, eg a terminate's abort

void write_target(std::string_view what) {
    if (crashed.test_and_set()) {
        return;
    }
    const Target &current = target(); // made by install()
    if (const void *context = current.context) {
        File file(current.path);
        current.writer(context, file, what);
    }
}

[[noreturn]] void on_terminate() {
    write_target("terminate, eg by an uncaught C++ exception");
    std::abort();
}

#ifdef _WIN32

constexpr DWORD cpp_exception = 0xE06D7363; // what MSVC throws C++ exceptions as

std::string_view exception_name(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
        return "access violation";
    case EXCEPTION_STACK_OVERFLOW:
        return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION:
        return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        return "division by zero";
    case EXCEPTION_IN_PAGE_ERROR:
        return "in-page error";
    case cpp_exception:
        return "uncaught C++ exception";
    default:
        break;
    }
    static std::array<char, 18> text = {'e', 'x', 'c', 'e', 'p', 't', 'i', 'o', 'n', ' '};
    for (std::size_t digit = 0; digit < 8; ++digit) {
        text[10 + digit] = "0123456789ABCDEF"[(code >> (28 - 4 * digit)) & 0xF];
    }
    return {text.data(), text.size()};
}

LONG WINAPI on_exception(EXCEPTION_POINTERS *exception) {
    write_target(exception_name(exception->ExceptionRecord->ExceptionCode));
    return EXCEPTION_CONTINUE_SEARCH;
}

void on_abort(int /*signal*/) { write_target("abort"); }

void install_handlers() {
    ULONG stack_bytes = 32 * 1024; // left for the handler when the stack overflows
    SetThreadStackGuarantee(&stack_bytes);
    SetUnhandledExceptionFilter(on_exception);
    std::signal(SIGABRT, on_abort);
}

#else

std::string_view signal_name(int signal) {
    switch (signal) {
    case SIGSEGV:
        return "segmentation fault";
    case SIGBUS:
        return "bus error";
    case SIGILL:
        return "illegal instruction";
    case SIGFPE:
        return "arithmetic error";
    default:
        return "abort";
    }
}

// SA_RESETHAND has put the default back: returning runs the failed instruction, or abort(), into it.
void on_signal(int signal) { write_target(signal_name(signal)); }

void install_handlers() {
    static std::array<char, 64 * 1024> stack; // as a stack overflow leaves none
    stack_t alternate{};
    alternate.ss_sp = stack.data();
    alternate.ss_size = stack.size();
    sigaltstack(&alternate, nullptr);
    struct sigaction action {};
    action.sa_handler = on_signal;
    action.sa_flags = SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) {
        sigaction(signal, &action, nullptr);
    }
}

#endif

} // namespace

void install() {
    if (is_installed) {
        return;
    }
    is_installed = true;
    target(); // made now, as the handler may not allocate
    std::set_terminate(on_terminate);
    install_handlers();
}

bool installed() { return is_installed; }

#else

void install() {}
bool installed() { return false; }

#endif

} // namespace cogs::crash
