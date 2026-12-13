#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/logger.hpp"
#include "sis_eval/station.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::app {

struct Module3Result {
    bool success = false;
    std::string run_id;
    std::filesystem::path run_dir;
    std::filesystem::path station_catalog_path;
    std::filesystem::path station_catalog_metadata_path;
    std::filesystem::path fault_windows_path;
    std::filesystem::path selection_path;
    std::filesystem::path station_manifest_path;
    std::filesystem::path spp_epoch_path;
    std::filesystem::path spp_satellite_path;
    std::vector<station::VisibilityStats> selected_stations;
    std::vector<station::ObservationDownload> observations;
    std::size_t catalog_station_count = 0;
    std::size_t bds_station_count = 0;
    std::size_t visible_station_count = 0;
    std::size_t observation_available_count = 0;
    std::size_t fault_epoch_count = 0;
    std::size_t fault_window_count = 0;
    std::size_t downloaded_count = 0;
    std::size_t failed_count = 0;
    std::size_t spp_epoch_count = 0;
    std::size_t spp_valid_count = 0;
    std::size_t spp_failed_count = 0;
};

[[nodiscard]] Module3Result run_module3_station_stage(const config::Config& config,
                                                       const std::filesystem::path& config_path,
                                                       logging::Logger& logger);

}  // namespace sis_eval::app
