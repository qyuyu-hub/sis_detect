#pragma once

#include "sis_eval/catalog.hpp"
#include "sis_eval/downloader.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::data {

void write_manifest(const std::filesystem::path& path, const time::CivilDate& date, const std::string& run_id,
                    const CatalogDiscovery& discovery, const std::vector<DownloadedProduct>& products,
                    bool overall_success);

}  // namespace sis_eval::data
