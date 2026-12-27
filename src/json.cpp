#include "hypr3d/json.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <system_error>
#include <utility>

namespace hypr3d::Json {

namespace {

constexpr int MAX_PARSE_DEPTH = 512;

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    Value parseDocument() {
        skipWhitespace();
        if (pos_ >= text_.size()) fail("unexpected end of input");
        Value root = parseValue(0);
        skipWhitespace();
        if (pos_ != text_.size()) fail("unexpected trailing characters");
        return root;
    }

private:
    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;

    [[noreturn]] void fail(const std::string& message) const {
        throw ParseError("line " + std::to_string(line_) + ", column " +
                             std::to_string(column_) + ": " + message,
                         line_, column_);
    }

    char peek() const { return text_[pos_]; }

    char take() {
        char c = text_[pos_++];
        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        return c;
    }

    void skipWhitespace() {
        while (pos_ < text_.size()) {
            char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                take();
            } else {
                break;
            }
        }
    }

    void expectLiteral(std::string_view literal) {
        for (char expected : literal) {
            if (pos_ >= text_.size() || peek() != expected) {
                fail("invalid literal");
            }
            take();
        }
    }

    Value parseValue(int depth) {
        if (depth > MAX_PARSE_DEPTH) fail("maximum nesting depth exceeded");
        skipWhitespace();
        if (pos_ >= text_.size()) fail("unexpected end of input");
        char c = peek();
        if (c == '{') return parseObject(depth);
        if (c == '[') return parseArray(depth);
        if (c == '"') return Value(parseString());
        if (c == 't') {
            expectLiteral("true");
            return Value(true);
        }
        if (c == 'f') {
            expectLiteral("false");
            return Value(false);
        }
        if (c == 'n') {
            expectLiteral("null");
            return Value();
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber();
        fail(std::string("unexpected character '") + c + "'");
    }

    Value parseArray(int depth) {
        take();
        Value::ArrayType array;
        skipWhitespace();
        if (pos_ >= text_.size()) fail("unterminated array");
        if (peek() == ']') {
            take();
            return Value(std::move(array));
        }
        while (true) {
            skipWhitespace();
            if (pos_ >= text_.size()) fail("unterminated array");
            array.push_back(parseValue(depth + 1));
            skipWhitespace();
            if (pos_ >= text_.size()) fail("unterminated array");
            if (peek() == ',') {
                take();
                continue;
            }
            if (peek() == ']') {
                take();
                break;
            }
            fail("expected ',' or ']' in array");
        }
        return Value(std::move(array));
    }

    Value parseObject(int depth) {
        take();
        Value::ObjectType object;
        skipWhitespace();
        if (pos_ >= text_.size()) fail("unterminated object");
        if (peek() == '}') {
            take();
            return Value(std::move(object));
        }
        while (true) {
            skipWhitespace();
            if (pos_ >= text_.size()) fail("unterminated object");
            if (peek() != '"') fail("expected string key in object");
            std::string key = parseString();
            skipWhitespace();
            if (pos_ >= text_.size() || peek() != ':') {
                fail("expected ':' after object key");
            }
            take();
            Value value = parseValue(depth + 1);
            object.insert_or_assign(std::move(key), std::move(value));
            skipWhitespace();
            if (pos_ >= text_.size()) fail("unterminated object");
            if (peek() == ',') {
                take();
                continue;
            }
            if (peek() == '}') {
                take();
                break;
            }
            fail("expected ',' or '}' in object");
        }
        return Value(std::move(object));
    }

    std::string parseString() {
        take();  // opening quote
        std::string result;
        while (true) {
            if (pos_ >= text_.size()) fail("unterminated string");
            unsigned char c = static_cast<unsigned char>(peek());
            if (c == '"') {
                take();
                break;
            }
            if (c == '\\') {
                take();
                if (pos_ >= text_.size()) fail("unterminated escape sequence");
                char escape = take();
                switch (escape) {
                    case '"': result.push_back('"'); break;
                    case '\\': result.push_back('\\'); break;
                    case '/': result.push_back('/'); break;
                    case 'b': result.push_back('\b'); break;
                    case 'f': result.push_back('\f'); break;
                    case 'n': result.push_back('\n'); break;
                    case 'r': result.push_back('\r'); break;
                    case 't': result.push_back('\t'); break;
                    case 'u': appendUnicodeEscape(result); break;
                    default: fail("invalid escape sequence");
                }
                continue;
            }
            if (c < 0x20) fail("unescaped control character in string");
            result.push_back(static_cast<char>(c));
            take();
        }
        return result;
    }

    std::uint32_t parseHex4() {
        if (pos_ + 4 > text_.size()) fail("incomplete unicode escape");
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            char c = take();
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                fail("invalid unicode escape");
            }
        }
        return value;
    }

    void appendUnicodeEscape(std::string& out) {
        std::uint32_t codePoint = parseHex4();
        if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
            if (pos_ + 2 > text_.size() || text_[pos_] != '\\' ||
                text_[pos_ + 1] != 'u') {
                fail("unpaired high surrogate in unicode escape");
            }
            take();
            take();
            std::uint32_t low = parseHex4();
            if (low < 0xDC00 || low > 0xDFFF) {
                fail("invalid unicode surrogate pair");
            }
            codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
        } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
            fail("unpaired low surrogate in unicode escape");
        }
        appendUtf8(out, codePoint);
    }

    static void appendUtf8(std::string& out, std::uint32_t cp) {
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

    Value parseNumber() {
        std::size_t start = pos_;
        if (peek() == '-') take();
        if (pos_ >= text_.size()) fail("invalid number");
        char c = peek();
        if (c == '0') {
            take();
            if (pos_ < text_.size() && peek() >= '0' && peek() <= '9') {
                fail("leading zeros are not allowed in numbers");
            }
        } else if (c >= '1' && c <= '9') {
            while (pos_ < text_.size() && peek() >= '0' && peek() <= '9') take();
        } else {
            fail("invalid number");
        }
        if (pos_ < text_.size() && peek() == '.') {
            take();
            if (pos_ >= text_.size() || peek() < '0' || peek() > '9') {
                fail("expected digit after decimal point");
            }
            while (pos_ < text_.size() && peek() >= '0' && peek() <= '9') take();
        }
        if (pos_ < text_.size() && (peek() == 'e' || peek() == 'E')) {
            take();
            if (pos_ < text_.size() && (peek() == '+' || peek() == '-')) take();
            if (pos_ >= text_.size() || peek() < '0' || peek() > '9') {
                fail("expected digit in exponent");
            }
            while (pos_ < text_.size() && peek() >= '0' && peek() <= '9') take();
        }
        const char* begin = text_.data() + start;
        const char* end = text_.data() + pos_;
        double value = 0.0;
        auto result = std::from_chars(begin, end, value);
        if (result.ec != std::errc() || result.ptr != end) {
            fail("invalid or out-of-range number");
        }
        if (!std::isfinite(value)) fail("number is not finite");
        return Value(value);
    }
};

const char* typeName(Value::Type type) {
    switch (type) {
        case Value::Type::Null: return "null";
        case Value::Type::Bool: return "boolean";
        case Value::Type::Number: return "number";
        case Value::Type::String: return "string";
        case Value::Type::Array: return "array";
        case Value::Type::Object: return "object";
    }
    return "unknown";
}

[[noreturn]] void typeError(const char* expected, Value::Type actual) {
    throw std::runtime_error(std::string("JSON value is not a ") + expected +
                             " (found " + typeName(actual) + ")");
}

void appendEscapedString(std::string& out, const std::string& value) {
    static constexpr char HEX[] = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char c : value) {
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
                    out += "\\u00";
                    out.push_back(HEX[(c >> 4) & 0xF]);
                    out.push_back(HEX[c & 0xF]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

std::string formatJsonNumber(double value) {
    if (!std::isfinite(value)) return "null";
    if (value == 0.0) return "0";
    char buffer[128];
    const double absValue = std::fabs(value);
    if (std::floor(value) == value && absValue < 1e15) {
        auto result = std::to_chars(buffer, buffer + sizeof(buffer),
                                    static_cast<long long>(value));
        if (result.ec == std::errc()) {
            return std::string(buffer, result.ptr);
        }
    }
    if (absValue >= 1e15 || absValue < 1e-6) {
        auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                    std::chars_format::general, 6);
        if (result.ec == std::errc()) {
            return std::string(buffer, result.ptr);
        }
    }
    auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                std::chars_format::fixed, 6);
    if (result.ec != std::errc()) return "0";
    std::string text(buffer, result.ptr);
    if (text.find('.') != std::string::npos) {
        while (!text.empty() && text.back() == '0') text.pop_back();
        if (!text.empty() && text.back() == '.') text.pop_back();
    }
    if (text == "-0") return "0";
    return text;
}

void appendIndent(std::string& out, int depth) {
    out.append(static_cast<std::size_t>(depth) * 2, ' ');
}

void dumpValue(std::string& out, const Value& value, bool pretty, int depth) {
    switch (value.type()) {
        case Value::Type::Null:
            out += "null";
            return;
        case Value::Type::Bool:
            out += value.asBool() ? "true" : "false";
            return;
        case Value::Type::Number:
            out += formatJsonNumber(value.asNumber());
            return;
        case Value::Type::String:
            appendEscapedString(out, value.asString());
            return;
        case Value::Type::Array: {
            const auto& array = value.asArray();
            if (array.empty()) {
                out += "[]";
                return;
            }
            out.push_back('[');
            for (std::size_t i = 0; i < array.size(); ++i) {
                if (i != 0) out.push_back(',');
                if (pretty) {
                    out.push_back('\n');
                    appendIndent(out, depth + 1);
                }
                dumpValue(out, array[i], pretty, depth + 1);
            }
            if (pretty) {
                out.push_back('\n');
                appendIndent(out, depth);
            }
            out.push_back(']');
            return;
        }
        case Value::Type::Object: {
            const auto& object = value.asObject();
            if (object.empty()) {
                out += "{}";
                return;
            }
            out.push_back('{');
            bool first = true;
            for (const auto& entry : object) {
                if (!first) out.push_back(',');
                first = false;
                if (pretty) {
                    out.push_back('\n');
                    appendIndent(out, depth + 1);
                }
                appendEscapedString(out, entry.first);
                out.push_back(':');
                if (pretty) out.push_back(' ');
                dumpValue(out, entry.second, pretty, depth + 1);
            }
            if (pretty) {
                out.push_back('\n');
                appendIndent(out, depth);
            }
            out.push_back('}');
            return;
        }
    }
}

}  // namespace

ParseError::ParseError(std::string message, std::size_t line, std::size_t column)
    : std::runtime_error(std::move(message)), line(line), column(column) {}

Value::Value() noexcept : data_(nullptr) {}
Value::Value(std::nullptr_t) noexcept : data_(nullptr) {}
Value::Value(bool value) noexcept : data_(value) {}
Value::Value(double value) noexcept : data_(value) {}
Value::Value(int value) noexcept : data_(static_cast<double>(value)) {}
Value::Value(const char* value) : data_(std::string(value == nullptr ? "" : value)) {}
Value::Value(std::string value) : data_(std::move(value)) {}
Value::Value(ArrayType value) : data_(std::move(value)) {}
Value::Value(ObjectType value) : data_(std::move(value)) {}

Value Value::null() { return Value(); }
Value Value::boolean(bool value) { return Value(value); }
Value Value::number(double value) { return Value(value); }
Value Value::string(std::string value) { return Value(std::move(value)); }
Value Value::array(ArrayType value) { return Value(std::move(value)); }
Value Value::object(ObjectType value) { return Value(std::move(value)); }

Value::Type Value::type() const noexcept {
    return static_cast<Type>(data_.index());
}

bool Value::isNull() const noexcept { return std::holds_alternative<std::nullptr_t>(data_); }
bool Value::isBool() const noexcept { return std::holds_alternative<bool>(data_); }
bool Value::isNumber() const noexcept { return std::holds_alternative<double>(data_); }
bool Value::isString() const noexcept { return std::holds_alternative<std::string>(data_); }
bool Value::isArray() const noexcept { return std::holds_alternative<ArrayType>(data_); }
bool Value::isObject() const noexcept { return std::holds_alternative<ObjectType>(data_); }

const std::string& Value::asString() const {
    if (!isString()) typeError("string", type());
    return std::get<std::string>(data_);
}

std::string& Value::asString() {
    if (!isString()) typeError("string", type());
    return std::get<std::string>(data_);
}

double Value::asNumber() const {
    if (!isNumber()) typeError("number", type());
    return std::get<double>(data_);
}

double& Value::asNumber() {
    if (!isNumber()) typeError("number", type());
    return std::get<double>(data_);
}

bool Value::asBool() const {
    if (!isBool()) typeError("boolean", type());
    return std::get<bool>(data_);
}

bool& Value::asBool() {
    if (!isBool()) typeError("boolean", type());
    return std::get<bool>(data_);
}

const Value::ArrayType& Value::asArray() const {
    if (!isArray()) typeError("array", type());
    return std::get<ArrayType>(data_);
}

Value::ArrayType& Value::asArray() {
    if (!isArray()) typeError("array", type());
    return std::get<ArrayType>(data_);
}

const Value::ObjectType& Value::asObject() const {
    if (!isObject()) typeError("object", type());
    return std::get<ObjectType>(data_);
}

Value::ObjectType& Value::asObject() {
    if (!isObject()) typeError("object", type());
    return std::get<ObjectType>(data_);
}

Value* Value::find(std::string_view key) noexcept {
    if (!isObject()) return nullptr;
    auto& object = std::get<ObjectType>(data_);
    auto it = object.find(std::string(key));
    return it == object.end() ? nullptr : &it->second;
}

const Value* Value::find(std::string_view key) const noexcept {
    if (!isObject()) return nullptr;
    const auto& object = std::get<ObjectType>(data_);
    auto it = object.find(std::string(key));
    return it == object.end() ? nullptr : &it->second;
}

bool Value::contains(std::string_view key) const noexcept {
    return find(key) != nullptr;
}

Value& Value::operator[](std::string_view key) {
    if (!isObject()) typeError("object", type());
    return std::get<ObjectType>(data_)[std::string(key)];
}

const Value& Value::operator[](std::string_view key) const {
    const Value* found = find(key);
    if (found == nullptr) {
        throw std::runtime_error("JSON object has no key '" + std::string(key) + "'");
    }
    return *found;
}

const Value& Value::at(std::string_view key) const {
    return (*this)[key];
}

bool Value::erase(std::string_view key) {
    if (!isObject()) return false;
    return std::get<ObjectType>(data_).erase(std::string(key)) > 0;
}

Value& Value::operator[](std::size_t index) {
    if (!isArray()) typeError("array", type());
    return std::get<ArrayType>(data_).at(index);
}

const Value& Value::operator[](std::size_t index) const {
    if (!isArray()) typeError("array", type());
    return std::get<ArrayType>(data_).at(index);
}

std::size_t Value::size() const noexcept {
    if (isArray()) return std::get<ArrayType>(data_).size();
    if (isObject()) return std::get<ObjectType>(data_).size();
    if (isString()) return std::get<std::string>(data_).size();
    return 0;
}

void Value::push(Value value) {
    if (!isArray()) typeError("array", type());
    std::get<ArrayType>(data_).push_back(std::move(value));
}

void Value::set(std::string key, Value value) {
    if (!isObject()) typeError("object", type());
    std::get<ObjectType>(data_).insert_or_assign(std::move(key), std::move(value));
}

std::string Value::dump(bool pretty) const {
    std::string out;
    dumpValue(out, *this, pretty, 0);
    return out;
}

Value parse(std::string_view text) {
    Parser parser(text);
    return parser.parseDocument();
}

bool tryParse(std::string_view text, Value& out, std::string& error) {
    try {
        out = parse(text);
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

std::string dump(const Value& value, bool pretty) {
    return value.dump(pretty);
}

}  // namespace hypr3d::Json
