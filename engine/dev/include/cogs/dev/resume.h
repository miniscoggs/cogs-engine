#pragma once

#include "cogs/game/game_runtime.h"

namespace cogs::dev {

// Writes the game (what a hot reload carries over) and its clock to resume.json in its storage
// folder. False, having logged why, when that failed; also when no game is running or it keeps no
// files, which is not logged.
bool save_resume(game::GameRuntime &runtime);

// Has the runtime's next load carry on with the game in resume.json, clock included; its pause
// reasons are left to its scenes. When there is no such file, it is damaged, or it is of another
// game or stateVersion, the game starts afresh and why is logged.
void resume_game(game::GameRuntime &runtime);

} // namespace cogs::dev
