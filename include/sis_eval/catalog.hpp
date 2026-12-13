#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/http_client.hpp"
#include "sis_eval/time.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace sis_eval::data {

enum class ProductKind { Broadcast, PreciseOrbit, PreciseClock };

[[nodiscard]] std::string product_kind_name(ProductKind kind);

struct ProductCandidate {
    ProductKind kind = ProductKind::Broadcast;
    std::string filename;
    std::string catalog_url;
    std::string download_url;
    std::string row_path;
    std::int64_t id = 0;
    int year = 0;
    std::uint64_t reported_size = 0;
    int timestamp_ms = 0;
    int score = 0;
    std::string match_reason;
};

struct CatalogDiscovery {
    std::string broadcast_catalog_url;
    std::string precise_catalog_url;
    std::string download_url_template;
    std::vector<std::string> evidence;
};

struct CatalogResponse {
    CatalogDiscovery discovery;
    std::vector<ProductCandidate> broadcast;
    std::vector<ProductCandidate> precise_orbit;
    std::vector<ProductCandidate> precise_clock;
};

class CatalogService {
public:
    CatalogService(const config::Config& config, const net::HttpClient& http);

    [[nodiscard]] CatalogDiscovery discover() const;
    [[nodiscard]] std::vector<ProductCandidate> find_candidates(ProductKind kind,
                                                                const CatalogDiscovery& discovery) const;
    [[nodiscard]] CatalogResponse fetch_all(const time::CivilDate& date) const;

private:
    [[nodiscard]] std::vector<ProductCandidate> fetch_direct_candidates(ProductKind kind) const;
    [[nodiscard]] std::vector<ProductCandidate> fetch_json_candidates(ProductKind kind, const std::string& catalog_url,
                                                                      const CatalogDiscovery& discovery,
                                                                      const time::CivilDate& date) const;
    [[nodiscard]] std::vector<ProductCandidate> fetch_html_candidates(ProductKind kind, const std::string& catalog_url,
                                                                      const std::string& html,
                                                                      const CatalogDiscovery& discovery,
                                                                      const time::CivilDate& date) const;

    const config::Config& config_;
    const net::HttpClient& http_;
};

}  // namespace sis_eval::data
