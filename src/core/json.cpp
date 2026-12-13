#include "sis_eval/json.hpp"

#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace sis_eval::json {
namespace {

void append_utf8(std::string& output, unsigned codepoint) {
    if (codepoint <= 0x7F) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FF) {
        output.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else if (codepoint <= 0xFFFF) {
        output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
        output.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    Value parse_document() {
        skip_whitespace();
        Value value = parse_value();
        skip_whitespace();
        if (position_ != text_.size()) {
            fail("unexpected trailing data");
        }
        return value;
    }

private:
    [[noreturn]] void fail(const std::string& message) const {
        throw ParseError("JSON parse error at byte " + std::to_string(position_) + ": " + message);
    }

    void skip_whitespace() {
        while (position_ < text_.size()) {
            const char ch = text_[position_];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++position_;
            } else {
                break;
            }
        }
    }

    char peek() const {
        if (position_ >= text_.size()) {
            fail("unexpected end of input");
        }
        return text_[position_];
    }

    char consume() {
        const char ch = peek();
        ++position_;
        return ch;
    }

    void expect(char expected) {
        if (consume() != expected) {
            fail(std::string("expected '") + expected + "'");
        }
    }

    Value parse_value() {
        skip_whitespace();
        switch (peek()) {
            case '{': return parse_object();
            case '[': return parse_array();
            case '"': {
                Value value;
                value.kind = Value::Kind::String;
                value.string_value = parse_string();
                return value;
            }
            case 't': parse_literal("true"); return Value{Value::Kind::Boolean, true, 0.0, {}, {}, {}};
            case 'f': parse_literal("false"); return Value{Value::Kind::Boolean, false, 0.0, {}, {}, {}};
            case 'n': parse_literal("null"); return Value{};
            default: return parse_number();
        }
    }

    void parse_literal(std::string_view literal) {
        if (text_.substr(position_, literal.size()) != literal) {
            fail("invalid literal");
        }
        position_ += literal.size();
    }

    Value parse_object() {
        Value value;
        value.kind = Value::Kind::Object;
        expect('{');
        skip_whitespace();
        if (peek() == '}') {
            ++position_;
            return value;
        }
        while (true) {
            skip_whitespace();
            if (peek() != '"') {
                fail("object key must be a string");
            }
            std::string key = parse_string();
            skip_whitespace();
            expect(':');
            Value item = parse_value();
            if (value.object.contains(key)) {
                fail("duplicate object key");
            }
            value.object.emplace(std::move(key), std::move(item));
            skip_whitespace();
            const char delimiter = consume();
            if (delimiter == '}') {
                break;
            }
            if (delimiter != ',') {
                fail("expected ',' or '}' in object");
            }
        }
        return value;
    }

    Value parse_array() {
        Value value;
        value.kind = Value::Kind::Array;
        expect('[');
        skip_whitespace();
        if (peek() == ']') {
            ++position_;
            return value;
        }
        while (true) {
            value.array.push_back(parse_value());
            skip_whitespace();
            const char delimiter = consume();
            if (delimiter == ']') {
                break;
            }
            if (delimiter != ',') {
                fail("expected ',' or ']' in array");
            }
        }
        return value;
    }

    static int hex_value(char ch) {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    }

    unsigned parse_hex4() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const int digit = hex_value(consume());
            if (digit < 0) {
                fail("invalid unicode escape");
            }
            value = value * 16U + static_cast<unsigned>(digit);
        }
        return value;
    }

    std::string parse_string() {
        expect('"');
        std::string output;
        while (true) {
            const char ch = consume();
            if (ch == '"') {
                break;
            }
            if (static_cast<unsigned char>(ch) < 0x20) {
                fail("control character in string");
            }
            if (ch != '\\') {
                output.push_back(ch);
                continue;
            }
            const char escaped = consume();
            switch (escaped) {
                case '"': output.push_back('"'); break;
                case '\\': output.push_back('\\'); break;
                case '/': output.push_back('/'); break;
                case 'b': output.push_back('\b'); break;
                case 'f': output.push_back('\f'); break;
                case 'n': output.push_back('\n'); break;
                case 'r': output.push_back('\r'); break;
                case 't': output.push_back('\t'); break;
                case 'u': {
                    unsigned codepoint = parse_hex4();
                    if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                        if (consume() != '\\' || consume() != 'u') {
                            fail("invalid surrogate pair");
                        }
                        const unsigned low = parse_hex4();
                        if (low < 0xDC00 || low > 0xDFFF) {
                            fail("invalid surrogate pair");
                        }
                        codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) + (low - 0xDC00U);
                    }
                    append_utf8(output, codepoint);
                    break;
                }
                default: fail("invalid escape sequence");
            }
        }
        return output;
    }

    Value parse_number() {
        const std::size_t begin = position_;
        if (position_ < text_.size() && text_[position_] == '-') {
            ++position_;
        }
        if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9') {
            fail("invalid number");
        }
        if (text_[position_] == '0') {
            ++position_;
        } else {
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9') {
                fail("invalid fraction");
            }
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9') {
                fail("invalid exponent");
            }
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
        }
        const std::string text(text_.substr(begin, position_ - begin));
        char* end = nullptr;
        const double number = std::strtod(text.c_str(), &end);
        if (end != text.c_str() + text.size() || !std::isfinite(number)) {
            fail("invalid number");
        }
        Value value;
        value.kind = Value::Kind::Number;
        value.number_value = number;
        return value;
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

std::string describe(const Value& value) {
    switch (value.kind) {
        case Value::Kind::Null: return "null";
        case Value::Kind::Boolean: return "boolean";
        case Value::Kind::Number: return "number";
        case Value::Kind::String: return "string";
        case Value::Kind::Array: return "array";
        case Value::Kind::Object: return "object";
    }
    return "unknown";
}

}  // namespace

const Value* Value::find(std::string_view key) const {
    if (kind != Kind::Object) {
        return nullptr;
    }
    const auto it = object.find(std::string(key));
    return it == object.end() ? nullptr : &it->second;
}

const Value& Value::require(std::string_view key, const std::string& context) const {
    const Value* value = find(key);
    if (value == nullptr) {
        throw std::runtime_error(context + ": missing required JSON field '" + std::string(key) + "'");
    }
    return *value;
}

std::string Value::as_string(const std::string& context) const {
    if (kind != Kind::String) {
        throw std::runtime_error(context + ": expected string, got " + describe(*this));
    }
    return string_value;
}

double Value::as_number(const std::string& context) const {
    if (kind != Kind::Number) {
        throw std::runtime_error(context + ": expected number, got " + describe(*this));
    }
    return number_value;
}

std::int64_t Value::as_int64(const std::string& context) const {
    const double number = as_number(context);
    if (std::floor(number) != number || number < static_cast<double>(INT64_MIN) || number > static_cast<double>(INT64_MAX)) {
        throw std::runtime_error(context + ": expected integer");
    }
    return static_cast<std::int64_t>(number);
}

bool Value::as_bool(const std::string& context) const {
    if (kind != Kind::Boolean) {
        throw std::runtime_error(context + ": expected boolean, got " + describe(*this));
    }
    return boolean_value;
}

const std::vector<Value>& Value::as_array(const std::string& context) const {
    if (kind != Kind::Array) {
        throw std::runtime_error(context + ": expected array, got " + describe(*this));
    }
    return array;
}

const std::map<std::string, Value>& Value::as_object(const std::string& context) const {
    if (kind != Kind::Object) {
        throw std::runtime_error(context + ": expected object, got " + describe(*this));
    }
    return object;
}

Value parse(std::string_view text) {
    return Parser(text).parse_document();
}

}  // namespace sis_eval::json
