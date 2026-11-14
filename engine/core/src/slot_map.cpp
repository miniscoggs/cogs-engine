#include "cogs/core/slot_map.h"

#include <SDL3/SDL_log.h>

#include <atomic>

namespace cogs {

namespace {

void log_stale_handle(const StaleHandleReport &report) {
    if (report.index_in_range) {
        SDL_Log("cogs: stale handle (slot %u, generation %u); the slot is now at generation %u",
                report.index, report.handle_generation, report.slot_generation);
    } else {
        SDL_Log("cogs: handle to slot %u (generation %u) is out of range for its pool",
                report.index, report.handle_generation);
    }
}

std::atomic<StaleHandleReporter> current_reporter{log_stale_handle};

} // namespace

StaleHandleReporter set_stale_handle_reporter(StaleHandleReporter reporter) {
    return current_reporter.exchange(reporter != nullptr ? reporter : log_stale_handle);
}

namespace detail {

void report_stale_handle(const StaleHandleReport &report) { current_reporter.load()(report); }

} // namespace detail

} // namespace cogs
