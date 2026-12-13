#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <stdexcept>
#include <vector>

namespace sis_eval::json {

class ParseError : public std::runtime_error {
public:
    explicit ParseError(const std::string& message) : std::runtime_error(message) {}
};

struct Value {
    enum class Kind { Null, Boolean, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool boolean_value = false;
    double number_value = 0.0;
    std::string string_value;
    std::vector<Value> array;
    std::map<std::string, Value> object;

    [[nodiscard]] const Value* find(std::string_view key) const;
    [[nodiscard]] const Value& require(std::string_view key, const std::string& context) const;
    [[nodiscard]] std::string as_string(const std::string& context) const;
    [[nodiscard]] double as_number(const std::string& context) const;
    [[nodiscard]] std::int64_t as_int64(const std::string& context) const;
    [[nodiscard]] bool as_bool(const std::string& context) const;
    [[nodiscard]] const std::vector<Value>& as_array(const std::string& context) const;
    [[nodiscard]] const std::map<std::string, Value>& as_object(const std::string& context) const;
};

[[nodiscard]] Value parse(std::string_view text);

}  // namespace sis_eval::json

