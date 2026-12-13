#pragma once

#include "sis_eval/config.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::net {

struct TransferResult {
    bool ok = false;
    long status_code = 0;
    std::string effective_url;
    std::string content_type;
    std::string content_disposition;
    std::uint64_t bytes_transferred = 0;
    int attempts = 0;
    std::vector<std::uint8_t> body;
    std::string error;
};

class HttpClient {
public:
    explicit HttpClient(const config::SourceConfig& options);

    [[nodiscard]] TransferResult get(const std::string& url) const;
    [[nodiscard]] TransferResult post_json(const std::string& url, const std::string& body) const;
    [[nodiscard]] TransferResult download_to_file(const std::string& url, const std::filesystem::path& destination) const;

    [[nodiscard]] bool protocol_allowed(const std::string& url) const;
    [[nodiscard]] static std::string resolve_url(const std::string& base, const std::string& reference);
    [[nodiscard]] static std::string url_scheme(const std::string& url);

private:
    [[nodiscard]] TransferResult transfer(const std::string& url, const std::string& method, const std::string& body,
                                          const std::filesystem::path* destination) const;
    [[nodiscard]] TransferResult transfer_once(const std::string& url, const std::string& method, const std::string& body,
                                               const std::filesystem::path* destination) const;

    config::SourceConfig options_;
};

}  // namespace sis_eval::net
