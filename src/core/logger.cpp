#include "sis_eval/logger.hpp"

#include "sis_eval/file_util.hpp"
#include "sis_eval/time.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace sis_eval::logging {

Level parse_level(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower == "trace") return Level::Trace;
    if (lower == "debug") return Level::Debug;
    if (lower == "info") return Level::Info;
    if (lower == "warn") return Level::Warn;
    if (lower == "error") return Level::Error;
    throw std::runtime_error("invalid log level '" + std::string(text) + "'");
}

std::string_view level_name(Level level) {
    switch (level) {
        case Level::Trace: return "TRACE";
        case Level::Debug: return "DEBUG";
        case Level::Info: return "INFO";
        case Level::Warn: return "WARN";
        case Level::Error: return "ERROR";
    }
    return "UNKNOWN";
}

Logger::Logger(Level level) : level_(level) {}

void Logger::set_file(const std::filesystem::path& path) {
    std::lock_guard lock(mutex_);
    io::ensure_directory(path.parent_path());
    file_path_ = path;
}

void Logger::trace(std::string_view message) { log(Level::Trace, message); }
void Logger::debug(std::string_view message) { log(Level::Debug, message); }
void Logger::info(std::string_view message) { log(Level::Info, message); }
void Logger::warn(std::string_view message) { log(Level::Warn, message); }
void Logger::error(std::string_view message) { log(Level::Error, message); }

void Logger::log(Level level, std::string_view message) {
    if (static_cast<int>(level) < static_cast<int>(level_)) {
        return;
    }
    const std::string line = "[" + time::now_utc_iso8601() + "] [" + std::string(level_name(level)) + "] " + std::string(message);
    std::lock_guard lock(mutex_);
    std::ostream& stream = level >= Level::Warn ? std::cerr : std::cout;
    stream << line << '\n';
    stream.flush();
    if (!file_path_.empty()) {
        std::ofstream file(file_path_, std::ios::binary | std::ios::app);
        if (file) {
            file << line << '\n';
        }
    }
}

}  // namespace sis_eval::logging
