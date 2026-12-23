#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace json {

class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value, std::less<>>;

    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() : data_(std::monostate{}) {}
    explicit Value(bool b) : data_(b) {}
    explicit Value(double n) : data_(n) {}
    explicit Value(std::string s) : data_(std::move(s)) {}
    explicit Value(Array a) : data_(std::move(a)) {}
    explicit Value(Object o) : data_(std::move(o)) {}

    Type type() const noexcept {
        if (std::holds_alternative<bool>(data_)) return Type::Bool;
        if (std::holds_alternative<double>(data_)) return Type::Number;
        if (std::holds_alternative<std::string>(data_)) return Type::String;
        if (std::holds_alternative<Array>(data_)) return Type::Array;
        if (std::holds_alternative<Object>(data_)) return Type::Object;
        return Type::Null;
    }

    bool is_null() const noexcept { return type() == Type::Null; }
    bool is_bool() const noexcept { return type() == Type::Bool; }
    bool is_number() const noexcept { return type() == Type::Number; }
    bool is_string() const noexcept { return type() == Type::String; }
    bool is_array() const noexcept { return type() == Type::Array; }
    bool is_object() const noexcept { return type() == Type::Object; }

    bool as_bool(bool def = false) const noexcept {
        if (auto p = std::get_if<bool>(&data_)) return *p;
        return def;
    }

    double as_double(double def = 0.0) const noexcept {
        if (auto p = std::get_if<double>(&data_)) return *p;
        if (auto p = std::get_if<std::string>(&data_)) {
            char* end = nullptr;
            double v = std::strtod(p->c_str(), &end);
            if (end != p->c_str()) return v;
        }
        return def;
    }

    int as_int(int def = 0) const noexcept {
        if (is_number()) return static_cast<int>(std::llround(std::get<double>(data_)));
        if (is_string()) {
            const auto& s = std::get<std::string>(data_);
            char* end = nullptr;
            long v = std::strtol(s.c_str(), &end, 10);
            if (end != s.c_str()) return static_cast<int>(v);
        }
        return def;
    }

    const std::string& as_string(const std::string& def = empty_string()) const noexcept {
        if (auto p = std::get_if<std::string>(&data_)) return *p;
        return def;
    }

    const Array* as_array() const noexcept { return std::get_if<Array>(&data_); }
    const Object* as_object() const noexcept { return std::get_if<Object>(&data_); }

    bool contains(std::string_view key) const noexcept {
        if (auto obj = std::get_if<Object>(&data_)) {
            return obj->find(key) != obj->end();
        }
        return false;
    }

    const Value* get(std::string_view key) const noexcept {
        if (auto obj = std::get_if<Object>(&data_)) {
            auto it = obj->find(key);
            if (it != obj->end()) return &it->second;
        }
        return nullptr;
    }

    const Value& at_or(std::string_view key, const Value& fallback = null_value()) const noexcept {
        if (auto p = get(key)) return *p;
        return fallback;
    }

    static const Value& null_value() noexcept {
        static const Value kNull;
        return kNull;
    }

private:
    static const std::string& empty_string() noexcept {
        static const std::string kEmpty;
        return kEmpty;
    }

    std::variant<std::monostate, bool, double, std::string, Array, Object> data_;
};

namespace detail {

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    std::optional<Value> parse() {
        skip_ws();
        auto val = parse_value(0);
        if (!val) return std::nullopt;
        skip_ws();
        if (pos_ != input_.size()) return std::nullopt;
        return val;
    }

private:
    static constexpr int kMaxDepth = 64;

    void skip_ws() noexcept {
        while (pos_ < input_.size()) {
            char c = input_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    std::optional<Value> parse_value(int depth) {
        if (depth > kMaxDepth || pos_ >= input_.size()) return std::nullopt;
        skip_ws();
        if (pos_ >= input_.size()) return std::nullopt;

        char c = input_[pos_];
        if (c == '{') return parse_object(depth + 1);
        if (c == '[') return parse_array(depth + 1);
        if (c == '"') {
            auto s = parse_string();
            if (!s) return std::nullopt;
            return Value(std::move(*s));
        }
        if (c == 't') return parse_literal("true", Value(true));
        if (c == 'f') return parse_literal("false", Value(false));
        if (c == 'n') return parse_literal("null", Value());
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        return std::nullopt;
    }

    std::optional<Value> parse_literal(std::string_view lit, Value val) {
        if (input_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return val;
        }
        return std::nullopt;
    }

    std::optional<Value> parse_number() {
        size_t start = pos_;
        if (pos_ < input_.size() && input_[pos_] == '-') ++pos_;
        if (pos_ >= input_.size()) return std::nullopt;

        if (input_[pos_] == '0') {
            ++pos_;
        } else if (input_[pos_] >= '1' && input_[pos_] <= '9') {
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') ++pos_;
        } else {
            return std::nullopt;
        }

        if (pos_ < input_.size() && input_[pos_] == '.') {
            ++pos_;
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') return std::nullopt;
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') ++pos_;
        }

        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) ++pos_;
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') return std::nullopt;
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') ++pos_;
        }

        std::string num_str(input_.substr(start, pos_ - start));
        char* end = nullptr;
        double v = std::strtod(num_str.c_str(), &end);
        if (end != num_str.c_str() + num_str.size()) return std::nullopt;
        return Value(v);
    }

    static bool parse_hex4(std::string_view s, size_t pos, uint32_t& out) noexcept {
        if (pos + 4 > s.size()) return false;
        uint32_t v = 0;
        for (size_t i = 0; i < 4; ++i) {
            char c = s[pos + i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        out = v;
        return true;
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::optional<std::string> parse_string() {
        if (pos_ >= input_.size() || input_[pos_] != '"') return std::nullopt;
        ++pos_;
        std::string out;
        while (pos_ < input_.size()) {
            unsigned char ch = static_cast<unsigned char>(input_[pos_++]);
            if (ch == '"') return out;
            if (ch < 0x20) return std::nullopt;
            if (ch == '\\') {
                if (pos_ >= input_.size()) return std::nullopt;
                char esc = input_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parse_hex4(input_, pos_, cp)) return std::nullopt;
                        pos_ += 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 > input_.size() || input_[pos_] != '\\' || input_[pos_ + 1] != 'u') {
                                return std::nullopt;
                            }
                            uint32_t low = 0;
                            if (!parse_hex4(input_, pos_ + 2, low) || low < 0xDC00 || low > 0xDFFF) {
                                return std::nullopt;
                            }
                            pos_ += 6;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            return std::nullopt;
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        return std::nullopt;
                }
            } else {
                out.push_back(static_cast<char>(ch));
            }
        }
        return std::nullopt;
    }

    std::optional<Value> parse_array(int depth) {
        ++pos_; // skip '['
        Value::Array arr;
        skip_ws();
        if (pos_ < input_.size() && input_[pos_] == ']') {
            ++pos_;
            return Value(std::move(arr));
        }
        while (pos_ < input_.size()) {
            auto elem = parse_value(depth);
            if (!elem) return std::nullopt;
            arr.push_back(std::move(*elem));
            skip_ws();
            if (pos_ >= input_.size()) return std::nullopt;
            if (input_[pos_] == ']') {
                ++pos_;
                return Value(std::move(arr));
            }
            if (input_[pos_] != ',') return std::nullopt;
            ++pos_;
        }
        return std::nullopt;
    }

    std::optional<Value> parse_object(int depth) {
        ++pos_; // skip '{'
        Value::Object obj;
        skip_ws();
        if (pos_ < input_.size() && input_[pos_] == '}') {
            ++pos_;
            return Value(std::move(obj));
        }
        while (pos_ < input_.size()) {
            skip_ws();
            auto key = parse_string();
            if (!key) return std::nullopt;
            skip_ws();
            if (pos_ >= input_.size() || input_[pos_] != ':') return std::nullopt;
            ++pos_;
            auto val = parse_value(depth);
            if (!val) return std::nullopt;
            obj.insert_or_assign(std::move(*key), std::move(*val));
            skip_ws();
            if (pos_ >= input_.size()) return std::nullopt;
            if (input_[pos_] == '}') {
                ++pos_;
                return Value(std::move(obj));
            }
            if (input_[pos_] != ',') return std::nullopt;
            ++pos_;
        }
        return std::nullopt;
    }

    std::string_view input_;
    size_t pos_ = 0;
};

} // namespace detail

inline std::optional<Value> parse(std::string_view input) {
    detail::Parser p(input);
    return p.parse();
}

} // namespace json
