#pragma once

#include <filesystem>

#include "domain.h"

namespace citadel {

Config load_config(const std::filesystem::path& config_path);

} // namespace citadel
