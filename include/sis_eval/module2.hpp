#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/logger.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::app {

struct Module2Result {
    bool success = false;
    std::string run_id;
    std::filesystem::path run_dir;
    std::vector<std::filesystem::path> outputs;
    std::size_t source_records = 0;
    std::size_t output_rows = 0;
    std::size_t valid_rows = 0;
    std::size_t invalid_rows = 0;
};

[[nodiscard]] Module2Result run_module2(const config::Config& config, const std::filesystem::path& config_path,
                                        logging::Logger& logger);

}  // namespace sis_eval::app
