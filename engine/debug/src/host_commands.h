#pragma once

namespace cogs::debug {

class DebugHost;

// Adds the commands every debug build has. The host must stay where it is.
void add_host_commands(DebugHost &host);

} // namespace cogs::debug
