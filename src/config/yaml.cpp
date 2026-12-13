#include "sis_eval/yaml.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <utility>

namespace sis_eval::yaml {
namespace {

struct SourceLine {
    int number = 0;
    int indent = 0;
    std::string content;
};

std::string trim(std::string_view input) {
    std::size_t begin = 0;
    while (begin < input.size() && std::isspace(static_cast<unsigned char>(input[begin]))) {
        ++begin;
    }
    std::size_t end = input.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    return std::string(input.substr(begin, end - begin));
}

std::string strip_comment(std::string_view input) {
    bool single_quote = false;
    bool double_quote = false;
    bool escaped = false;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char ch = input[i];
        if (double_quote) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                double_quote = false;
            }
            continue;
        }
        if (single_quote) {
            if (ch == '\'') {
                if (i + 1 < input.size() && input[i + 1] == '\'') {
                    ++i;
                } else {
                    single_quote = false;
                }
            }
            continue;
        }
        if (ch == '"') {
            double_quote = true;
        } else if (ch == '\'') {
            single_quote = true;
        } else if (ch == '#' && (i == 0 || std::isspace(static_cast<unsigned char>(input[i - 1])))) {
            return trim(input.substr(0, i));
        }
    }
    return trim(input);
}

std::vector<SourceLine> tokenize_lines(std::string_view text, const std::string& source_name) {
    std::vector<SourceLine> lines;
    std::istringstream stream{std::string(text)};
    std::string raw;
    int line_number = 0;
    while (std::getline(stream, raw)) {
        ++line_number;
        if (!raw.empty() && raw.back() == '\r') {
            raw.pop_back();
        }
        int indent = 0;
        while (indent < static_cast<int>(raw.size()) && raw[indent] == ' ') {
            ++indent;
        }
        if (indent < static_cast<int>(raw.size()) && raw[indent] == '\t') {
            throw ParseError(source_name, line_number, "tab indentation is not allowed");
        }
        const std::string content = strip_comment(std::string_view(raw).substr(static_cast<std::size_t>(indent)));
        if (content.empty()) {
            continue;
        }
        if (indent % 2 != 0) {
            throw ParseError(source_name, line_number, "indentation must use an even number of spaces");
        }
        lines.push_back(SourceLine{line_number, indent, content});
    }
    return lines;
}

std::string unquote(std::string_view value, const std::string& source_name, int line) {
    if (value.size() < 2) {
        return std::string(value);
    }
    if (value.front() == '"' && value.back() == '"') {
        std::string result;
        result.reserve(value.size() - 2);
        bool escaped = false;
        for (std::size_t i = 1; i + 1 < value.size(); ++i) {
            const char ch = value[i];
            if (escaped) {
                switch (ch) {
                    case 'n': result.push_back('\n'); break;
                    case 'r': result.push_back('\r'); break;
                    case 't': result.push_back('\t'); break;
                    case '\\': result.push_back('\\'); break;
                    case '"': result.push_back('"'); break;
                    default: result.push_back(ch); break;
                }
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else {
                result.push_back(ch);
            }
        }
        if (escaped) {
            throw ParseError(source_name, line, "unterminated escape sequence in quoted string");
        }
        return result;
    }
    if (value.front() == '\'' && value.back() == '\'') {
        std::string result;
        result.reserve(value.size() - 2);
        for (std::size_t i = 1; i + 1 < value.size(); ++i) {
            if (value[i] == '\'' && i + 2 < value.size() && value[i + 1] == '\'') {
                result.push_back('\'');
                ++i;
            } else {
                result.push_back(value[i]);
            }
        }
        return result;
    }
    return std::string(value);
}

std::vector<std::string> split_inline_list(std::string_view input, const std::string& source_name, int line) {
    std::vector<std::string> parts;
    std::string current;
    bool single_quote = false;
    bool double_quote = false;
    bool escaped = false;
    for (const char ch : input) {
        if (double_quote) {
            current.push_back(ch);
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                double_quote = false;
            }
        } else if (single_quote) {
            current.push_back(ch);
            if (ch == '\'') {
                single_quote = false;
            }
        } else if (ch == '"') {
            double_quote = true;
            current.push_back(ch);
        } else if (ch == '\'') {
            single_quote = true;
            current.push_back(ch);
        } else if (ch == ',') {
            parts.push_back(trim(current));
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    if (single_quote || double_quote) {
        throw ParseError(source_name, line, "unterminated quote in inline list");
    }
    const std::string tail = trim(current);
    if (!tail.empty()) {
        parts.push_back(tail);
    }
    return parts;
}

class Parser {
public:
    Parser(std::vector<SourceLine> lines, std::string source_name)
        : lines_(std::move(lines)), source_name_(std::move(source_name)) {}

    Node parse_document() {
        if (lines_.empty()) {
            throw ParseError(source_name_, 1, "configuration document is empty");
        }
        if (lines_.front().indent != 0) {
            throw ParseError(source_name_, lines_.front().number, "root mapping must start at column 1");
        }
        if (lines_.front().content.starts_with("- ")) {
            throw ParseError(source_name_, lines_.front().number, "root node must be a mapping");
        }
        Node root = parse_mapping(0);
        if (index_ != lines_.size()) {
            throw ParseError(source_name_, lines_[index_].number, "unexpected content after root mapping");
        }
        return root;
    }

private:
    Node parse_block(int indent) {
        if (index_ >= lines_.size()) {
            throw ParseError(source_name_, 1, "expected nested block");
        }
        if (lines_[index_].indent != indent) {
            throw ParseError(source_name_, lines_[index_].number, "invalid nested indentation");
        }
        if (lines_[index_].content.starts_with("- ")) {
            return parse_sequence(indent);
        }
        return parse_mapping(indent);
    }

    Node parse_mapping(int indent) {
        Node node;
        node.kind = Node::Kind::Mapping;
        node.line = lines_[index_].number;
        while (index_ < lines_.size() && lines_[index_].indent == indent) {
            const SourceLine& line = lines_[index_];
            if (line.content.starts_with("- ")) {
                throw ParseError(source_name_, line.number, "sequence item is not allowed in a mapping block");
            }
            const std::size_t colon = line.content.find(':');
            if (colon == std::string::npos) {
                throw ParseError(source_name_, line.number, "expected 'key: value'");
            }
            const std::string key_text = trim(std::string_view(line.content).substr(0, colon));
            if (key_text.empty()) {
                throw ParseError(source_name_, line.number, "mapping key is empty");
            }
            const std::string key = unquote(key_text, source_name_, line.number);
            if (node.mapping.contains(key)) {
                throw ParseError(source_name_, line.number, "duplicate mapping key: " + key);
            }
            const std::string rest = trim(std::string_view(line.content).substr(colon + 1));
            const int line_number = line.number;
            ++index_;
            Node value;
            value.line = line_number;
            if (rest.empty()) {
                if (index_ < lines_.size() && lines_[index_].indent > indent) {
                    if (lines_[index_].indent != indent + 2) {
                        throw ParseError(source_name_, lines_[index_].number, "nested block must be indented by exactly two spaces");
                    }
                    value = parse_block(indent + 2);
                } else {
                    value.kind = Node::Kind::Null;
                }
            } else {
                value = parse_scalar(rest, line_number);
            }
            node.mapping.emplace(key, std::move(value));
        }
        return node;
    }

    Node parse_sequence(int indent) {
        Node node;
        node.kind = Node::Kind::Sequence;
        node.line = lines_[index_].number;
        while (index_ < lines_.size() && lines_[index_].indent == indent) {
            const SourceLine& line = lines_[index_];
            if (!line.content.starts_with("- ")) {
                break;
            }
            const std::string value_text = trim(std::string_view(line.content).substr(2));
            if (value_text.empty()) {
                throw ParseError(source_name_, line.number, "empty sequence item is unsupported");
            }
            Node item = parse_scalar(value_text, line.number);
            node.sequence.push_back(std::move(item));
            ++index_;
        }
        return node;
    }

    Node parse_scalar(std::string_view raw, int line) {
        const std::string value = trim(raw);
        Node node;
        node.line = line;
        if (value.empty()) {
            node.kind = Node::Kind::Null;
            return node;
        }
        if (value.size() >= 2 && value.front() == '[' && value.back() == ']') {
            node.kind = Node::Kind::Sequence;
            const auto parts = split_inline_list(std::string_view(value).substr(1, value.size() - 2), source_name_, line);
            for (const auto& part : parts) {
                if (part.empty()) {
                    throw ParseError(source_name_, line, "empty item in inline list");
                }
                node.sequence.push_back(parse_scalar(part, line));
            }
            return node;
        }
        if ((value.front() == '"' && value.back() == '"') || (value.front() == '\'' && value.back() == '\'')) {
            node.kind = Node::Kind::String;
            node.string_value = unquote(value, source_name_, line);
            return node;
        }
        std::string lower = value;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (lower == "true" || lower == "false") {
            node.kind = Node::Kind::Boolean;
            node.boolean_value = lower == "true";
            return node;
        }
        if (lower == "null" || lower == "~") {
            node.kind = Node::Kind::Null;
            return node;
        }

        std::int64_t integer = 0;
        const auto int_result = std::from_chars(value.data(), value.data() + value.size(), integer);
        if (int_result.ec == std::errc{} && int_result.ptr == value.data() + value.size()) {
            node.kind = Node::Kind::Integer;
            node.integer_value = integer;
            return node;
        }

        char* end = nullptr;
        const double number = std::strtod(value.c_str(), &end);
        if (end == value.c_str() + value.size() && std::isfinite(number)) {
            node.kind = Node::Kind::Number;
            node.number_value = number;
            return node;
        }

        node.kind = Node::Kind::String;
        node.string_value = value;
        return node;
    }

    std::vector<SourceLine> lines_;
    std::string source_name_;
    std::size_t index_ = 0;
};

std::string describe(const Node& node) {
    switch (node.kind) {
        case Node::Kind::Null: return "null";
        case Node::Kind::Boolean: return "boolean";
        case Node::Kind::Integer: return "integer";
        case Node::Kind::Number: return "number";
        case Node::Kind::String: return "string";
        case Node::Kind::Sequence: return "sequence";
        case Node::Kind::Mapping: return "mapping";
    }
    return "unknown";
}

}  // namespace

ParseError::ParseError(std::string source, int line, std::string message)
    : std::runtime_error(source + ":" + std::to_string(line) + ": " + message), source_(std::move(source)), line_(line) {}

const Node* Node::find(std::string_view key) const {
    if (kind != Kind::Mapping) {
        return nullptr;
    }
    const auto it = mapping.find(std::string(key));
    return it == mapping.end() ? nullptr : &it->second;
}

const Node& Node::require(std::string_view key, const std::string& context) const {
    const Node* node = find(key);
    if (node == nullptr) {
        throw std::runtime_error(context + ": missing required field '" + std::string(key) + "'");
    }
    return *node;
}

std::string Node::as_string(const std::string& context) const {
    if (kind != Kind::String) {
        throw std::runtime_error(context + ": expected string, got " + describe(*this));
    }
    return string_value;
}

bool Node::as_bool(const std::string& context) const {
    if (kind != Kind::Boolean) {
        throw std::runtime_error(context + ": expected boolean, got " + describe(*this));
    }
    return boolean_value;
}

std::int64_t Node::as_int(const std::string& context) const {
    if (kind != Kind::Integer) {
        throw std::runtime_error(context + ": expected integer, got " + describe(*this));
    }
    return integer_value;
}

double Node::as_number(const std::string& context) const {
    if (kind == Kind::Integer) {
        return static_cast<double>(integer_value);
    }
    if (kind != Kind::Number) {
        throw std::runtime_error(context + ": expected number, got " + describe(*this));
    }
    return number_value;
}

const std::vector<Node>& Node::as_sequence(const std::string& context) const {
    if (kind != Kind::Sequence) {
        throw std::runtime_error(context + ": expected sequence, got " + describe(*this));
    }
    return sequence;
}

const std::map<std::string, Node>& Node::as_mapping(const std::string& context) const {
    if (kind != Kind::Mapping) {
        throw std::runtime_error(context + ": expected mapping, got " + describe(*this));
    }
    return mapping;
}

Node parse(std::string_view text, std::string source_name) {
    Parser parser(tokenize_lines(text, source_name), std::move(source_name));
    return parser.parse_document();
}

Node parse_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("cannot open configuration file: " + path.string());
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return parse(buffer.str(), path.string());
}

}  // namespace sis_eval::yaml

