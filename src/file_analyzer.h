#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "domain.h"

namespace citadel {

std::vector<std::filesystem::path> collect_input_files(const std::vector<std::string>& inputs,
                                                       std::vector<std::string>& warnings);

std::vector<FileResult> analyze_files_parallel(const std::vector<std::filesystem::path>& files,
                                               const Config& config);

void print_aggregated_report(const Config& config, const std::vector<FileResult>& results);

} // namespace citadel
