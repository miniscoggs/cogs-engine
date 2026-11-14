#include "cogs/render/render.h"

#include <webgpu/webgpu.h>

namespace cogs::render {

const char *backend_name() { return "webgpu"; }

} // namespace cogs::render
