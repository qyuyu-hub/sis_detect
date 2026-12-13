#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/downloader.hpp"
#include "sis_eval/logger.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::app {

struct Module1Result {
    bool success = false;
    std::string run_id;
    std::filesystem::path run_dir;
    std::filesystem::path manifest_path;
    std::vector<data::DownloadedProduct> products;
};

[[nodiscard]] Module1Result run_module1(const config::Config& config, const std::filesystem::path& config_path,
                                        logging::Logger& logger);

}  // namespace sis_eval::app
