#pragma once

#include "hypr3d/document.hpp"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace hypr3d::Lang {

struct Expr;
struct MacroDef;

struct Selection {
    std::string kind = "face";  // face, edge, vertex
    std::string object;
    std::set<int> indices;
};

struct Value {
    using List = std::vector<Value>;
    std::variant<std::monostate, bool, double, std::string, List, Selection> data;

    Value() = default;
    Value(bool v) : data(v) {}
    Value(double v) : data(v) {}
    Value(int v) : data(static_cast<double>(v)) {}
    Value(std::string v) : data(std::move(v)) {}
    Value(const char* v) : data(std::string(v)) {}
    Value(List v) : data(std::move(v)) {}
    Value(Selection v) : data(std::move(v)) {}

    bool isNull() const { return std::holds_alternative<std::monostate>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isList() const { return std::holds_alternative<List>(data); }
    bool isSelection() const { return std::holds_alternative<Selection>(data); }
    bool asBool() const { return std::get<bool>(data); }
    double asNumber() const { return std::get<double>(data); }
    const std::string& asString() const { return std::get<std::string>(data); }
    const List& asList() const { return std::get<List>(data); }
    List& asList() { return std::get<List>(data); }
    const Selection& asSelection() const { return std::get<Selection>(data); }
    Selection& asSelection() { return std::get<Selection>(data); }
    std::string typeName() const;
    Json::Value toJson() const;
};

struct Error {
    std::string code = "EVAL_ERROR";
    std::string message;
    bool hasLine = false;
    int line = 0;
    bool hasColumn = false;
    int column = 0;
    std::string expected;
    std::string found;
    std::string suggestion;
    std::string topic;
    Json::Value toJson() const;
};

struct RuntimeState {
    std::map<std::string, Value> globals;
    std::map<std::string, Selection> savedSelections;
    std::map<std::string, std::shared_ptr<MacroDef>> macros;
    std::string currentObject;
    // Optional bridge used by checkpoint/undo/redo/rollback/reset builtins.
    std::function<bool(const std::string& command, const std::string& argument,
                       std::string& error)> history;
};

struct EvalOutcome {
    bool ok = false;
    Value value;
    Error error;
};

EvalOutcome evaluate(const std::string& source, Document& document,
                     RuntimeState& state);

std::vector<std::string> builtinNames();
std::string grammarText();
std::string suggestionsFor(const std::string& name);

}  // namespace hypr3d::Lang
