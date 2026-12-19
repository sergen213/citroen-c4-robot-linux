#pragma once

#include "core/settings.hpp"

#include <ostream>

namespace c4 {

// Runs settings.asset_tool against the read-only settings.game_dir and writes JSON to out.
// Returns 0 on success; --validate-assets returns 1 when any asset is missing or malformed.
int run_asset_tool(const Settings& settings, std::ostream& out);

} // namespace c4
