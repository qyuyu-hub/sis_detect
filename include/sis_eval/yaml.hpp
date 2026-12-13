#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace sis_eval::yaml {

class ParseError : public std::runtime_error {
public:
    ParseError(std::string source, int line, std::string message);
    [[nodiscard]] const std::string& source() const noexcept { return source_; }
    [[nodiscard]] int line() const noexcept { return line_; }

private:
    std::string source_;
    int line_;
};

struct Node {
    enum class Kind { Null, Boolean, Integer, Number, String, Sequence, Mapping };

    Kind kind = Kind::Null;
    bool boolean_value = false;
    std::int64_t integer_value = 0;
    double number_value = 0.0;
    std::string string_value;
    std::vector<Node> sequence;
    std::map<std::string, Node> mapping;
    int line = 0;

    [[nodiscard]] const Node* find(std::string_view key) const;
    [[nodiscard]] const Node& require(std::string_view key, const std::string& context) const;
    [[nodiscard]] std::string as_string(const std::string& context) const;
    [[nodiscard]] bool as_bool(const std::string& context) const;
    [[nodiscard]] std::int64_t as_int(const std::string& context) const;
    [[nodiscard]] double as_number(const std::string& context) const;
    [[nodiscard]] const std::vector<Node>& as_sequence(const std::string& context) const;
    [[nodiscard]] const std::map<std::string, Node>& as_mapping(const std::string& context) const;
};

[[nodiscard]] Node parse(std::string_view text, std::string source_name);
[[nodiscard]] Node parse_file(const std::filesystem::path& path);

}  // namespace sis_eval::yaml
