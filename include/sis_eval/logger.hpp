#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

namespace sis_eval::logging {

enum class Level { Trace = 0, Debug = 1, Info = 2, Warn = 3, Error = 4 };

[[nodiscard]] Level parse_level(std::string_view text);
[[nodiscard]] std::string_view level_name(Level level);

class Logger {
public:
    explicit Logger(Level level = Level::Info);

    void set_level(Level level) noexcept { level_ = level; }
    void set_file(const std::filesystem::path& path);
    [[nodiscard]] Level level() const noexcept { return level_; }

    void trace(std::string_view message);
    void debug(std::string_view message);
    void info(std::string_view message);
    void warn(std::string_view message);
    void error(std::string_view message);

private:
    void log(Level level, std::string_view message);

    Level level_ = Level::Info;
    std::mutex mutex_;
    std::filesystem::path file_path_;
};

}  // namespace sis_eval::logging
