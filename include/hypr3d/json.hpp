#pragma once

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hypr3d::Json {

class Value;

using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

/// A JSON value supporting null, bool, number, string, array, and object.
class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    using ArrayType = std::vector<Value>;
    using ObjectType = std::map<std::string, Value>;

    Value() noexcept;
    Value(std::nullptr_t) noexcept;
    Value(bool value) noexcept;
    Value(double value) noexcept;
    Value(int value) noexcept;
    Value(const char* value);
    Value(std::string value);
    Value(ArrayType value);
    Value(ObjectType value);

    static Value null();
    static Value boolean(bool value);
    static Value number(double value);
    static Value string(std::string value);
    static Value array(ArrayType value = {});
    static Value object(ObjectType value = {});

    Type type() const noexcept;
    bool isNull() const noexcept;
    bool isBool() const noexcept;
    bool isNumber() const noexcept;
    bool isString() const noexcept;
    bool isArray() const noexcept;
    bool isObject() const noexcept;

    const std::string& asString() const;
    std::string& asString();
    double asNumber() const;
    double& asNumber();
    bool asBool() const;
    bool& asBool();
    const ArrayType& asArray() const;
    ArrayType& asArray();
    const ObjectType& asObject() const;
    ObjectType& asObject();

    Value* find(std::string_view key) noexcept;
    const Value* find(std::string_view key) const noexcept;
    bool contains(std::string_view key) const noexcept;
    Value& operator[](std::string_view key);
    const Value& operator[](std::string_view key) const;
    const Value& at(std::string_view key) const;
    bool erase(std::string_view key);

    Value& operator[](std::size_t index);
    const Value& operator[](std::size_t index) const;

    std::size_t size() const noexcept;
    void push(Value value);
    void set(std::string key, Value value);

    std::string dump(bool pretty = false) const;

private:
    std::variant<std::nullptr_t, bool, double, std::string, ArrayType, ObjectType> data_;
};

/// Error thrown when JSON parsing fails, carrying a 1-based line and column.
struct ParseError : std::runtime_error {
    std::size_t line;
    std::size_t column;

    ParseError(std::string message, std::size_t line, std::size_t column);
};

Value parse(std::string_view text);
bool tryParse(std::string_view text, Value& out, std::string& error);
std::string dump(const Value& value, bool pretty = false);

}  // namespace hypr3d::Json
