#pragma once

#include <iosfwd>
#include <string>
#include <vector>

#include "tinto/app/app.hpp"

// Scripted situations the sandbox plays through app/ against detached stage workers. Each
// returns 0 when the stage behaved as expected, 1 when it did not, 2 on a usage error.
//   stop-resume <wav>  stop a running transcription, check it paused with a checkpoint,
//                      resume it and wait for it to complete
//   crash <wav>        kill a running worker, check the stage is reported interrupted and
//                      that its other stages are untouched, resume it and wait for completion
namespace tinto::sandbox {

int RunScenario(tinto::app::App& app, const std::vector<std::string>& args, std::ostream& out);

}  // namespace tinto::sandbox
