#pragma once

#include "sis_eval/http_client.hpp"

#include <filesystem>
#include <string>

namespace sis_eval::net::detail {

[[nodiscard]] TransferResult transfer_ftp(const std::string& url, const std::filesystem::path* destination,
                                          const config::SourceConfig& options);

}  // namespace sis_eval::net::detail
