#include "sis_eval/catalog.hpp"
#include "sis_eval/config.hpp"
#include "sis_eval/http_client.hpp"
#include "test_framework.hpp"

using namespace sis_eval;

TEST_CASE(catalog_ranks_broadcast_candidates_and_filters_date) {
    auto config = config::load_config("config/config.yaml");
    config.date.utc_date = time::parse_date("2024-01-07");
    net::HttpClient http(config.source);
    data::CatalogService catalog(config, http);
    data::CatalogDiscovery discovery;
    discovery.broadcast_catalog_url = "file:tests/fixtures/catalog_broadcast.json";
    discovery.download_url_template = "http://example.test/download?year={year}&id={id}";
    const auto candidates = catalog.find_candidates(data::ProductKind::Broadcast, discovery);
    REQUIRE(candidates.size() == 1);
    REQUIRE(candidates.front().filename == "BRD400DLR_S_20240070000_01D_MN.rnx.gz");
    REQUIRE(candidates.front().download_url.find("id=10") != std::string::npos);
}

TEST_CASE(catalog_ranks_precise_products_and_drops_placeholder) {
    auto config = config::load_config("config/config.yaml");
    config.date.utc_date = time::parse_date("2024-01-07");
    net::HttpClient http(config.source);
    data::CatalogService catalog(config, http);
    data::CatalogDiscovery discovery;
    discovery.precise_catalog_url = "file:tests/fixtures/catalog_precise.json";
    discovery.download_url_template = "http://example.test/download?year={year}&id={id}";
    const auto orbit = catalog.find_candidates(data::ProductKind::PreciseOrbit, discovery);
    REQUIRE(orbit.size() == 3);
    REQUIRE(orbit.front().filename == "WUM0MGXFIN_20240070000_01D_05M_ORB.SP3.gz");
    const auto clock = catalog.find_candidates(data::ProductKind::PreciseClock, discovery);
    REQUIRE(clock.size() == 1);
    REQUIRE(clock.front().filename == "WUM0MGXFIN_20240070000_01D_30S_CLK.CLK.gz");
}




TEST_CASE(catalog_selects_07d_products_covering_target_day) {
    auto config = config::load_config("config/config.yaml");
    config.date.utc_date = time::parse_date("2024-01-09");
    net::HttpClient http(config.source);
    data::CatalogService catalog(config, http);
    data::CatalogDiscovery discovery;
    discovery.precise_catalog_url = "file:tests/fixtures/catalog_precise_07d.json";
    discovery.download_url_template = "http://example.test/download?year={year}&id={id}";
    const auto orbit = catalog.find_candidates(data::ProductKind::PreciseOrbit, discovery);
    REQUIRE(orbit.size() == 1);
    REQUIRE(orbit.front().filename.find("_07D_") != std::string::npos);
    const auto clock = catalog.find_candidates(data::ProductKind::PreciseClock, discovery);
    REQUIRE(clock.size() == 1);
    REQUIRE(clock.front().filename.find("_07D_") != std::string::npos);
}


