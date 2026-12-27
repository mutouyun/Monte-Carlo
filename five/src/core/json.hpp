#pragma once

// Internal minimal JSON value/parser/writer for the P1 core serializers.
// Supports: null, bool, integer (signed/unsigned), string, array, object.
// Floating point numbers are rejected on purpose (RuleConfig v1 has none and
// all P1 golden/record JSON is integer/string/bool only).

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace five::core::detail {

class Json {
public:
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;
    using Storage = std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, std::string,
                                 double, Array, Object>;

    Json() noexcept : value_(nullptr) {}
    Json(std::nullptr_t) noexcept : value_(nullptr) {}
    Json(bool v) noexcept : value_(v) {}
    Json(int v) : value_(static_cast<std::int64_t>(v)) {}
    Json(unsigned v) : value_(static_cast<std::uint64_t>(v)) {}
    Json(long v) : value_(static_cast<std::int64_t>(v)) {}
    Json(unsigned long v) : value_(static_cast<std::uint64_t>(v)) {}
    Json(long long v) : value_(static_cast<std::int64_t>(v)) {}
    Json(unsigned long long v) : value_(static_cast<std::uint64_t>(v)) {}
    Json(double v) : value_(v) {}
    Json(const char* v) : value_(std::string(v == nullptr ? "" : v)) {}
    Json(std::string v) : value_(std::move(v)) {}
    Json(Array v) : value_(std::move(v)) {}
    Json(Object v) : value_(std::move(v)) {}

    bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(value_); }
    bool is_bool() const noexcept { return std::holds_alternative<bool>(value_); }
    bool is_integer() const noexcept {
        return std::holds_alternative<std::int64_t>(value_) ||
               std::holds_alternative<std::uint64_t>(value_);
    }
    bool is_signed_integer() const noexcept { return std::holds_alternative<std::int64_t>(value_); }
    bool is_unsigned_integer() const noexcept { return std::holds_alternative<std::uint64_t>(value_); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(value_); }
    bool is_double() const noexcept { return std::holds_alternative<double>(value_); }
    bool is_array() const noexcept { return std::holds_alternative<Array>(value_); }
    bool is_object() const noexcept { return std::holds_alternative<Object>(value_); }

    bool as_bool() const {
        if (!is_bool()) throw std::logic_error("json: not a bool");
        return std::get<bool>(value_);
    }
    std::int64_t as_int64() const {
        if (std::holds_alternative<std::int64_t>(value_)) return std::get<std::int64_t>(value_);
        if (std::holds_alternative<std::uint64_t>(value_)) {
            const auto u = std::get<std::uint64_t>(value_);
            return static_cast<std::int64_t>(u);
        }
        throw std::logic_error("json: not an integer");
    }
    std::uint64_t as_uint64() const {
        if (std::holds_alternative<std::uint64_t>(value_)) return std::get<std::uint64_t>(value_);
        if (std::holds_alternative<std::int64_t>(value_)) {
            const auto i = std::get<std::int64_t>(value_);
            if (i < 0) throw std::logic_error("json: negative integer");
            return static_cast<std::uint64_t>(i);
        }
        throw std::logic_error("json: not an integer");
    }
    const std::string& as_string() const {
        if (!is_string()) throw std::logic_error("json: not a string");
        return std::get<std::string>(value_);
    }
    double as_double() const {
        if (std::holds_alternative<double>(value_)) return std::get<double>(value_);
        if (std::holds_alternative<std::uint64_t>(value_)) {
            return static_cast<double>(std::get<std::uint64_t>(value_));
        }
        if (std::holds_alternative<std::int64_t>(value_)) {
            return static_cast<double>(std::get<std::int64_t>(value_));
        }
        throw std::logic_error("json: not a number");
    }
    const Array& as_array() const {
        if (!is_array()) throw std::logic_error("json: not an array");
        return std::get<Array>(value_);
    }
    Array& as_array() {
        if (!is_array()) throw std::logic_error("json: not an array");
        return std::get<Array>(value_);
    }
    const Object& as_object() const {
        if (!is_object()) throw std::logic_error("json: not an object");
        return std::get<Object>(value_);
    }
    Object& as_object() {
        if (!is_object()) throw std::logic_error("json: not an object");
        return std::get<Object>(value_);
    }
    const Json* find(const std::string& key) const noexcept {
        if (!is_object()) return nullptr;
        const auto& obj = std::get<Object>(value_);
        const auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }

    std::string dump() const;
    static bool parse(std::string_view text, Json& out, std::string& error);

private:
    Storage value_;
};

namespace json_detail {

inline void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool parse(Json& out, std::string& error) {
        skip_ws();
        if (!parse_value(out, 0)) {
            error = error_;
            return false;
        }
        skip_ws();
        if (pos_ != text_.size()) {
            error = "trailing data after JSON value";
            return false;
        }
        return true;
    }

private:
    void skip_ws() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++pos_;
            else break;
        }
    }
    bool fail(const std::string& message) {
        if (error_.empty()) error_ = message + " at offset " + std::to_string(pos_);
        return false;
    }
    bool parse_value(Json& out, int depth) {
        if (depth > 64) return fail("JSON nesting too deep");
        skip_ws();
        if (pos_ >= text_.size()) return fail("unexpected end of JSON");
        const char c = text_[pos_];
        if (c == '{') return parse_object(out, depth);
        if (c == '[') return parse_array(out, depth);
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out = Json(std::move(s));
            return true;
        }
        if (c == 't') return parse_literal("true", Json(true), out);
        if (c == 'f') return parse_literal("false", Json(false), out);
        if (c == 'n') return parse_literal("null", Json(nullptr), out);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
        return fail("unexpected character in JSON");
    }
    bool parse_literal(std::string_view lit, Json value, Json& out) {
        if (text_.substr(pos_, lit.size()) != lit) return fail("invalid JSON literal");
        pos_ += lit.size();
        out = std::move(value);
        return true;
    }
    bool parse_number(Json& out) {
        const std::size_t start = pos_;
        bool negative = false;
        if (text_[pos_] == '-') {
            negative = true;
            ++pos_;
        }
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            return fail("invalid JSON number");
        }
        if (text_[pos_] == '0') {
            ++pos_;
            if (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                return fail("leading zeros are not allowed in JSON numbers");
            }
        } else {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        bool is_float = false;
        if (pos_ < text_.size() && text_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid JSON number fraction");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid JSON number exponent");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        const std::string digits(text_.substr(start, pos_ - start));
        if (is_float) {
            char* end = nullptr;
            const double v = std::strtod(digits.c_str(), &end);
            if (end == nullptr || static_cast<std::size_t>(end - digits.c_str()) != digits.size() ||
                !std::isfinite(v)) {
                return fail("invalid JSON floating-point number");
            }
            out = Json(v);
            return true;
        }
        std::size_t used = 0;
        try {
            if (negative) {
                const long long v = std::stoll(digits, &used, 10);
                if (used != digits.size()) return fail("invalid JSON number");
                out = Json(static_cast<std::int64_t>(v));
            } else {
                const unsigned long long v = std::stoull(digits, &used, 10);
                if (used != digits.size()) return fail("invalid JSON number");
                out = Json(static_cast<std::uint64_t>(v));
            }
        } catch (...) {
            return fail("JSON number out of range");
        }
        return true;
    }
    bool parse_hex4(std::uint32_t& out) {
        if (pos_ + 4 > text_.size()) return fail("truncated \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return fail("invalid \\u escape");
        }
        return true;
    }
    bool parse_string(std::string& out) {
        if (text_[pos_] != '"') return fail("expected string");
        ++pos_;
        out.clear();
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("unescaped control character in JSON string");
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= text_.size()) return fail("truncated escape sequence");
            const char esc = text_[pos_++];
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
                std::uint32_t cp = 0;
                if (!parse_hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (pos_ + 2 > text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
                        return fail("lone high surrogate in JSON string");
                    }
                    pos_ += 2;
                    std::uint32_t low = 0;
                    if (!parse_hex4(low)) return false;
                    if (low < 0xDC00 || low > 0xDFFF) return fail("invalid low surrogate");
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return fail("lone low surrogate in JSON string");
                }
                append_utf8(out, cp);
                break;
            }
            default:
                return fail("invalid escape sequence");
            }
        }
        return fail("unterminated JSON string");
    }
    bool parse_array(Json& out, int depth) {
        ++pos_;
        Json::Array arr;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            out = Json(std::move(arr));
            return true;
        }
        for (;;) {
            Json item;
            if (!parse_value(item, depth + 1)) return false;
            arr.push_back(std::move(item));
            skip_ws();
            if (pos_ >= text_.size()) return fail("unterminated JSON array");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                out = Json(std::move(arr));
                return true;
            }
            return fail("expected ',' or ']' in JSON array");
        }
    }
    bool parse_object(Json& out, int depth) {
        ++pos_;
        Json::Object obj;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            out = Json(std::move(obj));
            return true;
        }
        for (;;) {
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != '"') return fail("expected object key");
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != ':') return fail("expected ':' after key");
            ++pos_;
            Json value;
            if (!parse_value(value, depth + 1)) return false;
            if (!obj.emplace(std::move(key), std::move(value)).second) {
                return fail("duplicate key in JSON object");
            }
            skip_ws();
            if (pos_ >= text_.size()) return fail("unterminated JSON object");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                out = Json(std::move(obj));
                return true;
            }
            return fail("expected ',' or '}' in JSON object");
        }
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::string error_;
};

inline void dump_string(const std::string& s, std::string& out) {
    out.push_back('"');
    for (const unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                static const char* hex = "0123456789abcdef";
                out += "\\u00";
                out.push_back(hex[(c >> 4) & 0xF]);
                out.push_back(hex[c & 0xF]);
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
}

inline void dump_value(const Json& j, std::string& out) {
    if (j.is_null()) {
        out += "null";
    } else if (j.is_bool()) {
        out += j.as_bool() ? "true" : "false";
    } else if (j.is_signed_integer()) {
        out += std::to_string(j.as_int64());
    } else if (j.is_unsigned_integer()) {
        out += std::to_string(j.as_uint64());
    } else if (j.is_double()) {
        const double v = j.as_double();
        if (!std::isfinite(v)) {
            out += "0";
        } else {
            char buffer[40];
            std::snprintf(buffer, sizeof(buffer), "%.17g", v);
            // Keep JSON numbers valid (no leading '+' / no "nan"/"inf").
            out += buffer;
        }
    } else if (j.is_string()) {
        dump_string(j.as_string(), out);
    } else if (j.is_array()) {
        out.push_back('[');
        bool first = true;
        for (const Json& item : j.as_array()) {
            if (!first) out.push_back(',');
            first = false;
            dump_value(item, out);
        }
        out.push_back(']');
    } else if (j.is_object()) {
        out.push_back('{');
        bool first = true;
        for (const auto& kv : j.as_object()) {
            if (!first) out.push_back(',');
            first = false;
            dump_string(kv.first, out);
            out.push_back(':');
            dump_value(kv.second, out);
        }
        out.push_back('}');
    }
}

}  // namespace json_detail

inline bool Json::parse(std::string_view text, Json& out, std::string& error) {
    json_detail::Parser parser(text);
    return parser.parse(out, error);
}

inline std::string Json::dump() const {
    std::string out;
    json_detail::dump_value(*this, out);
    return out;
}

}  // namespace five::core::detail
