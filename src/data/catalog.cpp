#include "sis_eval/catalog.hpp"

#include "sis_eval/json.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace sis_eval::data {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool ends_with(std::string_view value, std::string_view suffix) {
    return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

bool contains_case_insensitive(std::string_view haystack, std::string_view needle) {
    return lower(std::string(haystack)).find(lower(std::string(needle))) != std::string::npos;
}

std::string basename_from_url(const std::string& url) {
    std::string value = url;
    const auto query = value.find_first_of("?#");
    if (query != std::string::npos) {
        value.erase(query);
    }
    const auto slash = value.find_last_of("/\\");
    return slash == std::string::npos ? value : value.substr(slash + 1);
}

std::string replace_all(std::string value, std::string_view from, std::string_view to) {
    std::size_t position = 0;
    while ((position = value.find(from, position)) != std::string::npos) {
        value.replace(position, from.size(), to);
        position += to.size();
    }
    return value;
}

std::string build_download_url(const CatalogDiscovery& discovery, std::int64_t id, int year) {
    if (discovery.download_url_template.empty()) {
        throw std::runtime_error("download URL template was not discovered and is empty");
    }
    return replace_all(replace_all(discovery.download_url_template, "{id}", std::to_string(id)), "{year}",
                       std::to_string(year));
}

const std::vector<std::string>& extensions_for(const config::Config& config, ProductKind kind) {
    switch (kind) {
        case ProductKind::Broadcast: return config.download.broadcast.extensions;
        case ProductKind::PreciseOrbit: return config.download.precise.orbit_extensions;
        case ProductKind::PreciseClock: return config.download.precise.clock_extensions;
    }
    throw std::runtime_error("unknown product kind");
}

const std::vector<std::string>& priority_for(const config::Config& config, ProductKind kind) {
    switch (kind) {
        case ProductKind::Broadcast: return config.download.broadcast.candidate_priority;
        case ProductKind::PreciseOrbit: return config.download.precise.orbit_candidate_priority;
        case ProductKind::PreciseClock: return config.download.precise.clock_candidate_priority;
    }
    throw std::runtime_error("unknown product kind");
}

bool has_extension(const std::string& filename, const std::vector<std::string>& extensions) {
    const std::string lower_name = lower(filename);
    return std::any_of(extensions.begin(), extensions.end(), [&](const std::string& extension) {
        return ends_with(lower_name, lower(extension));
    });
}

bool has_product_keyword(const config::Config& config, ProductKind kind, const std::string& filename) {
    if (kind == ProductKind::Broadcast) {
        return std::any_of(config.download.broadcast.product_keywords.begin(),
                           config.download.broadcast.product_keywords.end(),
                           [&](const std::string& keyword) { return contains_case_insensitive(filename, keyword); });
    }
    const bool orbit = kind == ProductKind::PreciseOrbit;
    if (orbit) {
        return contains_case_insensitive(filename, ".sp3") || contains_case_insensitive(filename, "ORB");
    }
    return contains_case_insensitive(filename, ".clk");
}

struct FilenameDate {
    int year = 0;
    int doy = 0;
    int duration_days = 1;
};

std::optional<FilenameDate> parse_filename_date(const std::string& filename) {
    static const std::regex long_date(R"((20[0-9]{2})([0-9]{3}))");
    static const std::regex legacy_date(R"([a-z]{4}([0-9]{3})[0-9]\.([0-9]{2})[a-z])", std::regex::icase);
    static const std::regex duration(R"(_([0-9]{2})D_)", std::regex::icase);
    FilenameDate result;
    std::smatch match;
    if (std::regex_search(filename, match, long_date)) {
        result.year = std::stoi(match[1].str());
        result.doy = std::stoi(match[2].str());
    } else if (std::regex_search(filename, match, legacy_date)) {
        result.doy = std::stoi(match[1].str());
        result.year = 2000 + std::stoi(match[2].str());
    } else {
        return std::nullopt;
    }
    if (std::regex_search(filename, match, duration)) {
        result.duration_days = std::max(1, std::stoi(match[1].str()));
    }
    return result;
}

bool date_matches(const FilenameDate& candidate, const time::CivilDate& target) {
    try {
        const time::CivilDate start = time::date_from_year_doy(candidate.year, candidate.doy);
        const time::CivilDate target_day = target;
        const std::int64_t start_unix = time::unix_seconds_utc(time::CivilDateTime{start, 0, 0, 0.0});
        const std::int64_t target_unix = time::unix_seconds_utc(time::CivilDateTime{target_day, 0, 0, 0.0});
        const std::int64_t delta_days = (target_unix - start_unix) / 86400;
        return delta_days == 0 || (delta_days > 0 && delta_days < candidate.duration_days);
    } catch (const std::exception&) {
        return false;
    }
}

int score_candidate(const config::Config& config, ProductKind kind, const std::string& filename,
                    const FilenameDate& date_info, const time::CivilDate& target, std::string& reason) {
    int score = 100;
    const auto& priorities = priority_for(config, kind);
    for (std::size_t i = 0; i < priorities.size(); ++i) {
        if (contains_case_insensitive(filename, priorities[i])) {
            score += 1000 - static_cast<int>(i) * 100;
            reason += "priority=" + priorities[i] + ";";
            break;
        }
    }
    const time::CivilDate start = time::date_from_year_doy(date_info.year, date_info.doy);
    const std::int64_t start_unix = time::unix_seconds_utc(time::CivilDateTime{start, 0, 0, 0.0});
    const std::int64_t target_unix = time::unix_seconds_utc(time::CivilDateTime{target, 0, 0, 0.0});
    const std::int64_t delta_days = (target_unix - start_unix) / 86400;
    if (delta_days == 0) {
        score += 500;
        reason += "exact_date;";
    } else {
        score += 300;
        reason += "multi_day_coverage;";
    }
    if (date_info.duration_days == 1) {
        score += 80;
        reason += "daily_product;";
    }
    if (contains_case_insensitive(filename, "FIN")) {
        score += 120;
        reason += "final_product;";
    } else if (contains_case_insensitive(filename, "RAP")) {
        score += 80;
        reason += "rapid_product;";
    } else if (contains_case_insensitive(filename, "ULT")) {
        score += 20;
        reason += "ultra_rapid_product;";
    } else if (contains_case_insensitive(filename, "NRT")) {
        score += 40;
        reason += "near_real_time_product;";
    }
    return score;
}

void append_candidate(std::vector<ProductCandidate>& output, const config::Config& config, ProductKind kind,
                      const std::string& filename, const std::string& catalog_url, const std::string& download_url,
                      const std::string& row_path, std::int64_t id, int year, std::uint64_t reported_size,
                      const time::CivilDate& target) {
    if (!has_extension(filename, extensions_for(config, kind)) || !has_product_keyword(config, kind, filename)) {
        return;
    }
    if (kind != ProductKind::Broadcast && reported_size > 0 &&
        reported_size < config.download.precise.min_candidate_size_bytes) {
        return;
    }
    const auto date_info = parse_filename_date(filename);
    if (!date_info || !date_matches(*date_info, target)) {
        return;
    }
    ProductCandidate candidate;
    candidate.kind = kind;
    candidate.filename = filename;
    candidate.catalog_url = catalog_url;
    candidate.download_url = download_url;
    candidate.row_path = row_path;
    candidate.id = id;
    candidate.year = year;
    candidate.reported_size = reported_size;
    candidate.score = score_candidate(config, kind, filename, *date_info, target, candidate.match_reason);
    output.push_back(std::move(candidate));
}

void sort_and_deduplicate(std::vector<ProductCandidate>& candidates) {
    std::sort(candidates.begin(), candidates.end(), [](const ProductCandidate& left, const ProductCandidate& right) {
        if (left.score != right.score) {
            return left.score > right.score;
        }
        return left.filename < right.filename;
    });
    std::set<std::string> seen;
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](const ProductCandidate& candidate) {
        const std::string key = candidate.filename + "\n" + candidate.download_url;
        return !seen.insert(key).second;
    }), candidates.end());
}

std::string strip_tags(std::string value) {
    static const std::regex tag(R"(<[^>]+>)");
    value = std::regex_replace(value, tag, "");
    const std::pair<std::string, std::string> entities[] = {
        {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}};
    for (const auto& [from, to] : entities) {
        value = replace_all(std::move(value), from, to);
    }
    std::string trimmed = value;
    const auto begin = trimmed.find_first_not_of(" \t\r\n");
    const auto end = trimmed.find_last_not_of(" \t\r\n");
    return begin == std::string::npos ? std::string{} : trimmed.substr(begin, end - begin + 1);
}

}  // namespace

std::string product_kind_name(ProductKind kind) {
    switch (kind) {
        case ProductKind::Broadcast: return "broadcast";
        case ProductKind::PreciseOrbit: return "precise_orbit";
        case ProductKind::PreciseClock: return "precise_clock";
    }
    return "unknown";
}

CatalogService::CatalogService(const config::Config& config, const net::HttpClient& http) : config_(config), http_(http) {}

CatalogDiscovery CatalogService::discover() const {
    CatalogDiscovery discovery;
    discovery.download_url_template = config_.download.download_url_template;
    if (!discovery.download_url_template.empty()) {
        discovery.download_url_template = net::HttpClient::resolve_url(config_.source.base_url, discovery.download_url_template);
    }

    if (!config_.download.broadcast.index_url.empty()) {
        discovery.broadcast_catalog_url = net::HttpClient::resolve_url(config_.source.base_url, config_.download.broadcast.index_url);
    }
    if (!config_.download.precise.index_url.empty()) {
        discovery.precise_catalog_url = net::HttpClient::resolve_url(config_.source.base_url, config_.download.precise.index_url);
    }

    const bool need_broadcast = config_.download.broadcast.direct_url.empty() && discovery.broadcast_catalog_url.empty();
    const bool need_precise = config_.download.precise.orbit_direct_url.empty() && discovery.precise_catalog_url.empty();
    if (!need_broadcast && !need_precise) {
        return discovery;
    }

    std::string page_url = config_.source.base_url;
    std::string html;
    bool fetched = false;
    for (int hop = 0; hop < 3; ++hop) {
        const auto response = http_.get(page_url);
        if (!response.ok) {
            throw std::runtime_error("catalog discovery failed for " + page_url + ": " + response.error);
        }
        html.assign(response.body.begin(), response.body.end());
        fetched = true;
        if (html.find("/igs/gbxlList") != std::string::npos || html.find("/igs/jmxlList") != std::string::npos ||
            html.find("/igs/download") != std::string::npos) {
            discovery.evidence.push_back("read catalog endpoints from " + page_url);
            break;
        }
        static const std::regex script_redirect(R"((?:window\.)?location(?:\.href)?\s*=\s*['"]([^'"]+)['"])");
        std::smatch match;
        if (!std::regex_search(html, match, script_redirect)) {
            break;
        }
        page_url = net::HttpClient::resolve_url(page_url, match[1].str());
    }
    if (!fetched) {
        throw std::runtime_error("catalog discovery did not fetch a data-center page");
    }

    static const std::regex broadcast_endpoint(R"(/index\.php/igs/gbxlList)");
    static const std::regex precise_endpoint(R"(/index\.php/igs/jmxlList)");
    static const std::regex download_endpoint(R"(/index\.php/igs/download)");
    std::smatch match;
    if (need_broadcast) {
        if (!std::regex_search(html, match, broadcast_endpoint)) {
            throw std::runtime_error("could not discover broadcast catalog endpoint from " + page_url);
        }
        discovery.broadcast_catalog_url = net::HttpClient::resolve_url(page_url, match.str());
    }
    if (need_precise) {
        if (!std::regex_search(html, match, precise_endpoint)) {
            throw std::runtime_error("could not discover precise catalog endpoint from " + page_url);
        }
        discovery.precise_catalog_url = net::HttpClient::resolve_url(page_url, match.str());
    }
    if (discovery.download_url_template.empty() && std::regex_search(html, match, download_endpoint)) {
        const std::string endpoint = net::HttpClient::resolve_url(page_url, match.str());
        discovery.download_url_template = endpoint + "?year={year}&id={id}";
        discovery.evidence.push_back("download template inferred from " + endpoint);
    }
    return discovery;
}

std::vector<ProductCandidate> CatalogService::fetch_direct_candidates(ProductKind kind) const {
    std::string url;
    if (kind == ProductKind::Broadcast) {
        url = config_.download.broadcast.direct_url;
    } else if (kind == ProductKind::PreciseOrbit) {
        url = config_.download.precise.orbit_direct_url;
    } else {
        url = config_.download.precise.clock_direct_url;
    }
    if (url.empty()) {
        return {};
    }
    url = net::HttpClient::resolve_url(config_.source.base_url, url);
    ProductCandidate candidate;
    candidate.kind = kind;
    candidate.filename = basename_from_url(url);
    candidate.download_url = url;
    candidate.score = 10000;
    candidate.match_reason = "configured_direct_url;";
    return {candidate};
}

std::vector<ProductCandidate> CatalogService::fetch_json_candidates(ProductKind kind, const std::string& catalog_url,
                                                                    const CatalogDiscovery& discovery,
                                                                    const time::CivilDate& date) const {
    if (catalog_url.empty()) {
        throw std::runtime_error("catalog URL is empty for " + product_kind_name(kind));
    }

    struct QueryRange {
        time::CivilDate start;
        time::CivilDate end;
        std::string reason;
    };
    std::vector<QueryRange> ranges;
    if (kind == ProductKind::Broadcast) {
        ranges.push_back(QueryRange{date, date, "target_day"});
    } else {
        const time::WeekRange week = time::week_containing(date);
        ranges.push_back(QueryRange{week.start, week.end, "containing_week"});
        ranges.push_back(QueryRange{date, date, "target_day_fallback"});
    }

    std::vector<ProductCandidate> candidates;
    const std::string type = kind == ProductKind::Broadcast ? "gbxl" : "jmxl";
    for (const QueryRange& range : ranges) {
        bool html_fallback_used = false;
        int offset = 0;
        constexpr int kPageLimit = 1000;
        for (int page = 0; page < 50; ++page) {
            const std::string start_text = time::format_date(range.start);
            const std::string end_text = time::format_date(range.end);
            std::ostringstream payload;
            payload << "{\"data\":{\"type\":\"" << type << "\",\"filename\":\"\",\"start_time\":\"" << start_text
                    << "\",\"end_time\":\"" << end_text << "\"},\"start\":" << offset << ",\"limit\":" << kPageLimit
                    << "}";
            const auto response = http_.post_json(catalog_url, payload.str());
            if (!response.ok) {
                throw std::runtime_error("catalog request failed for " + catalog_url + ": " + response.error);
            }
            const std::string body(response.body.begin(), response.body.end());
            try {
                const json::Value root = json::parse(body);
                const std::int64_t result_code =
                    root.require("result_code", "catalog").as_int64("catalog.result_code");
                if (result_code != 0) {
                    const std::string message = root.find("result_message") != nullptr
                                                    ? root.find("result_message")->as_string("catalog.result_message")
                                                    : "unknown server error";
                    throw std::runtime_error("catalog returned error: " + message);
                }
                const auto& rows = root.require("rows", "catalog").as_array("catalog.rows");
                for (const auto& row : rows) {
                    const std::string filename =
                        row.require("filename", "catalog row").as_string("catalog row.filename");
                    const std::int64_t id =
                        row.find("id") != nullptr ? row.find("id")->as_int64("catalog row.id") : 0;
                    const int year = row.find("year") != nullptr
                                         ? static_cast<int>(row.find("year")->as_int64("catalog row.year"))
                                         : 0;
                    const std::uint64_t size = row.find("size") != nullptr
                                                   ? static_cast<std::uint64_t>(
                                                         row.find("size")->as_int64("catalog row.size"))
                                                   : 0;
                    const std::string path = row.find("path") != nullptr
                                                 ? row.find("path")->as_string("catalog row.path")
                                                 : "";
                    const std::string download_url =
                        id != 0 && year != 0 ? build_download_url(discovery, id, year) : "";
                    append_candidate(candidates, config_, kind, filename, catalog_url, download_url, path, id, year,
                                     size, date);
                }
                const std::int64_t total = root.find("total") != nullptr
                                               ? root.find("total")->as_int64("catalog.total")
                                               : static_cast<std::int64_t>(offset + rows.size());
                if (rows.empty() || static_cast<std::int64_t>(offset + rows.size()) >= total) {
                    break;
                }
                offset += static_cast<int>(rows.size());
            } catch (const json::ParseError&) {
                if (offset != 0) {
                    throw std::runtime_error("catalog pagination returned non-JSON content");
                }
                auto html_candidates = fetch_html_candidates(kind, catalog_url, body, discovery, date);
                candidates.insert(candidates.end(), html_candidates.begin(), html_candidates.end());
                html_fallback_used = true;
                break;
            }
        }
        (void)html_fallback_used;
        if (!candidates.empty() || range.reason == "target_day_fallback") {
            break;
        }
    }
    sort_and_deduplicate(candidates);
    return candidates;
}
std::vector<ProductCandidate> CatalogService::fetch_html_candidates(ProductKind kind, const std::string& catalog_url,
                                                                    const std::string& html,
                                                                    const CatalogDiscovery& discovery,
                                                                    const time::CivilDate& date) const {
    std::vector<ProductCandidate> candidates;
    static const std::regex anchor(R"(<a\b[^>]*href\s*=\s*["']([^"']+)["'][^>]*>(.*?)</a>)",
                                   std::regex::icase);
    for (std::sregex_iterator it(html.begin(), html.end(), anchor), end; it != end; ++it) {
        const std::string href = (*it)[1].str();
        std::string filename = strip_tags((*it)[2].str());
        if (filename.empty()) {
            filename = basename_from_url(href);
        }
        if (!has_extension(filename, extensions_for(config_, kind))) {
            continue;
        }
        std::string download_url = net::HttpClient::resolve_url(catalog_url, href);
        std::string row_path;
        if (download_url.find("/igs/download") != std::string::npos && !discovery.download_url_template.empty()) {
            static const std::regex id_pattern(R"([?&]id=([0-9]+))");
            static const std::regex year_pattern(R"([?&]year=([0-9]{4}))");
            std::smatch match;
            std::int64_t id = 0;
            int year = 0;
            if (std::regex_search(download_url, match, id_pattern)) id = std::stoll(match[1].str());
            if (std::regex_search(download_url, match, year_pattern)) year = std::stoi(match[1].str());
            if (id != 0 && year != 0) {
                download_url = build_download_url(discovery, id, year);
            }
        }
        append_candidate(candidates, config_, kind, filename, catalog_url, download_url, row_path, 0, 0, 0, date);
    }
    sort_and_deduplicate(candidates);
    return candidates;
}

std::vector<ProductCandidate> CatalogService::find_candidates(ProductKind kind,
                                                              const CatalogDiscovery& discovery) const {
    auto direct = fetch_direct_candidates(kind);
    if (!direct.empty()) {
        return direct;
    }
    const std::string catalog_url = kind == ProductKind::Broadcast ? discovery.broadcast_catalog_url
                                                                    : discovery.precise_catalog_url;
    const time::CivilDate date = config_.date.utc_date;
    return fetch_json_candidates(kind, catalog_url, discovery, date);
}

CatalogResponse CatalogService::fetch_all(const time::CivilDate& date) const {
    CatalogResponse result;
    result.discovery = discover();
    result.broadcast = find_candidates(ProductKind::Broadcast, result.discovery);
    result.precise_orbit = find_candidates(ProductKind::PreciseOrbit, result.discovery);
    result.precise_clock = find_candidates(ProductKind::PreciseClock, result.discovery);
    (void)date;
    return result;
}

}  // namespace sis_eval::data


