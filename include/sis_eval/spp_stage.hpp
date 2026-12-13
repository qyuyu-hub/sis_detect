#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/logger.hpp"

#include <cstddef>
#include <filesystem>
#include <string>

namespace sis_eval::app {

struct SppStageResult {
    bool success = false;
    std::string run_id;
    std::filesystem::path run_dir;
    std::filesystem::path epochs_csv;
    std::filesystem::path satellites_csv;
    std::filesystem::path summary_csv;
    std::filesystem::path stations_csv;
    std::size_t station_count = 0;
    std::size_t epoch_count = 0;
    std::size_t valid_solution_count = 0;
    std::size_t failed_solution_count = 0;
    std::size_t event_count = 0;
    std::size_t successful_event_count = 0;
};

[[nodiscard]] SppStageResult run_spp_stage(
    const config::Config& config,
    const std::filesystem::path& config_path,
    logging::Logger& logger);

}  // namespace sis_eval::app
