#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/logger.hpp"
#include "sis_eval/module1.hpp"
#include "test_framework.hpp"

#include <filesystem>

using namespace sis_eval;

TEST_CASE(module1_local_end_to_end_and_cache_reuse) {
    std::filesystem::remove_all("build/test_runtime");
    const auto config = config::load_config("tests/fixtures/config_module1_local.yaml");
    logging::Logger logger(logging::Level::Error);

    const auto first = app::run_module1(config, "tests/fixtures/config_module1_local.yaml", logger);
    REQUIRE(first.success);
    REQUIRE(first.products.size() == 3);
    for (const auto& product : first.products) {
        REQUIRE(product.valid);
        REQUIRE(!product.cache_hit);
        REQUIRE(std::filesystem::exists(product.local_path));
        REQUIRE(io::is_gzip(product.local_path));
        REQUIRE(product.bytes > 0);
        REQUIRE(product.sha256.size() == 64);
        REQUIRE(!product.extracted_path.empty());
        REQUIRE(std::filesystem::exists(product.extracted_path));
        REQUIRE(!product.extraction_cache_hit);
        REQUIRE(product.extracted_bytes > 0);
        REQUIRE(product.extracted_sha256.size() == 64);
        REQUIRE(product.extraction_status == "extracted");
        const std::string extracted_text = io::read_text(product.extracted_path);
        REQUIRE(extracted_text.find("TEST FIXTURE") != std::string::npos);
    }
    REQUIRE(std::filesystem::exists(first.manifest_path));
    REQUIRE(std::filesystem::exists(first.run_dir / "config.yaml"));
    REQUIRE(std::filesystem::exists(first.run_dir / "run.json"));
    const std::string manifest = io::read_text(first.manifest_path);
    REQUIRE(manifest.find("\"actual_download_url\"") != std::string::npos);
    REQUIRE(manifest.find("\"sha256\"") != std::string::npos);
    REQUIRE(manifest.find("\"extracted_sha256\"") != std::string::npos);
    REQUIRE(manifest.find("\"extraction_status\"") != std::string::npos);

    const auto second = app::run_module1(config, "tests/fixtures/config_module1_local.yaml", logger);
    REQUIRE(second.success);
    REQUIRE(second.run_id != first.run_id);
    REQUIRE(second.products.size() == 3);
    for (const auto& product : second.products) {
        REQUIRE(product.valid);
        REQUIRE(product.cache_hit);
        REQUIRE(product.extraction_cache_hit);
        REQUIRE(product.extraction_status == "cache_hit");
    }
}


TEST_CASE(gzip_truncation_and_output_limit_are_rejected) {
    const std::filesystem::path output = "build/test_output/gzip";
    io::ensure_directory(output);
    auto bytes = io::read_binary("tests/fixtures/local_source/BRD400DLR_S_20240070000_01D_MN.rnx.gz");
    REQUIRE(bytes.size() > 16);
    bytes.resize(bytes.size() - 6);
    const auto truncated = output / "truncated.gz";
    io::write_binary(truncated, bytes);
    REQUIRE_THROWS(io::decompress_gzip_to_file(truncated, output / "truncated.txt"));

    const auto valid = output / "valid.txt";
    REQUIRE_THROWS(io::decompress_gzip_to_file(
        "tests/fixtures/local_source/BRD400DLR_S_20240070000_01D_MN.rnx.gz", valid, 8));
}

