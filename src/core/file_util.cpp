#include "sis_eval/file_util.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <system_error>

#include <zlib.h>

namespace sis_eval::io {
namespace {

std::string digest_to_hex(const std::array<unsigned char, 32>& digest) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const unsigned char byte : digest) {
        out << std::setw(2) << static_cast<unsigned>(byte);
    }
    return out.str();
}

class Sha256 {
public:
    void update(const std::uint8_t* data, std::size_t size) {
        total_bytes_ += size;
        while (size > 0) {
            const std::size_t copy_size = std::min(size, buffer_.size() - buffer_size_);
            std::copy(data, data + copy_size, buffer_.begin() + static_cast<std::ptrdiff_t>(buffer_size_));
            buffer_size_ += copy_size;
            data += copy_size;
            size -= copy_size;
            if (buffer_size_ == buffer_.size()) {
                transform(buffer_.data());
                buffer_size_ = 0;
            }
        }
    }

    std::array<unsigned char, 32> finish() {
        const std::uint64_t bit_length = total_bytes_ * 8U;
        buffer_[buffer_size_++] = 0x80U;
        if (buffer_size_ > 56) {
            while (buffer_size_ < 64) buffer_[buffer_size_++] = 0;
            transform(buffer_.data());
            buffer_size_ = 0;
        }
        while (buffer_size_ < 56) buffer_[buffer_size_++] = 0;
        for (int i = 7; i >= 0; --i) {
            buffer_[buffer_size_++] = static_cast<std::uint8_t>((bit_length >> (i * 8)) & 0xFFU);
        }
        transform(buffer_.data());
        std::array<unsigned char, 32> digest{};
        for (std::size_t i = 0; i < state_.size(); ++i) {
            digest[i * 4] = static_cast<unsigned char>((state_[i] >> 24U) & 0xFFU);
            digest[i * 4 + 1] = static_cast<unsigned char>((state_[i] >> 16U) & 0xFFU);
            digest[i * 4 + 2] = static_cast<unsigned char>((state_[i] >> 8U) & 0xFFU);
            digest[i * 4 + 3] = static_cast<unsigned char>(state_[i] & 0xFFU);
        }
        return digest;
    }

private:
    static constexpr std::uint32_t rotate_right(std::uint32_t value, std::uint32_t bits) {
        return (value >> bits) | (value << (32U - bits));
    }

    void transform(const std::uint8_t* block) {
        static constexpr std::array<std::uint32_t, 64> k = {
            0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
            0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
            0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
            0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
            0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
            0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
            0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
            0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
            0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
            0xc67178f2U};
        std::array<std::uint32_t, 64> words{};
        for (std::size_t i = 0; i < 16; ++i) {
            words[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24U) |
                       (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16U) |
                       (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8U) |
                       static_cast<std::uint32_t>(block[i * 4 + 3]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotate_right(words[i - 15], 7) ^ rotate_right(words[i - 15], 18) ^ (words[i - 15] >> 3U);
            const std::uint32_t s1 = rotate_right(words[i - 2], 17) ^ rotate_right(words[i - 2], 19) ^ (words[i - 2] >> 10U);
            words[i] = words[i - 16] + s0 + words[i - 7] + s1;
        }
        std::array<std::uint32_t, 8> state = state_;
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t s1 = rotate_right(state[4], 6) ^ rotate_right(state[4], 11) ^ rotate_right(state[4], 25);
            const std::uint32_t choose = (state[4] & state[5]) ^ (~state[4] & state[6]);
            const std::uint32_t temp1 = state[7] + s1 + choose + k[i] + words[i];
            const std::uint32_t s0 = rotate_right(state[0], 2) ^ rotate_right(state[0], 13) ^ rotate_right(state[0], 22);
            const std::uint32_t majority = (state[0] & state[1]) ^ (state[0] & state[2]) ^ (state[1] & state[2]);
            const std::uint32_t temp2 = s0 + majority;
            state[7] = state[6];
            state[6] = state[5];
            state[5] = state[4];
            state[4] = state[3] + temp1;
            state[3] = state[2];
            state[2] = state[1];
            state[1] = state[0];
            state[0] = temp1 + temp2;
        }
        for (std::size_t i = 0; i < state_.size(); ++i) {
            state_[i] += state[i];
        }
    }

    std::array<std::uint32_t, 8> state_{
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffer_size_ = 0;
    std::uint64_t total_bytes_ = 0;
};

}  // namespace

std::string path_to_utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::vector<std::uint8_t> read_binary(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error("cannot open file: " + path_to_utf8(path));
    const auto size = stream.tellg();
    if (size < 0) throw std::runtime_error("cannot determine file size: " + path_to_utf8(path));
    stream.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (!data.empty() && !stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
        throw std::runtime_error("cannot read file: " + path_to_utf8(path));
    }
    return data;
}

std::string read_text(const std::filesystem::path& path, std::size_t max_bytes) {
    auto bytes = read_binary(path);
    if (max_bytes != 0 && bytes.size() > max_bytes) bytes.resize(max_bytes);
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void write_binary(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    if (path.has_parent_path()) ensure_directory(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) throw std::runtime_error("cannot create file: " + path_to_utf8(path));
    if (!bytes.empty()) stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw std::runtime_error("cannot write file: " + path_to_utf8(path));
}

void write_text(const std::filesystem::path& path, const std::string& text) {
    write_binary(path, std::vector<std::uint8_t>(text.begin(), text.end()));
}

void append_text(const std::filesystem::path& path, const std::string& text) {
    if (path.has_parent_path()) ensure_directory(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::app);
    if (!stream) throw std::runtime_error("cannot append file: " + path_to_utf8(path));
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

void ensure_directory(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::create_directories(path, error);
    if (error) throw std::runtime_error("cannot create directory " + path_to_utf8(path) + ": " + error.message());
}

std::uint64_t file_size(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error) throw std::runtime_error("cannot get file size for " + path_to_utf8(path) + ": " + error.message());
    return size;
}

bool is_gzip(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    std::array<unsigned char, 2> magic{};
    stream.read(reinterpret_cast<char*>(magic.data()), static_cast<std::streamsize>(magic.size()));
    return stream.gcount() == 2 && magic[0] == 0x1F && magic[1] == 0x8B;
}

std::vector<std::uint8_t> decompress_gzip(const std::filesystem::path& path, std::size_t max_output_bytes) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open gzip file: " + path_to_utf8(path));
    z_stream inflater{};
    if (inflateInit2(&inflater, 15 + 32) != Z_OK) throw std::runtime_error("zlib inflateInit2 failed");
    std::vector<std::uint8_t> output;
    output.reserve(std::min<std::size_t>(max_output_bytes, 1024U * 1024U));
    std::array<unsigned char, 64U * 1024U> buffer{};
    int result = Z_OK;
    while (result != Z_STREAM_END) {
        stream.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        const auto count = stream.gcount();
        if (count <= 0 && stream.eof()) {
            inflateEnd(&inflater);
            throw std::runtime_error("gzip stream is truncated: " + path_to_utf8(path));
        }
        inflater.next_in = buffer.data();
        inflater.avail_in = static_cast<uInt>(count);
        while (inflater.avail_in > 0) {
            std::array<unsigned char, 64U * 1024U> chunk{};
            inflater.next_out = chunk.data();
            inflater.avail_out = static_cast<uInt>(chunk.size());
            result = inflate(&inflater, Z_NO_FLUSH);
            if (result != Z_OK && result != Z_STREAM_END) {
                inflateEnd(&inflater);
                throw std::runtime_error("gzip decompression failed: " + path_to_utf8(path));
            }
            const std::size_t produced = chunk.size() - inflater.avail_out;
            if (output.size() + produced > max_output_bytes) {
                inflateEnd(&inflater);
                throw std::runtime_error("gzip output exceeds validation limit: " + path_to_utf8(path));
            }
            output.insert(output.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(produced));
            if (result == Z_STREAM_END) break;
        }
    }
    inflateEnd(&inflater);
    return output;
}

std::vector<std::uint8_t> read_maybe_gzip(const std::filesystem::path& path, std::size_t max_output_bytes) {
    if (is_gzip(path)) return decompress_gzip(path, max_output_bytes);
    auto bytes = read_binary(path);
    if (bytes.size() > max_output_bytes) bytes.resize(max_output_bytes);
    return bytes;
}

std::uint64_t decompress_gzip_to_file(const std::filesystem::path& source,
                                      const std::filesystem::path& destination,
                                      std::size_t max_output_bytes) {
    std::ifstream input(source, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open gzip file: " + path_to_utf8(source));
    if (destination.has_parent_path()) ensure_directory(destination.parent_path());
    std::ofstream output(destination, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("cannot create extracted file: " + path_to_utf8(destination));

    z_stream inflater{};
    if (inflateInit2(&inflater, 15 + 32) != Z_OK) throw std::runtime_error("zlib inflateInit2 failed");
    std::array<unsigned char, 64U * 1024U> input_buffer{};
    std::array<unsigned char, 64U * 1024U> output_buffer{};
    std::uint64_t total_output = 0;
    int result = Z_OK;
    while (result != Z_STREAM_END) {
        input.read(reinterpret_cast<char*>(input_buffer.data()), static_cast<std::streamsize>(input_buffer.size()));
        const auto count = input.gcount();
        if (count <= 0 && input.eof()) {
            inflateEnd(&inflater);
            throw std::runtime_error("gzip stream is truncated: " + path_to_utf8(source));
        }
        inflater.next_in = input_buffer.data();
        inflater.avail_in = static_cast<uInt>(count);
        while (inflater.avail_in > 0) {
            inflater.next_out = output_buffer.data();
            inflater.avail_out = static_cast<uInt>(output_buffer.size());
            result = inflate(&inflater, Z_NO_FLUSH);
            if (result != Z_OK && result != Z_STREAM_END) {
                inflateEnd(&inflater);
                throw std::runtime_error("gzip decompression failed: " + path_to_utf8(source));
            }
            const std::size_t produced = output_buffer.size() - inflater.avail_out;
            total_output += produced;
            if (total_output > max_output_bytes) {
                inflateEnd(&inflater);
                throw std::runtime_error("gzip output exceeds extraction limit: " + path_to_utf8(source));
            }
            if (produced > 0) {
                output.write(reinterpret_cast<const char*>(output_buffer.data()), static_cast<std::streamsize>(produced));
                if (!output) {
                    inflateEnd(&inflater);
                    throw std::runtime_error("cannot write extracted file: " + path_to_utf8(destination));
                }
            }
            if (result == Z_STREAM_END) break;
        }
    }
    inflateEnd(&inflater);
    output.close();
    if (!output) throw std::runtime_error("failed to finalize extracted file: " + path_to_utf8(destination));
    return total_output;
}

MaterializeResult materialize_text_file(const std::filesystem::path& source,
                                        const std::filesystem::path& destination,
                                        std::size_t max_output_bytes) {
    if (is_gzip(source)) {
        const std::uint64_t bytes = decompress_gzip_to_file(source, destination, max_output_bytes);
        return MaterializeResult{bytes, sha256_hex(destination)};
    }
    if (destination.has_parent_path()) ensure_directory(destination.parent_path());
    std::error_code error;
    std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, error);
    if (error) throw std::runtime_error("cannot materialize plain file: " + error.message());
    const std::uint64_t bytes = io::file_size(destination);
    if (bytes > max_output_bytes) {
        std::filesystem::remove(destination);
        throw std::runtime_error("materialized file exceeds extraction limit");
    }
    return MaterializeResult{bytes, sha256_hex(destination)};
}
std::string sha256_hex(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open file for SHA-256: " + path_to_utf8(path));
    Sha256 hash;
    std::array<std::uint8_t, 64U * 1024U> buffer{};
    while (stream) {
        stream.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        const auto count = stream.gcount();
        if (count > 0) hash.update(buffer.data(), static_cast<std::size_t>(count));
    }
    return digest_to_hex(hash.finish());
}

std::string sha256_hex(const std::vector<std::uint8_t>& bytes) {
    Sha256 hash;
    if (!bytes.empty()) hash.update(bytes.data(), bytes.size());
    return digest_to_hex(hash.finish());
}

std::string sanitize_filename(const std::string& filename) {
    std::string result;
    result.reserve(filename.size());
    for (const unsigned char ch : filename) {
        if (std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-' || ch == '+') result.push_back(static_cast<char>(ch));
        else result.push_back('_');
    }
    if (result.empty() || result == "." || result == "..") throw std::runtime_error("unsafe or empty filename: " + filename);
    return result;
}

void replace_file(const std::filesystem::path& source, const std::filesystem::path& destination) {
    ensure_directory(destination.parent_path());
    std::error_code error;
    std::filesystem::rename(source, destination, error);
    if (!error) return;
    std::filesystem::remove(destination, error);
    error.clear();
    std::filesystem::rename(source, destination, error);
    if (error) throw std::runtime_error("cannot move " + path_to_utf8(source) + " to " + path_to_utf8(destination) + ": " + error.message());
}

std::string relative_path_text(const std::filesystem::path& path, const std::filesystem::path& root) {
    std::error_code error;
    const auto relative = std::filesystem::relative(path, root, error);
    return path_to_utf8(error ? path : relative);
}

}  // namespace sis_eval::io


