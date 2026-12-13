#include "sis_eval/anomaly.hpp"
#include "test_framework.hpp"

#include <cmath>

using namespace sis_eval;

TEST_CASE(anomaly_decodes_sisai_accuracy_and_orbit_sisai) {
    const double expected[] = {0.01, 0.02, 0.03, 0.04, 0.06, 0.08, 0.11, 0.15,
                               0.21, 0.30, 0.43, 0.60, 0.85, 1.20, 1.70, 2.40,
                               3.40, 4.85, 6.85, 9.65, 13.65, 24.00, 48.00, 96.00,
                               192.00, 384.00, 768.00, 1536.00, 3072.00, 6144.00};
    for (int index = -15; index <= 14; ++index) {
        REQUIRE(std::abs(anomaly::sisa_index_upper_bound_m(index) - expected[index + 15]) < 1e-12);
    }
    REQUIRE_THROWS(anomaly::sisa_index_upper_bound_m(-16.0));
    REQUIRE_THROWS(anomaly::sisa_index_upper_bound_m(15.0));

    REQUIRE(std::abs(anomaly::orbit_plane_error_m(3.0, 4.0) - 5.0) < 1e-12);
    REQUIRE(std::abs(anomaly::sisa_oc1_m(0.0, 14) - std::pow(2.0, -14.0)) < 1e-18);
    REQUIRE(std::abs(anomaly::sisa_oc1_m(0.0, 10) - std::pow(2.0, -10.0)) < 1e-18);
    REQUIRE(std::abs(anomaly::sisa_oc2_m(0.0) - std::pow(2.0, -28.0)) < 1e-18);
    REQUIRE(std::abs(anomaly::sisa_oc_m(1.2, 0.001, 0.0001, 100.0) - 1.3) < 1e-12);
    const double expected_combined =
        std::hypot(2.4 * std::sin(13.2 * 3.14159265358979323846 / 180.0), 1.3);
    REQUIRE(std::abs(anomaly::combined_sisa_m(2.4, 1.3, 3) - expected_combined) < 1e-12);
}

TEST_CASE(anomaly_computes_sisaoc_envelope_and_dt) {
    REQUIRE(std::abs(anomaly::dt_since_top_s(940, 604700.0, 941 * 604800 + 100) - 200.0) < 1e-9);
    REQUIRE(std::abs(anomaly::dt_since_top_s(940, 86400.0, 940 * 604800 + 90000) - 3600.0) < 1e-9);
    REQUIRE(anomaly::dt_since_top_s(940, 86400.0, 940 * 604800 + 80000) == 0.0);

    const auto ocb_only = anomaly::sisa_oc_envelope(-4.0, -1.0, -1.0, 0.0, 10);
    REQUIRE(ocb_only.available);
    REQUIRE(!ocb_only.oc1_available);
    REQUIRE(!ocb_only.oc2_available);
    REQUIRE(std::abs(ocb_only.sisa_ocb_m - 0.60) < 1e-12);
    REQUIRE(std::abs(ocb_only.sisa_oc_m - 0.60) < 1e-12);

    const auto drift_n10 = anomaly::sisa_oc_envelope(-4.0, 0.0, -1.0, 3600.0, 10);
    REQUIRE(drift_n10.available);
    REQUIRE(drift_n10.oc1_available);
    REQUIRE(std::abs(drift_n10.sisa_oc1_m - std::pow(2.0, -10.0)) < 1e-18);
    REQUIRE(std::abs(drift_n10.sisa_oc_m - (0.60 + std::pow(2.0, -10.0) * 3600.0)) < 1e-9);

    const auto drift_n14 = anomaly::sisa_oc_envelope(-4.0, 0.0, -1.0, 3600.0, 14);
    REQUIRE(std::abs(drift_n14.sisa_oc_m - (0.60 + std::pow(2.0, -14.0) * 3600.0)) < 1e-9);

    const auto quadratic = anomaly::sisa_oc_envelope(-4.0, 0.0, 1.0, 93600.0 + 3600.0, 10);
    const double expected = 0.60 + std::pow(2.0, -10.0) * (93600.0 + 3600.0) +
                            0.5 * std::pow(2.0, -29.0) * 3600.0 * 3600.0;
    REQUIRE(std::abs(quadratic.sisa_oc_m - expected) < 1e-9);

    const auto unavailable = anomaly::sisa_oc_envelope(-16.0, 0.0, 0.0, 0.0, 10);
    REQUIRE(!unavailable.available);
    REQUIRE_THROWS(anomaly::sisa_oc_envelope(-4.0, 8.0, 0.0, 0.0, 10));
}

TEST_CASE(anomaly_groups_consecutive_threshold_exceedances) {
    std::vector<anomaly::OrbitSisaiSample> samples(5);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i].bdt_seconds = static_cast<std::int64_t>(i * 300);
        samples[i].threshold_m = 3.315;
        samples[i].exceeds_threshold = i == 0 || i == 1 || i == 4;
        samples[i].orbit_plane_error_m =
            (i == 0 || i == 1 || i == 4) ? 4.0 + static_cast<double>(i) : 1.0;
    }
    const auto windows = anomaly::detect_fault_windows(samples);
    REQUIRE(windows.size() == 2);
    REQUIRE(windows.front().fault_epoch_count == 2);
    REQUIRE(windows.front().start_bdt_seconds == 0);
    REQUIRE(windows.front().end_bdt_seconds == 300);
    REQUIRE(windows.front().peak_bdt_seconds == 300);
    REQUIRE(windows.back().fault_epoch_count == 1);
    REQUIRE(windows.back().start_bdt_seconds == 1200);
}
