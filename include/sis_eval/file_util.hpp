#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::io {

[[nodiscard]] std::string path_to_utf8(const std::filesystem::path& path);
[[nodiscard]] std::vector<std::uint8_t> read_binary(const std::filesystem::path& path);
[[nodiscard]] std::string read_text(const std::filesystem::path& path, std::size_t max_bytes = 0);
void write_binary(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes);
void write_text(const std::filesystem::path& path, const std::string& text);
void append_text(const std::filesystem::path& path, const std::string& text);
void ensure_directory(const std::filesystem::path& path);
[[nodiscard]] std::uint64_t file_size(const std::filesystem::path& path);
[[nodiscard]] bool is_gzip(const std::filesystem::path& path);
[[nodiscard]] std::vector<std::uint8_t> decompress_gzip(const std::filesystem::path& path,
                                                        std::size_t max_output_bytes = 64U * 1024U * 1024U);
[[nodiscard]] std::vector<std::uint8_t> read_maybe_gzip(const std::filesystem::path& path,
                                                        std::size_t max_output_bytes = 64U * 1024U * 1024U);
struct MaterializeResult {
    std::uint64_t bytes = 0;
    std::string sha256;
};

[[nodiscard]] std::uint64_t decompress_gzip_to_file(const std::filesystem::path& source,
                                                    const std::filesystem::path& destination,
                                                    std::size_t max_output_bytes = 512U * 1024U * 1024U);
[[nodiscard]] MaterializeResult materialize_text_file(const std::filesystem::path& source,
                                                      const std::filesystem::path& destination,
                                                      std::size_t max_output_bytes = 512U * 1024U * 1024U);
[[nodiscard]] std::string sha256_hex(const std::filesystem::path& path);
[[nodiscard]] std::string sha256_hex(const std::vector<std::uint8_t>& bytes);
[[nodiscard]] std::string sanitize_filename(const std::string& filename);
void replace_file(const std::filesystem::path& source, const std::filesystem::path& destination);
[[nodiscard]] std::string relative_path_text(const std::filesystem::path& path,
                                             const std::filesystem::path& root = std::filesystem::current_path());

}  // namespace sis_eval::io

