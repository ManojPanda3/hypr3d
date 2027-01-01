#include "hypr3d/lang.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hypr3d/util.hpp"
#include "hypr3d/validate.hpp"

namespace hypr3d::Lang {

// ---------------------------------------------------------------------------
// Errors, values, small helpers
// ---------------------------------------------------------------------------

struct Fail {
    std::string code;
    std::string message;
    int line = 0;
    int column = 0;
    bool hasPosition = false;
    std::string expected;
    std::string found;
    std::string suggestion;
    std::string topic;
};

[[noreturn, maybe_unused]] static void raise(const Fail& fail) { throw fail; }

[[noreturn]] static void raise(std::string code, std::string message, int line = 0,
                               int column = 0, std::string expected = "",
                               std::string found = "", std::string suggestion = "",
                               std::string topic = "") {
    Fail fail;
    fail.code = std::move(code);
    fail.message = std::move(message);
    fail.line = line;
    fail.column = column;
    fail.hasPosition = line > 0 || column > 0;
    fail.expected = std::move(expected);
    fail.found = std::move(found);
    fail.suggestion = std::move(suggestion);
    fail.topic = std::move(topic);
    throw fail;
}

std::string Value::typeName() const {
    if (isNull()) return "null";
    if (isBool()) return "bool";
    if (isNumber()) return "number";
    if (isString()) return "string";
    if (isList()) return "list";
    return "selection";
}

static Json::Value selectionToJson(const Selection& s) {
    Json::Value obj = Json::Value::object();
    obj.set("selection", Json::Value::string(s.kind));
    obj.set("object", Json::Value::string(s.object));
    Json::Value arr = Json::Value::array();
    for (int index : s.indices) arr.push(Json::Value::number(static_cast<double>(index)));
    obj.set("indices", arr);
    return obj;
}

Json::Value Value::toJson() const {
    if (isNull()) return Json::Value::null();
    if (isBool()) return Json::Value::boolean(asBool());
    if (isNumber()) return Json::Value::number(asNumber());
    if (isString()) return Json::Value::string(asString());
    if (isList()) {
        Json::Value arr = Json::Value::array();
        for (const Value& item : asList()) arr.push(item.toJson());
        return arr;
    }
    return selectionToJson(asSelection());
}

Json::Value Error::toJson() const {
    Json::Value obj = Json::Value::object();
    obj.set("code", Json::Value::string(code));
    obj.set("message", Json::Value::string(message));
    if (hasLine) obj.set("line", Json::Value::number(static_cast<double>(line)));
    if (hasColumn) obj.set("column", Json::Value::number(static_cast<double>(column)));
    if (!expected.empty()) obj.set("expected", Json::Value::string(expected));
    if (!found.empty()) obj.set("found", Json::Value::string(found));
    if (!suggestion.empty()) obj.set("suggestion", Json::Value::string(suggestion));
    if (!topic.empty()) obj.set("topic", Json::Value::string(topic));
    return obj;
}

static int editDistance(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1);
    std::vector<int> cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
        }
        prev = cur;
    }
    return prev[b.size()];
}

static std::string nearestName(const std::string& name,
                               const std::vector<std::string>& candidates,
                               int maxDistance = 2) {
    std::string best;
    int bestDistance = maxDistance + 1;
    for (const std::string& candidate : candidates) {
        const int distance = editDistance(name, candidate);
        if (distance < bestDistance ||
            (distance == bestDistance && !best.empty() && candidate < best)) {
            best = candidate;
            bestDistance = distance;
        }
    }
    if (bestDistance > maxDistance) return "";
    return best;
}

static bool truthy(const Value& v) {
    if (v.isNull()) return false;
    if (v.isBool()) return v.asBool();
    if (v.isNumber()) return std::fabs(v.asNumber()) > 1e-12;
    if (v.isString()) return !v.asString().empty();
    if (v.isList()) return !v.asList().empty();
    return !v.asSelection().indices.empty();
}

static std::string valueToString(const Value& v) {
    if (v.isNull()) return "null";
    if (v.isBool()) return v.asBool() ? "true" : "false";
    if (v.isNumber()) {
        std::ostringstream out;
        out << v.asNumber();
        return out.str();
    }
    if (v.isString()) return v.asString();
    if (v.isList()) {
        std::string result = "[";
        bool first = true;
        for (const Value& item : v.asList()) {
            if (!first) result += ", ";
            first = false;
            if (item.isString()) result += "\"" + item.asString() + "\"";
            else result += valueToString(item);
        }
        return result + "]";
    }
    return v.asSelection().kind;
}

// ---------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------

enum class TokKind {
    End,
    Newline,
    Indent,
    Dedent,
    Number,
    String,
    Ident,
    LParen,
    RParen,
    LBracket,
    RBracket,
    LBrace,
    RBrace,
    Comma,
    Colon,
    Dot,
    Pipe,
    Amp,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Eq,
    EqEq,
    BangEq,
    Lt,
    Lte,
    Gt,
    Gte,
    Bang,
    Arrow,
};

struct Token {
    TokKind kind = TokKind::End;
    std::string text;
    double number = 0.0;
    int line = 1;
    int column = 1;
};

struct Lexer {
    const std::string& source;
    std::size_t pos = 0;
    int line = 1;
    int column = 1;
    bool lineStart = true;
    int nesting = 0;
    std::vector<int> indents{0};
    bool started = false;

    explicit Lexer(const std::string& src) : source(src) {}

    char peek(std::size_t offset = 0) const {
        if (pos + offset >= source.size()) return '\0';
        return source[pos + offset];
    }
    char advance() {
        const char c = peek();
        if (c == '\0') return c;
        ++pos;
        if (c == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
        return c;
    }
    [[noreturn]] void fail(const std::string& message, int l, int c,
                           const std::string& found = "") {
        raise("LEX_ERROR", message, l, c, "", found);
    }

    std::vector<Token> tokenize() {
        std::vector<Token> tokens;
        while (true) {
            if (lineStart) {
                int indent = 0;
                while (peek() == ' ' || peek() == '\t' || peek() == '\r') {
                    if (peek() == '\t') indent += 4;
                    else if (peek() == ' ') ++indent;
                    advance();
                }
                if (peek() == '#') {
                    while (peek() != '\0' && peek() != '\n') advance();
                    continue;
                }
                if (peek() == '\n' || peek() == '\0') {
                    if (peek() == '\0') break;
                    const int sl = line, sc = column;
                    advance();
                    tokens.push_back({TokKind::Newline, "\\n", 0, sl, sc});
                    continue;
                }
                if (nesting == 0) {
                    if (!started) {
                        indents.back() = indent;
                        started = true;
                    }
                    if (indent > indents.back()) {
                        indents.push_back(indent);
                        tokens.push_back({TokKind::Indent, "<indent>", 0, line, column});
                    } else {
                        while (indent < indents.back()) {
                            indents.pop_back();
                            tokens.push_back({TokKind::Dedent, "<dedent>", 0, line, column});
                        }
                    }
                }
                lineStart = false;
            }
            const char c = peek();
            if (c == '\0') break;
            if (c == ' ' || c == '\t' || c == '\r') {
                advance();
                continue;
            }
            if (c == '#') {
                while (peek() != '\0' && peek() != '\n') advance();
                continue;
            }
            const int startLine = line;
            const int startCol = column;
            if (c == '\n') {
                advance();
                tokens.push_back({TokKind::Newline, "\\n", 0, startLine, startCol});
                if (nesting == 0) lineStart = true;
                continue;
            }
            if (c == '"' || c == '\'') {
                const char quote = advance();
                std::string value;
                bool closed = false;
                while (peek() != '\0') {
                    char ch = advance();
                    if (ch == quote) {
                        closed = true;
                        break;
                    }
                    if (ch == '\n') {
                        fail("unterminated string literal", startLine, startCol);
                    }
                    if (ch == '\\') {
                        const char esc = advance();
                        switch (esc) {
                            case 'n': value.push_back('\n'); break;
                            case 't': value.push_back('\t'); break;
                            case 'r': value.push_back('\r'); break;
                            case '\\': value.push_back('\\'); break;
                            case '"': value.push_back('"'); break;
                            case '\'': value.push_back('\''); break;
                            default:
                                fail(std::string("unknown escape \\") + esc, line, column,
                                     std::string("\\") + esc);
                        }
                    } else {
                        value.push_back(ch);
                    }
                }
                if (!closed) fail("unterminated string literal", startLine, startCol);
                tokens.push_back({TokKind::String, value, 0, startLine, startCol});
                continue;
            }
            if (std::isdigit(static_cast<unsigned char>(c)) ||
                (c == '.' && std::isdigit(static_cast<unsigned char>(peek(1))))) {
                const std::size_t start = pos;
                while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
                if (peek() == '.' && peek(1) != '.') {
                    advance();
                    while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
                }
                if (peek() == 'e' || peek() == 'E') {
                    advance();
                    if (peek() == '+' || peek() == '-') advance();
                    if (!std::isdigit(static_cast<unsigned char>(peek()))) {
                        fail("malformed number exponent", startLine, startCol);
                    }
                    while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
                }
                const std::string text = source.substr(start, pos - start);
                double number = 0.0;
                try {
                    number = std::stod(text);
                } catch (const std::exception&) {
                    fail("invalid number literal", startLine, startCol, text);
                }
                tokens.push_back({TokKind::Number, text, number, startLine, startCol});
                continue;
            }
            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                const std::size_t start = pos;
                while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
                    advance();
                }
                tokens.push_back({TokKind::Ident, source.substr(start, pos - start), 0,
                                  startLine, startCol});
                continue;
            }
            advance();
            auto push = [&](TokKind kind, const std::string& text) {
                tokens.push_back({kind, text, 0, startLine, startCol});
            };
            switch (c) {
                case '(': ++nesting; push(TokKind::LParen, "("); break;
                case ')': nesting = std::max(0, nesting - 1); push(TokKind::RParen, ")"); break;
                case '[': ++nesting; push(TokKind::LBracket, "["); break;
                case ']': nesting = std::max(0, nesting - 1); push(TokKind::RBracket, "]"); break;
                case '{': ++nesting; push(TokKind::LBrace, "{"); break;
                case '}': nesting = std::max(0, nesting - 1); push(TokKind::RBrace, "}"); break;
                case ',': push(TokKind::Comma, ","); break;
                case ':': push(TokKind::Colon, ":"); break;
                case '.': push(TokKind::Dot, "."); break;
                case '|':
                    if (peek() == '|') {
                        advance();
                        push(TokKind::Pipe, "||");
                    } else {
                        push(TokKind::Pipe, "|");
                    }
                    break;
                case '&':
                    if (peek() == '&') {
                        advance();
                        push(TokKind::Amp, "&&");
                    } else {
                        push(TokKind::Amp, "&");
                    }
                    break;
                case '+': push(TokKind::Plus, "+"); break;
                case '-': push(TokKind::Minus, "-"); break;
                case '*': push(TokKind::Star, "*"); break;
                case '/': push(TokKind::Slash, "/"); break;
                case '%': push(TokKind::Percent, "%"); break;
                case '=':
                    if (peek() == '=') {
                        advance();
                        push(TokKind::EqEq, "==");
                    } else if (peek() == '>') {
                        advance();
                        push(TokKind::Arrow, "=>");
                    } else {
                        push(TokKind::Eq, "=");
                    }
                    break;
                case '!':
                    if (peek() == '=') {
                        advance();
                        push(TokKind::BangEq, "!=");
                    } else {
                        push(TokKind::Bang, "!");
                    }
                    break;
                case '<':
                    if (peek() == '=') {
                        advance();
                        push(TokKind::Lte, "<=");
                    } else {
                        push(TokKind::Lt, "<");
                    }
                    break;
                case '>':
                    if (peek() == '=') {
                        advance();
                        push(TokKind::Gte, ">=");
                    } else {
                        push(TokKind::Gt, ">");
                    }
                    break;
                default:
                    fail(std::string("unexpected character '") + c + "'", startLine,
                         startCol, std::string(1, c));
            }
        }
        while (indents.size() > 1) {
            indents.pop_back();
            tokens.push_back({TokKind::Dedent, "<dedent>", 0, line, column});
        }
        tokens.push_back({TokKind::End, "", 0, line, column});
        return tokens;
    }
};

// ---------------------------------------------------------------------------
// AST and parser
// ---------------------------------------------------------------------------

struct Expr;
using ExprPtr = std::shared_ptr<Expr>;

struct Arg {
    std::string name;  // empty for positional
    ExprPtr value;
};

struct Expr {
    enum class Kind {
        Number,
        String,
        Bool,
        Identifier,
        List,
        Comprehension,
        Unary,
        Binary,
        Call,
        Index,
        Conditional,
    };
    Kind kind = Kind::Number;
    int line = 0;
    int column = 0;
    double number = 0.0;
    bool boolean = false;
    std::string text;
    std::vector<ExprPtr> items;
    std::vector<Arg> args;
    ExprPtr a;
    ExprPtr b;
    ExprPtr c;
};

struct Param {
    std::string name;
    ExprPtr defaultValue;
};

struct Stmt {
    enum class Kind { Expression, Assign, Def, For };
    Kind kind = Kind::Expression;
    int line = 0;
    int column = 0;
    std::string name;
    std::vector<Param> params;
    ExprPtr expr;
    std::vector<Stmt> body;
};

struct MacroDef {
    std::vector<Param> params;
    ExprPtr body;
    std::vector<Stmt> blockBody;
    int line = 0;
    int column = 0;
};

struct Parser {
    std::vector<Token> tokens;
    std::size_t index = 0;

    explicit Parser(std::vector<Token> toks) : tokens(std::move(toks)) {}

    const Token& cur() const { return tokens[index]; }
    const Token& look(std::size_t offset) const {
        const std::size_t at = std::min(index + offset, tokens.size() - 1);
        return tokens[at];
    }
    bool at(TokKind kind) const { return cur().kind == kind; }
    bool atIdent(const std::string& text) const {
        return cur().kind == TokKind::Ident && cur().text == text;
    }
    const Token& advance() {
        const Token& tok = tokens[index];
        if (index + 1 < tokens.size()) ++index;
        return tok;
    }
    bool match(TokKind kind) {
        if (!at(kind)) return false;
        advance();
        return true;
    }
    bool matchIdent(const std::string& text) {
        if (!atIdent(text)) return false;
        advance();
        return true;
    }
    const Token& expect(TokKind kind, const std::string& description) {
        if (!at(kind)) parseFail("expected " + description, description, cur().text);
        return advance();
    }
    void skipNewlines() {
        while (at(TokKind::Newline)) advance();
    }
    void skipSeparators() {
        while (at(TokKind::Newline)) advance();
        while (match(TokKind::Colon)) {}
    }
    [[noreturn]] void parseFail(const std::string& message, const std::string& expected,
                                const std::string& found) {
        const Token& tok = cur();
        raise("PARSE_ERROR", message, tok.line, tok.column, expected, found);
    }

    std::vector<Stmt> parseProgram() {
        std::vector<Stmt> statements;
        while (true) {
            while (at(TokKind::Newline)) advance();
            if (at(TokKind::End)) break;
            Stmt stmt = parseStatement();
            const bool block = stmt.kind == Stmt::Kind::For ||
                               (stmt.kind == Stmt::Kind::Def && !stmt.body.empty());
            statements.push_back(std::move(stmt));
            if (at(TokKind::Newline)) {
                while (at(TokKind::Newline)) advance();
            } else if (!at(TokKind::End) && !block) {
                parseFail("expected newline or end of input after statement",
                          "newline", cur().text);
            }
        }
        return statements;
    }

    Stmt parseStatement() {
        Stmt stmt;
        stmt.line = cur().line;
        stmt.column = cur().column;
        if (atIdent("def") && look(1).kind == TokKind::Ident) {
            advance();
            stmt.kind = Stmt::Kind::Def;
            stmt.name = expect(TokKind::Ident, "macro name").text;
            expect(TokKind::LParen, "'(' after macro name");
            skipNewlines();
            if (!at(TokKind::RParen)) {
                while (true) {
                    skipNewlines();
                    Token paramName = expect(TokKind::Ident, "parameter name");
                    Param param;
                    param.name = paramName.text;
                    if (match(TokKind::Eq)) {
                        param.defaultValue = parseExpr();
                    }
                    stmt.params.push_back(std::move(param));
                    skipNewlines();
                    if (!match(TokKind::Comma)) break;
                    skipNewlines();
                    if (at(TokKind::RParen)) break;
                }
            }
            expect(TokKind::RParen, "')' after parameters");
            if (match(TokKind::Colon)) {
                stmt.body = parseBlock();
                return stmt;
            }
            if (!match(TokKind::Eq) && !match(TokKind::Arrow)) {
                parseFail("expected '=' or '=>' before macro body", "=", cur().text);
            }
            stmt.expr = parseExpr();
            return stmt;
        }
        if (atIdent("for")) {
            advance();
            stmt.kind = Stmt::Kind::For;
            stmt.name = expect(TokKind::Ident, "loop variable name").text;
            if (!matchIdent("in")) {
                parseFail("expected 'in' after loop variable", "in", cur().text);
            }
            stmt.expr = parseExpr();
            if (!match(TokKind::Colon)) {
                parseFail("expected ':' after for header", ":", cur().text);
            }
            stmt.body = parseBlock();
            return stmt;
        }
        if (at(TokKind::Ident) && look(1).kind == TokKind::Eq) {
            stmt.kind = Stmt::Kind::Assign;
            stmt.name = advance().text;
            advance();  // '='
            stmt.expr = parseExpr();
            return stmt;
        }
        stmt.kind = Stmt::Kind::Expression;
        stmt.expr = parseExpr();
        return stmt;
    }

    std::vector<Stmt> parseBlock() {
        while (at(TokKind::Newline)) advance();
        expect(TokKind::Indent, "indented block");
        std::vector<Stmt> statements;
        while (true) {
            while (at(TokKind::Newline)) advance();
            if (at(TokKind::Dedent)) {
                advance();
                break;
            }
            if (at(TokKind::End)) break;
            Stmt stmt = parseStatement();
            const bool block = stmt.kind == Stmt::Kind::For ||
                               (stmt.kind == Stmt::Kind::Def && !stmt.body.empty());
            statements.push_back(std::move(stmt));
            if (at(TokKind::Newline)) {
                while (at(TokKind::Newline)) advance();
            } else if (!at(TokKind::Dedent) && !at(TokKind::End) && !block) {
                parseFail("expected newline or dedent after statement", "newline",
                          cur().text);
            }
        }
        return statements;
    }

    ExprPtr makeExpr(Expr::Kind kind, int line, int column) {
        auto e = std::make_shared<Expr>();
        e->kind = kind;
        e->line = line;
        e->column = column;
        return e;
    }

    ExprPtr parseExpr() {
        if (atIdent("if")) {
            const Token start = advance();
            ExprPtr cond = parsePipe();
            if (!match(TokKind::Colon)) {
                if (!matchIdent("then")) {
                    parseFail("expected 'then' after if condition", "then", cur().text);
                }
            }
            ExprPtr yes = parseExpr();
            if (!match(TokKind::Colon)) {
                if (!matchIdent("else")) {
                    parseFail("expected 'else' after then branch", "else", cur().text);
                }
            }
            ExprPtr no = parseExpr();
            auto node = makeExpr(Expr::Kind::Conditional, start.line, start.column);
            node->a = cond;
            node->b = yes;
            node->c = no;
            return node;
        }
        ExprPtr value = parsePipe();
        if (atIdent("if")) {
            const Token start = advance();
            ExprPtr cond = parsePipe();
            if (!match(TokKind::Colon)) {
                if (!matchIdent("else")) {
                    parseFail("expected 'else' in conditional expression", "else",
                              cur().text);
                }
            }
            ExprPtr no = parseExpr();
            auto node = makeExpr(Expr::Kind::Conditional, start.line, start.column);
            node->a = cond;
            node->b = value;
            node->c = no;
            return node;
        }
        return value;
    }

    ExprPtr makeBinary(const std::string& op, ExprPtr left, ExprPtr right, int line,
                       int column) {
        auto node = makeExpr(Expr::Kind::Binary, line, column);
        node->text = op;
        node->a = std::move(left);
        node->b = std::move(right);
        return node;
    }

    ExprPtr parsePipe() {
        ExprPtr left = parseOr();
        while (at(TokKind::Pipe) && cur().text == "|") {
            const Token op = advance();
            ExprPtr right = parseOr();
            left = makeBinary("|", left, right, op.line, op.column);
        }
        return left;
    }
    ExprPtr parseOr() {
        ExprPtr left = parseAnd();
        while ((at(TokKind::Pipe) && cur().text == "||") || atIdent("or")) {
            const Token op = advance();
            ExprPtr right = parseAnd();
            left = makeBinary("or", left, right, op.line, op.column);
        }
        return left;
    }
    ExprPtr parseAnd() {
        ExprPtr left = parseComparison();
        while ((at(TokKind::Amp) && cur().text == "&&") || atIdent("and")) {
            const Token op = advance();
            ExprPtr right = parseComparison();
            left = makeBinary("and", left, right, op.line, op.column);
        }
        return left;
    }
    ExprPtr parseComparison() {
        ExprPtr left = parseAdditive();
        while (true) {
            std::string op;
            if (at(TokKind::EqEq)) op = "==";
            else if (at(TokKind::BangEq)) op = "!=";
            else if (at(TokKind::Lt)) op = "<";
            else if (at(TokKind::Lte)) op = "<=";
            else if (at(TokKind::Gt)) op = ">";
            else if (at(TokKind::Gte)) op = ">=";
            else break;
            const Token tok = advance();
            ExprPtr right = parseAdditive();
            left = makeBinary(op, left, right, tok.line, tok.column);
        }
        return left;
    }
    ExprPtr parseAdditive() {
        ExprPtr left = parseMultiplicative();
        while (at(TokKind::Plus) || at(TokKind::Minus)) {
            const Token op = advance();
            ExprPtr right = parseMultiplicative();
            left = makeBinary(op.text, left, right, op.line, op.column);
        }
        return left;
    }
    ExprPtr parseMultiplicative() {
        ExprPtr left = parseAmp();
        while (at(TokKind::Star) || at(TokKind::Slash) || at(TokKind::Percent)) {
            const Token op = advance();
            ExprPtr right = parseAmp();
            left = makeBinary(op.text, left, right, op.line, op.column);
        }
        return left;
    }
    ExprPtr parseAmp() {
        ExprPtr left = parseUnary();
        while (at(TokKind::Amp) && cur().text == "&") {
            const Token op = advance();
            ExprPtr right = parseUnary();
            left = makeBinary("&", left, right, op.line, op.column);
        }
        return left;
    }
    ExprPtr parseUnary() {
        if (at(TokKind::Minus) || at(TokKind::Bang) || atIdent("not")) {
            const Token op = advance();
            ExprPtr operand = parseUnary();
            auto node = makeExpr(Expr::Kind::Unary, op.line, op.column);
            node->text = op.text == "not" ? "!" : op.text;
            node->a = std::move(operand);
            return node;
        }
        return parsePostfix();
    }
    ExprPtr parsePostfix() {
        ExprPtr value = parsePrimary();
        while (at(TokKind::LBracket)) {
            const Token start = advance();
            ExprPtr index = parseExpr();
            expect(TokKind::RBracket, "']' after index");
            auto node = makeExpr(Expr::Kind::Index, start.line, start.column);
            node->a = value;
            node->b = index;
            value = node;
        }
        return value;
    }
    ExprPtr parsePrimary() {
        const Token tok = cur();
        if (tok.kind == TokKind::Number) {
            advance();
            auto node = makeExpr(Expr::Kind::Number, tok.line, tok.column);
            node->number = tok.number;
            node->text = tok.text;
            return node;
        }
        if (tok.kind == TokKind::String) {
            advance();
            auto node = makeExpr(Expr::Kind::String, tok.line, tok.column);
            node->text = tok.text;
            return node;
        }
        if (tok.kind == TokKind::Ident) {
            if (tok.text == "true" || tok.text == "false") {
                advance();
                auto node = makeExpr(Expr::Kind::Bool, tok.line, tok.column);
                node->boolean = tok.text == "true";
                return node;
            }
            if (tok.text == "if") return parseExpr();
            advance();
            if (at(TokKind::LParen)) {
                advance();
                auto node = makeExpr(Expr::Kind::Call, tok.line, tok.column);
                node->text = tok.text;
                skipNewlines();
                if (!at(TokKind::RParen)) {
                    while (true) {
                        skipNewlines();
                        if (at(TokKind::Ident) && look(1).kind == TokKind::Eq) {
                            Arg arg;
                            arg.name = advance().text;
                            advance();
                            arg.value = parseExpr();
                            node->args.push_back(std::move(arg));
                        } else {
                            Arg arg;
                            arg.value = parseExpr();
                            node->args.push_back(std::move(arg));
                        }
                        skipNewlines();
                        if (!match(TokKind::Comma)) break;
                        skipNewlines();
                        if (at(TokKind::RParen)) break;
                    }
                }
                expect(TokKind::RParen, "')' after arguments");
                return node;
            }
            auto node = makeExpr(Expr::Kind::Identifier, tok.line, tok.column);
            node->text = tok.text;
            return node;
        }
        if (tok.kind == TokKind::LParen) {
            advance();
            ExprPtr inner = parseExpr();
            expect(TokKind::RParen, "')'");
            return inner;
        }
        if (tok.kind == TokKind::LBracket) {
            advance();
            skipNewlines();
            if (match(TokKind::RBracket)) {
                return makeExpr(Expr::Kind::List, tok.line, tok.column);
            }
            ExprPtr first = parseExpr();
            skipNewlines();
            if (atIdent("for")) {
                advance();
                Token var = expect(TokKind::Ident, "loop variable name");
                if (!matchIdent("in")) {
                    parseFail("expected 'in' in comprehension", "in", cur().text);
                }
                ExprPtr iterable = parsePipe();
                skipNewlines();
                ExprPtr condition;
                if (atIdent("if")) {
                    advance();
                    condition = parsePipe();
                }
                expect(TokKind::RBracket, "']' after comprehension");
                auto node = makeExpr(Expr::Kind::Comprehension, tok.line, tok.column);
                node->text = var.text;
                node->a = iterable;
                node->b = first;
                node->c = condition;
                return node;
            }
            auto node = makeExpr(Expr::Kind::List, tok.line, tok.column);
            node->items.push_back(first);
            while (true) {
                skipNewlines();
                if (!match(TokKind::Comma)) break;
                skipNewlines();
                if (at(TokKind::RBracket)) break;
                node->items.push_back(parseExpr());
            }
            expect(TokKind::RBracket, "']' after list");
            return node;
        }
        parseFail("unexpected token '" + (tok.text.empty() ? "end of input" : tok.text) +
                      "'",
                  "expression", tok.text);
    }
};

// ---------------------------------------------------------------------------
// Argument helpers shared by builtins
// ---------------------------------------------------------------------------

struct CallArgs {
    std::vector<Value> pos;
    std::map<std::string, Value> kw;
    int line = 0;
    int column = 0;
};

[[maybe_unused]] static const char* kMaxListItems = nullptr;
constexpr std::size_t kListLimit = 10000;
constexpr int kStatementLimit = 10000;
constexpr int kMacroDepthLimit = 32;
constexpr double kTimeLimitSeconds = 10.0;
constexpr std::size_t kMeshFaceLimit = 500000;

[[maybe_unused]] static std::string typeList() { return "number|string|bool|list|selection"; }

static const Value* findKw(const CallArgs& args, const std::string& name) {
    auto it = args.kw.find(name);
    if (it == args.kw.end()) return nullptr;
    return &it->second;
}

static bool hasKw(const CallArgs& args, const std::string& name) {
    return args.kw.count(name) != 0;
}

static void rejectUnknownKw(const CallArgs& args, const std::string& builtin,
                            const std::vector<std::string>& allowed) {
    for (const auto& [key, value] : args.kw) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), key) != allowed.end()) continue;
        const std::string suggestion = nearestName(key, allowed);
        raise("ARGUMENT_ERROR", "unknown keyword argument '" + key + "' for " + builtin,
              args.line, args.column, "", key, suggestion);
    }
}

[[maybe_unused]] static const Value& requireValue(const Value* value, const CallArgs& args,
                                 const std::string& builtin, const std::string& name) {
    if (value == nullptr) {
        raise("ARGUMENT_ERROR", builtin + " requires argument '" + name + "'",
              args.line, args.column, name, "missing");
    }
    return *value;
}

static double requireNumber(const Value& value, const CallArgs& args,
                            const std::string& name) {
    if (!value.isNumber()) {
        raise("ARGUMENT_ERROR", name + " must be a number, got " + value.typeName(),
              args.line, args.column, "number", value.typeName());
    }
    return value.asNumber();
}

static std::string requireString(const Value& value, const CallArgs& args,
                                 const std::string& name) {
    if (!value.isString()) {
        raise("ARGUMENT_ERROR", name + " must be a string, got " + value.typeName(),
              args.line, args.column, "string", value.typeName());
    }
    return value.asString();
}

static double kwNumber(const CallArgs& args, const std::string& key, double fallback,
                       bool* present = nullptr) {
    if (const Value* value = findKw(args, key)) {
        if (present) *present = true;
        return requireNumber(*value, args, key);
    }
    if (present) *present = false;
    return fallback;
}

static std::string kwString(const CallArgs& args, const std::string& key,
                            const std::string& fallback, bool* present = nullptr) {
    if (const Value* value = findKw(args, key)) {
        if (present) *present = true;
        return requireString(*value, args, key);
    }
    if (present) *present = false;
    return fallback;
}

[[maybe_unused]] static bool kwBool(const CallArgs& args, const std::string& key, bool fallback,
                   bool* present = nullptr) {
    if (const Value* value = findKw(args, key)) {
        if (present) *present = true;
        if (!value->isBool()) {
            raise("ARGUMENT_ERROR", key + " must be a bool, got " + value->typeName(),
                  args.line, args.column, "bool", value->typeName());
        }
        return value->asBool();
    }
    if (present) *present = false;
    return fallback;
}

static std::string foundSnippet(const Value& v) {
    if (v.isString()) return "\"" + v.asString() + "\"";
    if (v.isNumber()) {
        std::ostringstream out;
        out << v.asNumber();
        return out.str();
    }
    return v.typeName();
}

// Forward declaration for mutual recursion between expressions and builtins.
struct EvalContext {
    Document& doc;
    RuntimeState& state;
    std::vector<std::map<std::string, Value>> scopes;
    std::string currentObject;
    Selection currentSelection;
    int statements = 0;
    int macroDepth = 0;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    EvalContext(Document& d, RuntimeState& s) : doc(d), state(s) {}
};

static const std::vector<std::string>& allBuiltinNames();
static Value evalExpr(const Expr& expr, EvalContext& ctx);
static Value callBuiltin(const std::string& name, CallArgs args, EvalContext& ctx);
static Value callMacro(const MacroDef& macro, CallArgs args, EvalContext& ctx);
static Value evalStmt(const Stmt& stmt, EvalContext& ctx);

static void tick(EvalContext& ctx, int line, int column) {
    ++ctx.statements;
    if (ctx.statements > kStatementLimit) {
        raise("LIMIT_EXCEEDED",
              "script exceeded the " + std::to_string(kStatementLimit) +
                  " statement limit",
              line, column);
    }
    if ((ctx.statements & 63) == 0) {
        const auto elapsed = std::chrono::duration<double>(
                                 std::chrono::steady_clock::now() - ctx.started)
                                 .count();
        if (elapsed > kTimeLimitSeconds) {
            raise("LIMIT_EXCEEDED",
                  "script exceeded the " + std::to_string(static_cast<int>(kTimeLimitSeconds)) +
                      "s time limit",
                  line, column);
        }
    }
}

static Value makeSelection(const std::string& kind, const std::string& object,
                           std::set<int> indices) {
    Selection s;
    s.kind = kind;
    s.object = object;
    s.indices = std::move(indices);
    return Value(std::move(s));
}

// ---------------------------------------------------------------------------
// Expression evaluation
// ---------------------------------------------------------------------------

static bool lookupVariable(const std::string& name, EvalContext& ctx, Value& out) {
    for (auto it = ctx.scopes.rbegin(); it != ctx.scopes.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) {
            out = found->second;
            return true;
        }
    }
    auto global = ctx.state.globals.find(name);
    if (global != ctx.state.globals.end()) {
        out = global->second;
        return true;
    }
    auto saved = ctx.state.savedSelections.find(name);
    if (saved != ctx.state.savedSelections.end()) {
        out = Value(saved->second);
        return true;
    }
    return false;
}

[[maybe_unused]] static void assignVariable(const std::string& name, const Value& value, EvalContext& ctx) {
    if (!ctx.scopes.empty() || (!name.empty() && name[0] == '_')) {
        if (ctx.scopes.empty()) ctx.scopes.emplace_back();
        ctx.scopes.back()[name] = value;
        return;
    }
    ctx.state.globals[name] = value;
}

static bool tryCoerceSelection(const Value& value, EvalContext& ctx, Selection& out) {
    if (value.isSelection()) {
        out = value.asSelection();
        return true;
    }
    if (value.isString()) {
        auto found = ctx.state.savedSelections.find(value.asString());
        if (found != ctx.state.savedSelections.end()) {
            out = found->second;
            return true;
        }
    }
    return false;
}

static Selection requireSelection(const Value& value, EvalContext& ctx, CallArgs& args,
                                  const std::string& role) {
    Selection sel;
    if (tryCoerceSelection(value, ctx, sel)) return sel;
    std::string suggestion;
    if (value.isString()) {
        std::vector<std::string> names;
        for (const auto& [name, saved] : ctx.state.savedSelections) {
            (void)saved;
            names.push_back(name);
        }
        suggestion = nearestName(value.asString(), names);
    }
    raise("ARGUMENT_ERROR",
          role + " must be a selection (or a saved selection name), got " +
              value.typeName() + (value.isString() ? " \"" + value.asString() + "\"" : ""),
          args.line, args.column, "selection", foundSnippet(value), suggestion);
}

static bool valuesEqual(const Value& a, const Value& b) {
    if (a.data.index() != b.data.index()) {
        if (a.isNumber() && b.isNumber()) return a.asNumber() == b.asNumber();
        return false;
    }
    if (a.isNull()) return true;
    if (a.isBool()) return a.asBool() == b.asBool();
    if (a.isNumber()) return a.asNumber() == b.asNumber();
    if (a.isString()) return a.asString() == b.asString();
    if (a.isSelection()) {
        const auto& x = a.asSelection();
        const auto& y = b.asSelection();
        return x.kind == y.kind && x.object == y.object && x.indices == y.indices;
    }
    const auto& x = a.asList();
    const auto& y = b.asList();
    if (x.size() != y.size()) return false;
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (!valuesEqual(x[i], y[i])) return false;
    }
    return true;
}

static Value combineSelections(const std::string& op, const Selection& a,
                               const Selection& b, const CallArgs& args) {
    if (a.kind != b.kind || a.object != b.object) {
        raise("ARGUMENT_ERROR",
              "cannot combine selections of different kinds or objects with '" + op + "'",
              args.line, args.column);
    }
    Selection result;
    result.kind = a.kind;
    result.object = a.object;
    if (op == "|") {
        result.indices.insert(a.indices.begin(), a.indices.end());
        result.indices.insert(b.indices.begin(), b.indices.end());
    } else if (op == "&") {
        for (int index : a.indices) {
            if (b.indices.count(index) != 0) result.indices.insert(index);
        }
    } else {
        for (int index : a.indices) {
            if (b.indices.count(index) == 0) result.indices.insert(index);
        }
    }
    return Value(std::move(result));
}

static Value evalCall(const Expr& expr, EvalContext& ctx, const Value* injected = nullptr) {
    CallArgs args;
    args.line = expr.line;
    args.column = expr.column;
    if (injected != nullptr) args.pos.push_back(*injected);
    for (const Arg& arg : expr.args) {
        Value value = evalExpr(*arg.value, ctx);
        if (arg.name.empty()) {
            args.pos.push_back(std::move(value));
        } else {
            if (args.kw.count(arg.name) != 0) {
                raise("PARSE_ERROR", "duplicate keyword argument '" + arg.name + "'",
                      expr.line, expr.column, "", arg.name);
            }
            args.kw[arg.name] = std::move(value);
        }
    }
    tick(ctx, expr.line, expr.column);

    auto macroIt = ctx.state.macros.find(expr.text);
    if (macroIt != ctx.state.macros.end() && macroIt->second) {
        return callMacro(*macroIt->second, std::move(args), ctx);
    }
    const auto& builtins = allBuiltinNames();
    if (std::find(builtins.begin(), builtins.end(), expr.text) != builtins.end()) {
        return callBuiltin(expr.text, std::move(args), ctx);
    }
    std::vector<std::string> candidates = builtins;
    for (const auto& [name, macro] : ctx.state.macros) {
        (void)macro;
        candidates.push_back(name);
    }
    std::vector<std::string> knownKeywords;
    for (const auto& [name, value] : ctx.state.globals) {
        (void)value;
        if (!name.empty() && name[0] != '_') candidates.push_back(name);
    }
    const std::string suggestion = nearestName(expr.text, candidates, 3);
    raise("UNKNOWN_OPERATION",
          "no operation or macro named '" + expr.text + "'",
          expr.line, expr.column, "operation", expr.text, suggestion);
}

static Value evalExpr(const Expr& expr, EvalContext& ctx) {
    switch (expr.kind) {
        case Expr::Kind::Number:
            return Value(expr.number);
        case Expr::Kind::String:
            return Value(expr.text);
        case Expr::Kind::Bool:
            return Value(expr.boolean);
        case Expr::Kind::Identifier: {
            Value value;
            if (lookupVariable(expr.text, ctx, value)) return value;
            if (expr.text == "pi" || expr.text == "PI") {
                return Value(std::numbers::pi);
            }
            if (ctx.doc.objects.count(expr.text) != 0) return Value(expr.text);
            std::vector<std::string> candidates = allBuiltinNames();
            for (const auto& [name, macro] : ctx.state.macros) {
                (void)macro;
                candidates.push_back(name);
            }
            for (const auto& [name, value] : ctx.state.globals) {
                (void)value;
                if (!name.empty() && name[0] != '_') candidates.push_back(name);
            }
            const std::string suggestion = nearestName(expr.text, candidates, 3);
            raise("UNDEFINED_NAME", "unknown variable '" + expr.text + "'", expr.line,
                  expr.column, "variable", expr.text, suggestion);
        }
        case Expr::Kind::List: {
            if (expr.items.size() > kListLimit) {
                raise("LIMIT_EXCEEDED", "list literal exceeds item limit", expr.line,
                      expr.column);
            }
            Value::List items;
            items.reserve(expr.items.size());
            for (const ExprPtr& item : expr.items) items.push_back(evalExpr(*item, ctx));
            return Value(std::move(items));
        }
        case Expr::Kind::Comprehension: {
            Value iterable = evalExpr(*expr.a, ctx);
            Value::List result;
            auto iterate = [&](const Value& item) {
                if (result.size() >= kListLimit) {
                    raise("LIMIT_EXCEEDED", "list comprehension exceeds item limit",
                          expr.line, expr.column);
                }
                ctx.scopes.emplace_back();
                ctx.scopes.back()[expr.text] = item;
                tick(ctx, expr.line, expr.column);
                bool keep = true;
                if (expr.c) keep = truthy(evalExpr(*expr.c, ctx));
                if (keep) result.push_back(evalExpr(*expr.b, ctx));
                ctx.scopes.pop_back();
            };
            if (iterable.isList()) {
                for (const Value& item : iterable.asList()) iterate(item);
            } else if (iterable.isSelection()) {
                for (int index : iterable.asSelection().indices) iterate(Value(index));
            } else {
                raise("ARGUMENT_ERROR",
                      "comprehension expects a list, got " + iterable.typeName(),
                      expr.line, expr.column, "list", iterable.typeName());
            }
            return Value(std::move(result));
        }
        case Expr::Kind::Unary: {
            Value operand = evalExpr(*expr.a, ctx);
            if (expr.text == "-") {
                if (!operand.isNumber()) {
                    raise("ARGUMENT_ERROR", "unary '-' expects a number, got " +
                                                operand.typeName(),
                          expr.line, expr.column, "number", operand.typeName());
                }
                return Value(-operand.asNumber());
            }
            return Value(!truthy(operand));
        }
        case Expr::Kind::Binary: {
            if (expr.text == "|" && expr.b->kind == Expr::Kind::Call) {
                Value left = evalExpr(*expr.a, ctx);
                return evalCall(*expr.b, ctx, &left);
            }
            if (expr.text == "and" || expr.text == "or") {
                Value left = evalExpr(*expr.a, ctx);
                if (expr.text == "and") {
                    if (!truthy(left)) return Value(false);
                    return Value(truthy(evalExpr(*expr.b, ctx)));
                }
                if (truthy(left)) return Value(true);
                return Value(truthy(evalExpr(*expr.b, ctx)));
            }
            Value left = evalExpr(*expr.a, ctx);
            Value right = evalExpr(*expr.b, ctx);
            const std::string& op = expr.text;
            CallArgs pos;
            pos.line = expr.line;
            pos.column = expr.column;
            if (op == "==") return Value(valuesEqual(left, right));
            if (op == "!=") return Value(!valuesEqual(left, right));
            if (op == "<" || op == "<=" || op == ">" || op == ">=") {
                if (left.isNumber() && right.isNumber()) {
                    const double a = left.asNumber();
                    const double b = right.asNumber();
                    if (op == "<") return Value(a < b);
                    if (op == "<=") return Value(a <= b);
                    if (op == ">") return Value(a > b);
                    return Value(a >= b);
                }
                if (left.isString() && right.isString()) {
                    const std::string& a = left.asString();
                    const std::string& b = right.asString();
                    if (op == "<") return Value(a < b);
                    if (op == "<=") return Value(a <= b);
                    if (op == ">") return Value(a > b);
                    return Value(a >= b);
                }
                raise("ARGUMENT_ERROR",
                      "cannot compare " + left.typeName() + " with " + right.typeName(),
                      expr.line, expr.column);
            }
            Selection sa;
            Selection sb;
            const bool selA = tryCoerceSelection(left, ctx, sa);
            const bool selB = tryCoerceSelection(right, ctx, sb);
            if ((op == "|" || op == "&" || op == "-") && selA && selB) {
                return combineSelections(op, sa, sb, pos);
            }
            if (op == "+") {
                if (left.isNumber() && right.isNumber()) {
                    return Value(left.asNumber() + right.asNumber());
                }
                if (left.isString() && right.isString()) {
                    return Value(left.asString() + right.asString());
                }
                if (left.isList() && right.isList()) {
                    Value::List list = left.asList();
                    for (const Value& item : right.asList()) list.push_back(item);
                    if (list.size() > kListLimit) {
                        raise("LIMIT_EXCEEDED", "list exceeds item limit", expr.line,
                              expr.column);
                    }
                    return Value(std::move(list));
                }
                raise("ARGUMENT_ERROR",
                      "operator '+' cannot combine " + left.typeName() + " and " +
                          right.typeName(),
                      expr.line, expr.column);
            }
            if (op == "-") {
                if (left.isNumber() && right.isNumber()) {
                    return Value(left.asNumber() - right.asNumber());
                }
                if (left.isList() && right.isList()) {
                    Value::List list;
                    for (const Value& item : left.asList()) {
                        bool found = false;
                        for (const Value& other : right.asList()) {
                            if (valuesEqual(item, other)) found = true;
                        }
                        if (!found) list.push_back(item);
                    }
                    return Value(std::move(list));
                }
                raise("ARGUMENT_ERROR",
                      "operator '-' cannot combine " + left.typeName() + " and " +
                          right.typeName(),
                      expr.line, expr.column);
            }
            if (op == "*") {
                if (left.isNumber() && right.isNumber()) {
                    return Value(left.asNumber() * right.asNumber());
                }
                raise("ARGUMENT_ERROR",
                      "operator '*' expects numbers, got " + left.typeName() + " and " +
                          right.typeName(),
                      expr.line, expr.column);
            }
            if (op == "/") {
                if (left.isNumber() && right.isNumber()) {
                    if (std::fabs(right.asNumber()) <= 1e-15) {
                        raise("ARGUMENT_ERROR", "division by zero", expr.line, expr.column);
                    }
                    return Value(left.asNumber() / right.asNumber());
                }
                raise("ARGUMENT_ERROR",
                      "operator '/' expects numbers, got " + left.typeName() + " and " +
                          right.typeName(),
                      expr.line, expr.column);
            }
            if (op == "%") {
                if (left.isNumber() && right.isNumber()) {
                    if (std::fabs(right.asNumber()) <= 1e-15) {
                        raise("ARGUMENT_ERROR", "modulo by zero", expr.line, expr.column);
                    }
                    return Value(std::fmod(left.asNumber(), right.asNumber()));
                }
                raise("ARGUMENT_ERROR",
                      "operator '%' expects numbers, got " + left.typeName() + " and " +
                          right.typeName(),
                      expr.line, expr.column);
            }
            if (op == "&") {
                raise("ARGUMENT_ERROR",
                      "operator '&' expects two selections or saved selection names",
                      expr.line, expr.column);
            }
            raise("EVAL_ERROR", "unsupported operator '" + op + "'", expr.line, expr.column);
        }
        case Expr::Kind::Call:
            return evalCall(expr, ctx);
        case Expr::Kind::Index: {
            Value target = evalExpr(*expr.a, ctx);
            Value indexValue = evalExpr(*expr.b, ctx);
            if (!indexValue.isNumber()) {
                raise("ARGUMENT_ERROR", "index must be a number, got " +
                                            indexValue.typeName(),
                      expr.line, expr.column, "number", indexValue.typeName());
            }
            int index = static_cast<int>(std::lround(indexValue.asNumber()));
            if (target.isList()) {
                const auto& list = target.asList();
                if (index < 0) index += static_cast<int>(list.size());
                if (index < 0 || static_cast<std::size_t>(index) >= list.size()) {
                    raise("ARGUMENT_ERROR", "list index out of range", expr.line,
                          expr.column);
                }
                return list[static_cast<std::size_t>(index)];
            }
            if (target.isString()) {
                const std::string& text = target.asString();
                if (index < 0) index += static_cast<int>(text.size());
                if (index < 0 || static_cast<std::size_t>(index) >= text.size()) {
                    raise("ARGUMENT_ERROR", "string index out of range", expr.line,
                          expr.column);
                }
                return Value(std::string(1, text[static_cast<std::size_t>(index)]));
            }
            raise("ARGUMENT_ERROR", "cannot index " + target.typeName(), expr.line,
                  expr.column, "list|string", target.typeName());
        }
        case Expr::Kind::Conditional: {
            if (truthy(evalExpr(*expr.a, ctx))) return evalExpr(*expr.b, ctx);
            return evalExpr(*expr.c, ctx);
        }
    }
    raise("EVAL_ERROR", "invalid expression node");
}

static Value callMacro(const MacroDef& macro, CallArgs args, EvalContext& ctx) {
    if (ctx.macroDepth >= kMacroDepthLimit) {
        raise("LIMIT_EXCEEDED", "macro recursion limit exceeded", args.line,
              args.column);
    }
    ctx.scopes.emplace_back();
    ++ctx.macroDepth;
    std::vector<bool> bound(macro.params.size(), false);
    for (std::size_t i = 0; i < macro.params.size(); ++i) {
        const Param& param = macro.params[i];
        auto keyword = args.kw.find(param.name);
        if (i < args.pos.size()) {
            ctx.scopes.back()[param.name] = args.pos[i];
            bound[i] = true;
            if (keyword != args.kw.end()) {
                ctx.scopes.pop_back();
                --ctx.macroDepth;
                raise("ARGUMENT_ERROR",
                      "argument '" + param.name + "' given both positionally and by name",
                      args.line, args.column);
            }
        } else if (keyword != args.kw.end()) {
            ctx.scopes.back()[param.name] = keyword->second;
            bound[i] = true;
        } else if (param.defaultValue) {
            ctx.scopes.back()[param.name] = evalExpr(*param.defaultValue, ctx);
            bound[i] = true;
        } else {
            ctx.scopes.pop_back();
            --ctx.macroDepth;
            raise("ARGUMENT_ERROR", "missing required macro argument '" + param.name + "'",
                  args.line, args.column, param.name, "missing");
        }
    }
    if (args.pos.size() > macro.params.size()) {
        ctx.scopes.pop_back();
        --ctx.macroDepth;
        raise("ARGUMENT_ERROR", "too many positional arguments for macro, got " +
                                    std::to_string(args.pos.size()) + " expected at most " +
                                    std::to_string(macro.params.size()),
              args.line, args.column);
    }
    for (const auto& [key, value] : args.kw) {
        (void)value;
        bool matched = false;
        for (const Param& param : macro.params) {
            if (param.name == key) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            std::vector<std::string> names;
            for (const Param& param : macro.params) names.push_back(param.name);
            const std::string suggestion = nearestName(key, names);
            ctx.scopes.pop_back();
            --ctx.macroDepth;
            raise("ARGUMENT_ERROR", "unknown keyword argument '" + key + "' for macro",
                  args.line, args.column, "", key, suggestion);
        }
    }
    Value result = true;
    if (!macro.blockBody.empty()) {
        for (const Stmt& statement : macro.blockBody) result = evalStmt(statement, ctx);
    } else {
        result = evalExpr(*macro.body, ctx);
    }
    ctx.scopes.pop_back();
    --ctx.macroDepth;
    return result;
}

static Value evalStmt(const Stmt& statement, EvalContext& ctx) {
    if (statement.kind == Stmt::Kind::Def) {
        auto macro = std::make_shared<MacroDef>();
        macro->params = statement.params;
        macro->body = statement.expr;
        macro->blockBody = statement.body;
        macro->line = statement.line;
        macro->column = statement.column;
        ctx.state.macros[statement.name] = std::move(macro);
        return Value(statement.name);
    }
    if (statement.kind == Stmt::Kind::Assign) {
        Value value = evalExpr(*statement.expr, ctx);
        if (statement.name == "_") return value;
        if (!statement.name.empty() && statement.name[0] == '_') {
            if (ctx.scopes.empty()) ctx.scopes.emplace_back();
            ctx.scopes.back()[statement.name] = value;
        } else {
            ctx.state.globals[statement.name] = value;
        }
        return value;
    }
    if (statement.kind == Stmt::Kind::For) {
        Value iterable = evalExpr(*statement.expr, ctx);
        auto iterate = [&](const Value& item) -> Value {
            ctx.scopes.emplace_back();
            ctx.scopes.back()[statement.name] = item;
            tick(ctx, statement.line, statement.column);
            Value last = true;
            for (const Stmt& child : statement.body) last = evalStmt(child, ctx);
            ctx.scopes.pop_back();
            return last;
        };
        Value last = true;
        if (iterable.isList()) {
            for (const Value& item : iterable.asList()) last = iterate(item);
        } else if (iterable.isSelection()) {
            const Selection sel = iterable.asSelection();
            for (int index : sel.indices) last = iterate(Value(static_cast<double>(index)));
        } else {
            raise("ARGUMENT_ERROR", "for loop expects a list, got " + iterable.typeName(),
                  statement.line, statement.column, "list", iterable.typeName());
        }
        return last;
    }
    return evalExpr(*statement.expr, ctx);
}

// ---------------------------------------------------------------------------
// Document / mesh builtin helpers
// ---------------------------------------------------------------------------

static std::vector<std::string> objectNames(const Document& doc) {
    std::vector<std::string> names;
    for (const auto& [name, object] : doc.objects) {
        (void)object;
        names.push_back(name);
    }
    return names;
}

static std::string resolveObjectKey(const Document& doc, std::string key) {
    if (key.rfind("$", 0) == 0) key = key.substr(1);
    if (doc.objects.count(key) != 0) return key;
    const std::size_t slash = key.find('/');
    if (slash != std::string::npos) {
        const std::string suffix = key.substr(slash + 1);
        if (doc.objects.count(suffix) != 0) return suffix;
    }
    return key;
}

static SceneObject& requireObject(Document& doc, const std::string& name, int line,
                                  int column, std::string_view what = "object") {
    const std::string key = resolveObjectKey(doc, name);
    auto found = doc.objects.find(key);
    if (found == doc.objects.end()) {
        const std::string suggestion = nearestName(key, objectNames(doc));
        raise("NOT_FOUND", std::string(what) + " '" + name + "' does not exist", line, column,
              "existing object name", name, suggestion, "object");
    }
    return found->second;
}

static std::string uniqueObjectName(const Document& doc, const std::string& requested,
                                    const std::string& fallback) {
    std::string base = requested.empty() ? fallback : requested;
    if (doc.objects.count(base) == 0) return base;
    for (int i = 2; i < 100000; ++i) {
        const std::string candidate = base + "_" + std::to_string(i);
        if (doc.objects.count(candidate) == 0) return candidate;
    }
    return base;
}

static std::string consumeTarget(CallArgs& args, EvalContext& ctx,
                                 const std::string& builtin) {
    if (const Value* target = findKw(args, "target")) {
        const std::string name = requireString(*target, args, "target");
        const std::string resolved = requireObject(ctx.doc, name, args.line, args.column).name;
        ctx.currentObject = resolved;
        ctx.state.currentObject = resolved;
        return resolved;
    }
    if (!args.pos.empty() && args.pos[0].isString()) {
        const std::string candidate = args.pos[0].asString();
        const std::string resolved = resolveObjectKey(ctx.doc, candidate);
        if (ctx.doc.objects.count(resolved) != 0) {
            args.pos.erase(args.pos.begin());
            ctx.currentObject = resolved;
            ctx.state.currentObject = resolved;
            return resolved;
        }
        if (ctx.currentObject.empty() ||
            ctx.doc.objects.count(ctx.currentObject) == 0) {
            requireObject(ctx.doc, candidate, args.line, args.column);
        }
    }
    if (ctx.currentObject.empty() ||
        ctx.doc.objects.count(ctx.currentObject) == 0) {
        raise("ARGUMENT_ERROR",
              builtin + " requires a target object (create one or pass target=\"name\")",
              args.line, args.column, "object name");
    }
    return ctx.currentObject;
}

static std::string setCurrentObject(EvalContext& ctx, const std::string& name) {
    ctx.currentObject = name;
    ctx.state.currentObject = name;
    return name;
}

static Vec3 parseVec3Value(const Value& value, CallArgs& args, const std::string& name) {
    if (value.isNumber()) return {value.asNumber(), value.asNumber(), value.asNumber()};
    if (!value.isList()) {
        raise("ARGUMENT_ERROR", name + " must be a list of 2 or 3 numbers, got " +
                                    value.typeName(),
              args.line, args.column, "vec3 list", value.typeName());
    }
    const auto& list = value.asList();
    if (list.size() != 2 && list.size() != 3) {
        raise("ARGUMENT_ERROR", name + " must have 2 or 3 components, got " +
                                    std::to_string(list.size()),
              args.line, args.column, "vec2/vec3");
    }
    for (const Value& item : list) {
        if (!item.isNumber()) {
            raise("ARGUMENT_ERROR", name + " components must be numbers, got " +
                                        item.typeName(),
                  args.line, args.column, "number", item.typeName());
        }
    }
    return {list[0].asNumber(), list[1].asNumber(),
            list.size() == 3 ? list[2].asNumber() : 0.0};
}

static Vec2 parseVec2Value(const Value& value, CallArgs& args, const std::string& name) {
    if (value.isNumber()) return {value.asNumber(), value.asNumber()};
    if (!value.isList() || (value.asList().size() != 2 && value.asList().size() != 1)) {
        raise("ARGUMENT_ERROR", name + " must be a list of 2 numbers, got " +
                                    value.typeName(),
              args.line, args.column, "vec2 list", value.typeName());
    }
    const auto& list = value.asList();
    if (!list[0].isNumber() || (list.size() == 2 && !list[1].isNumber())) {
        raise("ARGUMENT_ERROR", name + " components must be numbers", args.line,
              args.column, "number");
    }
    return {list[0].asNumber(), list.size() == 2 ? list[1].asNumber() : list[0].asNumber()};
}

[[maybe_unused]] static Vec3 parseVec3Arg(const CallArgs& args, std::size_t positional,
                         const std::string& name, const Vec3& fallback, bool required,
                         bool* present = nullptr) {
    if (const Value* kw = findKw(args, name)) {
        if (present) *present = true;
        CallArgs local = args;
        return parseVec3Value(*kw, local, name);
    }
    if (positional < args.pos.size()) {
        if (present) *present = true;
        CallArgs local = args;
        return parseVec3Value(args.pos[positional], local, name);
    }
    if (present) *present = false;
    if (required) {
        raise("ARGUMENT_ERROR", "missing required argument '" + name + "'", args.line,
              args.column, name, "missing");
    }
    return fallback;
}

static char parseAxis(const std::string& text, CallArgs& args, const std::string& name) {
    if (text == "x" || text == "X") return 'x';
    if (text == "y" || text == "Y") return 'y';
    if (text == "z" || text == "Z") return 'z';
    // Accept axis terms such as "+x" and "-x" as direction hints.
    if (text == "+x") return 'x';
    if (text == "+y") return 'y';
    if (text == "+z") return 'z';
    if (text == "-x" || text == "-y" || text == "-z") return static_cast<char>(text[1]);
    raise("ARGUMENT_ERROR", name + " must be one of x, y, z, got '" + text + "'",
          args.line, args.column, "x|y|z", text, nearestName(text, {"x", "y", "z"}));
}

[[maybe_unused]] static double parseAxisSign(const std::string& text, CallArgs& args) {
    (void)args;
    if (text == "-x" || text == "-y" || text == "-z") return -1.0;
    return 1.0;
}

static Vec3 parseColorValue(const Value& value, CallArgs& args, const std::string& name) {
    if (value.isString()) {
        bool ok = false;
        const Vec3 color = MeshKernel::parseColorHex(value.asString(), &ok);
        if (!ok) {
            raise("ARGUMENT_ERROR", name + " is not a valid hex color: '" +
                                        value.asString() + "'",
                  args.line, args.column, "#rrggbb", value.asString());
        }
        return color;
    }
    if (value.isList()) return parseVec3Value(value, args, name);
    raise("ARGUMENT_ERROR", name + " must be a hex string or RGB list, got " +
                                value.typeName(),
          args.line, args.column, "#rrggbb or [r,g,b]", value.typeName());
}

static MeshKernel::Material ensureMaterial(Document& doc, const std::string& name) {
    auto found = doc.materials.find(name);
    if (found == doc.materials.end()) {
        MeshKernel::Material material;
        material.name = name;
        auto inserted = doc.materials.emplace(name, material);
        found = inserted.first;
    }
    return found->second;
}

static int ensureMeshMaterial(MeshKernel::Mesh& mesh,
                              const MeshKernel::Material& material) {
    for (std::size_t i = 0; i < mesh.materials.size(); ++i) {
        if (mesh.materials[i].name == material.name) {
            mesh.materials[i] = material;
            return static_cast<int>(i);
        }
    }
    mesh.materials.push_back(material);
    return static_cast<int>(mesh.materials.size()) - 1;
}

static void assignMaterialToFaces(Document& doc, MeshKernel::Mesh& mesh,
                                  const std::string& materialName,
                                  const std::set<int>* faceFilter, CallArgs& args) {
    const MeshKernel::Material material = ensureMaterial(doc, materialName);
    const int slot = ensureMeshMaterial(mesh, material);
    std::vector<int> faces;
    if (faceFilter != nullptr) {
        for (int index : *faceFilter) {
            if (index < 0 || static_cast<std::size_t>(index) >= mesh.faces.size()) {
                raise("ARGUMENT_ERROR", "face index " + std::to_string(index) +
                                            " is out of range",
                      args.line, args.column);
            }
            faces.push_back(index);
        }
    } else {
        faces.reserve(mesh.faces.size());
        for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
            faces.push_back(static_cast<int>(i));
        }
    }
    MeshKernel::assignMaterial(mesh, faces, slot);
}

static void checkMeshLimit(const MeshKernel::Mesh& mesh, CallArgs& args) {
    if (mesh.faces.size() > kMeshFaceLimit) {
        raise("LIMIT_EXCEEDED",
              "mesh exceeds the " + std::to_string(kMeshFaceLimit) + " face limit",
              args.line, args.column);
    }
}

static Value finishPrimitive(EvalContext& ctx, CallArgs& args, const std::string& kind,
                             MeshKernel::Mesh mesh) {
    (void)kind;
    checkMeshLimit(mesh, args);
    const std::string requested = kwString(args, "name", "");
    const std::string name = uniqueObjectName(ctx.doc, requested, kind);
    if (const Value* at = findKw(args, "at")) {
        const Vec3 offset = parseVec3Value(*at, args, "at");
        MeshKernel::moveMesh(mesh, offset);
    }
    if (const Value* z0 = findKw(args, "z0")) {
        if (z0->isBool()) {
            if (z0->asBool()) MeshKernel::alignZ0(mesh);
        } else if (z0->isNumber()) {
            MeshKernel::alignMesh(mesh, 'z', "min", z0->asNumber());
        } else {
            raise("ARGUMENT_ERROR", "z0 must be a bool or number, got " + z0->typeName(),
                  args.line, args.column, "bool|number", z0->typeName());
        }
    }
    if (const Value* material = findKw(args, "material")) {
        const std::string materialName = requireString(*material, args, "material");
        if (materialName.empty()) {
            raise("ARGUMENT_ERROR", "material name cannot be empty", args.line,
                  args.column);
        }
        const MeshKernel::Material mat = ensureMaterial(ctx.doc, materialName);
        int slot = -1;
        if (mesh.materials.size() == 1 && mesh.materials[0].name == "default") {
            mesh.materials[0] = mat;
            slot = 0;
        } else {
            slot = ensureMeshMaterial(mesh, mat);
        }
        std::vector<int> all;
        for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
            all.push_back(static_cast<int>(i));
        }
        MeshKernel::assignMaterial(mesh, all, slot);
    }
    SceneObject object;
    object.name = name;
    object.mesh = std::move(mesh);
    ctx.doc.objects[name] = std::move(object);
    setCurrentObject(ctx, name);
    return Value(name);
}

static int intArg(const CallArgs& args, std::size_t positional, const std::string& key,
                  int fallback, bool required, const std::string& builtin) {
    const Value* value = findKw(args, key);
    if (value == nullptr && positional < args.pos.size()) value = &args.pos[positional];
    (void)builtin;
    if (value == nullptr) {
        if (required) {
            raise("ARGUMENT_ERROR", "missing required argument '" + key + "'", args.line,
                  args.column, key, "missing");
        }
        return fallback;
    }
    if (!value->isNumber()) {
        raise("ARGUMENT_ERROR", key + " must be a number, got " + value->typeName(),
              args.line, args.column, "number", value->typeName());
    }
    return static_cast<int>(std::lround(value->asNumber()));
}

static double doubleArg(const CallArgs& args, std::size_t positional,
                        const std::string& key, double fallback, bool required) {
    const Value* value = findKw(args, key);
    if (value == nullptr && positional < args.pos.size()) value = &args.pos[positional];
    if (value == nullptr) {
        if (required) {
            raise("ARGUMENT_ERROR", "missing required argument '" + key + "'", args.line,
                  args.column, key, "missing");
        }
        return fallback;
    }
    return requireNumber(*value, args, key);
}

static bool boolArg(const CallArgs& args, std::size_t positional, const std::string& key,
                    bool fallback) {
    const Value* value = findKw(args, key);
    if (value == nullptr && positional < args.pos.size()) value = &args.pos[positional];
    if (value == nullptr) return fallback;
    if (!value->isBool()) {
        raise("ARGUMENT_ERROR", key + " must be a bool, got " + value->typeName(),
              args.line, args.column, "bool", value->typeName());
    }
    return value->asBool();
}

static std::string stringArg(const CallArgs& args, std::size_t positional,
                             const std::string& key, const std::string& fallback,
                             bool required) {
    const Value* value = findKw(args, key);
    if (value == nullptr && positional < args.pos.size()) value = &args.pos[positional];
    if (value == nullptr) {
        if (required) {
            raise("ARGUMENT_ERROR", "missing required argument '" + key + "'", args.line,
                  args.column, key, "missing");
        }
        return fallback;
    }
    return requireString(*value, args, key);
}

[[maybe_unused]] static Selection selectionFromArg(const Value& value, EvalContext& ctx, CallArgs& args,
                                  const std::string& role) {
    return requireSelection(value, ctx, args, role);
}

[[maybe_unused]] static const Value* takeSelectionArg(CallArgs& args, EvalContext& ctx,
                                     const std::string& builtin, Selection& sel,
                                     bool required) {
    (void)builtin;
    if (const Value* kw = findKw(args, "selection")) {
        sel = requireSelection(*kw, ctx, args, "selection");
        return kw;
    }
    if (!args.pos.empty() &&
        (args.pos[0].isSelection() ||
         (args.pos[0].isString() &&
          ctx.state.savedSelections.count(args.pos[0].asString()) != 0))) {
        sel = requireSelection(args.pos[0], ctx, args, "selection");
        args.pos.erase(args.pos.begin());
        return args.pos.empty() ? nullptr : &args.pos[0];
    }
    if (required) {
        raise("ARGUMENT_ERROR", builtin + " requires a selection", args.line,
              args.column, "selection", "missing");
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Primitive builtins
// ---------------------------------------------------------------------------

static bool numberAlias(const CallArgs& args,
                        std::initializer_list<const char*> keys, double& out) {
    for (const char* key : keys) {
        if (const Value* v = findKw(args, key)) {
            out = requireNumber(*v, args, key);
            return true;
        }
    }
    return false;
}

static bool boolAlias(const CallArgs& args, std::initializer_list<const char*> keys,
                      bool& out) {
    for (const char* key : keys) {
        if (const Value* v = findKw(args, key)) {
            if (!v->isBool()) {
                raise("ARGUMENT_ERROR", std::string(key) + " must be a bool, got " +
                                            v->typeName(),
                      args.line, args.column, "bool", v->typeName());
            }
            out = v->asBool();
            return true;
        }
    }
    return false;
}

static bool tryCore(const std::string& name, CallArgs& args, EvalContext& ctx,
                    Value& out) {
    if (name == "range") {
        rejectUnknownKw(args, name, {"start", "stop", "step"});
        double a = 0.0, b = 0.0, step = 1.0;
        if (args.pos.size() >= 2) {
            a = requireNumber(args.pos[0], args, "start");
            b = requireNumber(args.pos[1], args, "stop");
        } else if (hasKw(args, "start") || hasKw(args, "stop")) {
            a = doubleArg(args, 0, "start", 0.0, false);
            b = doubleArg(args, 1, "stop", 0.0, false);
        } else if (!args.pos.empty()) {
            b = requireNumber(args.pos[0], args, "stop");
        } else {
            raise("ARGUMENT_ERROR", "range requires a stop value", args.line,
                  args.column, "number", "missing");
        }
        if (args.pos.size() >= 3) step = requireNumber(args.pos[2], args, "step");
        step = doubleArg(args, 2, "step", step, false);
        if (step == 0.0) {
            raise("ARGUMENT_ERROR", "range step cannot be zero", args.line,
                  args.column, "non-zero number", "0");
        }
        Value::List result;
        if (step > 0) {
            for (double x = a; x < b; x += step) {
                if (result.size() >= kListLimit) {
                    raise("LIMIT_EXCEEDED", "range exceeds list item limit", args.line,
                          args.column);
                }
                result.emplace_back(x);
            }
        } else {
            for (double x = a; x > b; x += step) {
                if (result.size() >= kListLimit) {
                    raise("LIMIT_EXCEEDED", "range exceeds list item limit", args.line,
                          args.column);
                }
                result.emplace_back(x);
            }
        }
        out = Value(std::move(result));
        return true;
    }
    if (name == "len") {
        rejectUnknownKw(args, name, {});
        if (args.pos.size() != 1) {
            raise("ARGUMENT_ERROR", "len expects one argument", args.line,
                  args.column, "value", std::to_string(args.pos.size()));
        }
        const Value& v = args.pos[0];
        if (v.isList()) out = Value(static_cast<double>(v.asList().size()));
        else if (v.isString()) out = Value(static_cast<double>(v.asString().size()));
        else if (v.isSelection()) out = Value(static_cast<double>(v.asSelection().indices.size()));
        else raise("ARGUMENT_ERROR", "len expects a list, string, or selection", args.line,
                   args.column, "list|string|selection", v.typeName());
        return true;
    }
    if (name == "expect") {
        rejectUnknownKw(args, name, {"condition", "message"});
        const Value* cond = findKw(args, "condition");
        if (cond == nullptr && !args.pos.empty()) cond = &args.pos[0];
        if (cond == nullptr) {
            raise("ARGUMENT_ERROR", "expect requires a condition", args.line,
                  args.column, "bool", "missing");
        }
        const bool ok = truthy(*cond);
        if (!ok) {
            std::string message = "expectation failed";
            if (const Value* m = findKw(args, "message")) {
                if (m->isString()) message = m->asString();
            } else if (args.pos.size() > 1 && args.pos[1].isString()) {
                message = args.pos[1].asString();
            }
            raise("ASSERTION_FAILED", message, args.line, args.column, "truthy value",
                  "false");
        }
        out = Value(true);
        return true;
    }
    if (name == "units") {
        rejectUnknownKw(args, name, {"unit"});
        std::string unit = stringArg(args, 0, "unit", "", true);
        if (unit != "mm" && unit != "cm" && unit != "m" && unit != "in" && unit != "ft") {
            raise("ARGUMENT_ERROR", "unknown unit '" + unit + "'", args.line,
                  args.column, "mm|cm|m|in|ft", unit);
        }
        ctx.doc.unit = unit;
        ctx.doc.unit_scale = unitScaleFactor(unit);
        out = Value(unit);
        return true;
    }
    if (name == "profile") {
        rejectUnknownKw(args, name, {"profile", "name"});
        std::string value = stringArg(args, 0, "profile", "", false);
        if (value.empty()) value = stringArg(args, 0, "name", "", false);
        const std::vector<std::string> profiles = {"prop", "vehicle", "building", "kit",
                                                    "cad"};
        if (std::find(profiles.begin(), profiles.end(), value) == profiles.end()) {
            raise("ARGUMENT_ERROR", "unknown profile '" + value + "'", args.line,
                  args.column, "prop|vehicle|building|kit|cad", value);
        }
        ctx.doc.profile = value;
        out = Value(value);
        return true;
    }
    if (name == "cad") {
        rejectUnknownKw(args, name, {"on", "enabled", "watertight", "strict"});
        if (args.pos.size() > 1) {
            raise("ARGUMENT_ERROR", "cad expects at most one positional boolean",
                  args.line, args.column, "bool", std::to_string(args.pos.size()));
        }
        bool on = true;
        if (!args.pos.empty()) {
            if (!args.pos[0].isBool()) {
                raise("ARGUMENT_ERROR", "cad 'on' must be a bool, got " +
                                            args.pos[0].typeName(),
                      args.line, args.column, "bool", args.pos[0].typeName());
            }
            on = args.pos[0].asBool();
        }
        boolAlias(args, {"on", "enabled"}, on);
        bool watertight = true;
        bool strict = true;
        boolAlias(args, {"watertight"}, watertight);
        boolAlias(args, {"strict"}, strict);
        if (!on) {
            if (ctx.doc.profile == "cad") ctx.doc.profile = "prop";
            ctx.doc.overrides.erase("watertight");
            ctx.doc.overrides.erase("strict");
            out = Value(false);
            return true;
        }
        ctx.doc.profile = "cad";
        ctx.doc.overrides.set("watertight", Json::Value::boolean(watertight));
        ctx.doc.overrides.set("strict", Json::Value::boolean(strict));
        out = Value(true);
        return true;
    }
    if (name == "intent") {
        rejectUnknownKw(args, name, {"target", "intent", "value"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string value = stringArg(args, 0, "intent", "", false);
        if (value.empty()) value = stringArg(args, 0, "value", "", false);
        if (value.empty()) {
            raise("ARGUMENT_ERROR", "intent requires a value such as \"seated\"",
                  args.line, args.column, "seated", "missing");
        }
        object.tags.insert("intent:" + value);
        out = Value(target);
        return true;
    }
    return false;
}

static bool tryPrimitive(const std::string& name, CallArgs& args, EvalContext& ctx,
                         Value& out) {
    const bool isPrimitive =
        name == "box" || name == "plane" || name == "circle" || name == "polygon" ||
        name == "cylinder" || name == "cone" || name == "loft" ||
        name == "revolve" || name == "sweep" || name == "sphere" ||
        name == "icosphere" || name == "torus";
    if (isPrimitive && !args.pos.empty() && args.pos[0].isString()) {
        if (args.kw.find("name") == args.kw.end()) args.kw["name"] = args.pos[0];
        args.pos.erase(args.pos.begin());
    }
    const std::vector<std::string> common = {"name", "material", "at", "z0"};
    if (name == "box") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "width", "depth", "height",
                         "w", "d", "h", "segments", "segments_x", "segments_y",
                         "segments_z", "sx", "sy", "sz"});
        double width = 1.0, depth = 1.0, height = 1.0;
        if (!numberAlias(args, {"width", "w"}, width) && args.pos.size() > 0)
            width = requireNumber(args.pos[0], args, "width");
        if (!numberAlias(args, {"depth", "d"}, depth) && args.pos.size() > 1)
            depth = requireNumber(args.pos[1], args, "depth");
        if (!numberAlias(args, {"height", "h"}, height) && args.pos.size() > 2)
            height = requireNumber(args.pos[2], args, "height");
        int sx = 1, sy = 1, sz = 1;
        if (const Value* seg = findKw(args, "segments")) {
            if (seg->isList()) {
                const auto& list = seg->asList();
                if (!list.empty() && list[0].isNumber()) sx = static_cast<int>(std::lround(list[0].asNumber()));
                if (list.size() > 1 && list[1].isNumber()) sy = static_cast<int>(std::lround(list[1].asNumber()));
                if (list.size() > 2 && list[2].isNumber()) sz = static_cast<int>(std::lround(list[2].asNumber()));
            } else if (seg->isNumber()) {
                const int s = static_cast<int>(std::lround(seg->asNumber()));
                sx = sy = sz = s;
            } else {
                raise("ARGUMENT_ERROR", "segments must be a number or list", args.line,
                      args.column);
            }
        }
        double alias = 0.0;
        if (numberAlias(args, {"segments_x", "sx"}, alias)) sx = static_cast<int>(std::lround(alias));
        if (numberAlias(args, {"segments_y", "sy"}, alias)) sy = static_cast<int>(std::lround(alias));
        if (numberAlias(args, {"segments_z", "sz"}, alias)) sz = static_cast<int>(std::lround(alias));
        out = finishPrimitive(ctx, args, "box",
                              MeshKernel::makeBox(width, depth, height, sx, sy, sz));
        return true;
    }
    if (name == "plane") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "width", "depth", "w", "d",
                         "segments", "segments_x", "segments_y", "sx", "sy"});
        double width = 1.0, depth = 1.0;
        if (!numberAlias(args, {"width", "w"}, width) && args.pos.size() > 0)
            width = requireNumber(args.pos[0], args, "width");
        if (!numberAlias(args, {"depth", "d"}, depth) && args.pos.size() > 1)
            depth = requireNumber(args.pos[1], args, "depth");
        int sx = 1, sy = 1;
        if (const Value* seg = findKw(args, "segments")) {
            if (seg->isNumber()) {
                sx = sy = static_cast<int>(std::lround(seg->asNumber()));
            } else if (seg->isList() && seg->asList().size() >= 2) {
                sx = static_cast<int>(std::lround(seg->asList()[0].asNumber()));
                sy = static_cast<int>(std::lround(seg->asList()[1].asNumber()));
            }
        }
        double alias = 0.0;
        if (numberAlias(args, {"segments_x", "sx"}, alias)) sx = static_cast<int>(std::lround(alias));
        if (numberAlias(args, {"segments_y", "sy"}, alias)) sy = static_cast<int>(std::lround(alias));
        out = finishPrimitive(ctx, args, "plane",
                              MeshKernel::makePlane(width, depth, sx, sy));
        return true;
    }
    if (name == "circle" || name == "polygon") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "radius", "r", "sides",
                         "filled", "segments"});
        double radius = 1.0, sides = 24.0;
        if (!numberAlias(args, {"radius", "r"}, radius) && args.pos.size() > 0)
            radius = requireNumber(args.pos[0], args, "radius");
        if (args.pos.size() > 1) sides = requireNumber(args.pos[1], args, "sides");
        numberAlias(args, {"sides", "segments"}, sides);
        bool filled = true;
        boolAlias(args, {"filled"}, filled);
        out = finishPrimitive(ctx, args, name,
                              MeshKernel::makePolygon(
                                  std::max(3, static_cast<int>(std::lround(sides))),
                                  radius, filled));
        return true;
    }
    if (name == "cylinder") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "radius", "r", "height",
                         "h", "sides", "segments", "caps", "cap"});
        double radius = 1.0, height = 1.0, sides = 16.0;
        if (!numberAlias(args, {"radius", "r"}, radius) && args.pos.size() > 0)
            radius = requireNumber(args.pos[0], args, "radius");
        if (!numberAlias(args, {"height", "h"}, height) && args.pos.size() > 1)
            height = requireNumber(args.pos[1], args, "height");
        if (args.pos.size() > 2) sides = requireNumber(args.pos[2], args, "sides");
        numberAlias(args, {"sides", "segments"}, sides);
        bool caps = true;
        boolAlias(args, {"caps", "cap"}, caps);
        out = finishPrimitive(
            ctx, args, name,
            MeshKernel::makeCylinder(radius, height,
                                     std::max(3, static_cast<int>(std::lround(sides))),
                                     caps));
        return true;
    }
    if (name == "cone") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "radius", "r", "height",
                         "h", "sides", "segments", "caps", "cap", "top_radius",
                         "top_r", "radius_top", "r_top"});
        double radius = 1.0, height = 1.0, sides = 16.0;
        if (!numberAlias(args, {"radius", "r"}, radius) && args.pos.size() > 0)
            radius = requireNumber(args.pos[0], args, "radius");
        if (!numberAlias(args, {"height", "h"}, height) && args.pos.size() > 1)
            height = requireNumber(args.pos[1], args, "height");
        if (args.pos.size() > 2) sides = requireNumber(args.pos[2], args, "sides");
        numberAlias(args, {"sides", "segments"}, sides);
        bool cap = true;
        boolAlias(args, {"caps", "cap"}, cap);
        double topRadius = 0.0;
        numberAlias(args, {"top_radius", "top_r", "radius_top", "r_top"}, topRadius);
        if (topRadius < 0.0) {
            raise("ARGUMENT_ERROR", "top_radius cannot be negative", args.line, args.column);
        }
        out = finishPrimitive(
            ctx, args, name,
            MeshKernel::makeCone(radius, height,
                                 std::max(3, static_cast<int>(std::lround(sides))), cap,
                                 topRadius));
        return true;
    }
    if (name == "loft") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "sections", "rings", "circles",
                         "radii", "z", "sides", "segments", "caps", "cap"});
        const Value* sections = findKw(args, "sections");
        if (sections == nullptr) sections = findKw(args, "rings");
        if (sections == nullptr) sections = findKw(args, "circles");
        if (sections == nullptr) sections = findKw(args, "radii");
        if (sections == nullptr && !args.pos.empty()) sections = &args.pos[0];
        if (sections == nullptr || !sections->isList() || sections->asList().size() < 2) {
            raise("ARGUMENT_ERROR", "loft requires sections as a list of two or more rings",
                  args.line, args.column);
        }
        const auto& raw = sections->asList();
        const Value* zList = findKw(args, "z");
        if (zList != nullptr && !zList->isList()) {
            raise("ARGUMENT_ERROR", "loft z must be a list of heights", args.line,
                  args.column);
        }
        if (zList != nullptr && zList->asList().size() != raw.size()) {
            raise("ARGUMENT_ERROR", "loft z and radii must have the same length", args.line,
                  args.column);
        }
        const int sides = std::max(3, intArg(args, 1, "sides", 16, false, name));
        std::vector<std::vector<Vec3>> rings;
        if (raw[0].isNumber() ||
            (raw[0].isList() && !raw[0].asList().empty() && raw[0].asList()[0].isNumber() &&
             raw[0].asList().size() == 2 && !raw[0].asList()[0].isList())) {
            for (std::size_t i = 0; i < raw.size(); ++i) {
                double z = static_cast<double>(i), r = 1.0;
                if (raw[i].isNumber()) {
                    r = raw[i].asNumber();
                    if (zList != nullptr) {
                        if (!zList->asList()[i].isNumber()) {
                            raise("ARGUMENT_ERROR", "loft z values must be numbers", args.line,
                                  args.column);
                        }
                        z = zList->asList()[i].asNumber();
                    }
                } else if (raw[i].isList() && raw[i].asList().size() == 2 &&
                           raw[i].asList()[0].isNumber() && raw[i].asList()[1].isNumber()) {
                    z = raw[i].asList()[0].asNumber();
                    r = raw[i].asList()[1].asNumber();
                } else {
                    raise("ARGUMENT_ERROR", "loft sections must be radii or [z, radius] pairs",
                          args.line, args.column);
                }
                if (r < 0.0) raise("ARGUMENT_ERROR", "loft radius cannot be negative",
                                   args.line, args.column);
                std::vector<Vec3> ring;
                for (int s = 0; s < sides; ++s) {
                    const double a = 2.0 * PI * s / sides;
                    ring.push_back({r * std::cos(a), r * std::sin(a), z});
                }
                rings.push_back(std::move(ring));
            }
        } else {
            for (const Value& section : raw) {
                if (!section.isList()) {
                    raise("ARGUMENT_ERROR", "loft ring must be a list of [x,y,z] points",
                          args.line, args.column);
                }
                std::vector<Vec3> ring;
                for (const Value& point : section.asList()) {
                    ring.push_back(parseVec3Value(point, args, "loft point"));
                }
                if (ring.size() < 3) {
                    raise("ARGUMENT_ERROR", "loft ring needs at least 3 points",
                          args.line, args.column);
                }
                if (!rings.empty() && ring.size() != rings[0].size()) {
                    raise("ARGUMENT_ERROR", "loft rings must all have the same point count",
                          args.line, args.column);
                }
                rings.push_back(std::move(ring));
            }
        }
        bool caps = true;
        boolAlias(args, {"caps", "cap"}, caps);
        out = finishPrimitive(ctx, args, name, MeshKernel::makeLoft(rings, caps));
        return true;
    }
    if (name == "revolve") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "profile", "points",
                         "segments", "sides", "angle", "degrees", "caps", "cap",
                         "closed", "close"});
        const Value* profile =
            findKw(args, "profile") ? findKw(args, "profile")
                                    : (findKw(args, "points") ? findKw(args, "points")
                                                              : (args.pos.empty() ? nullptr : &args.pos[0]));
        if (profile == nullptr || !profile->isList() || profile->asList().size() < 2) {
            raise("ARGUMENT_ERROR", "revolve requires profile as a list of [radius, z] points",
                  args.line, args.column);
        }
        std::vector<Vec2> points;
        for (const Value& item : profile->asList()) {
            if (item.isList() && item.asList().size() == 2 &&
                item.asList()[0].isNumber() && item.asList()[1].isNumber()) {
                const double r = item.asList()[0].asNumber();
                if (r < 0.0) raise("ARGUMENT_ERROR", "revolve radius cannot be negative",
                                   args.line, args.column);
                points.push_back({r, item.asList()[1].asNumber()});
            } else {
                raise("ARGUMENT_ERROR", "revolve profile points must be [radius, z] numbers",
                      args.line, args.column);
            }
        }
        const int segments = std::max(3, intArg(args, 1, "segments", 24, false, name));
        double angle = doubleArg(args, 2, "angle", 360.0, false);
        angle = doubleArg(args, 2, "degrees", angle, false);
        bool caps = true;
        boolAlias(args, {"caps", "cap"}, caps);
        bool close = true;
        boolAlias(args, {"closed", "close"}, close);
        out = finishPrimitive(ctx, args, name,
                              MeshKernel::makeRevolve(points, segments, angle, caps, close));
        return true;
    }
    if (name == "sweep") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "path", "points", "radius",
                         "r", "sides", "segments", "caps", "cap"});
        const Value* pathValue =
            findKw(args, "path") ? findKw(args, "path")
                                 : (findKw(args, "points") ? findKw(args, "points")
                                                           : (args.pos.empty() ? nullptr : &args.pos[0]));
        if (pathValue == nullptr || !pathValue->isList() || pathValue->asList().size() < 2) {
            raise("ARGUMENT_ERROR", "sweep requires path as a list of two or more [x,y,z] points",
                  args.line, args.column);
        }
        std::vector<Vec3> path;
        for (const Value& item : pathValue->asList()) {
            path.push_back(parseVec3Value(item, args, "sweep point"));
        }
        double radius = doubleArg(args, 1, "radius", 0.25, false);
        numberAlias(args, {"r"}, radius);
        if (radius <= 0.0) raise("ARGUMENT_ERROR", "sweep radius must be positive",
                                 args.line, args.column);
        const int sides = std::max(3, intArg(args, 2, "sides", 12, false, name));
        bool caps = true;
        boolAlias(args, {"caps", "cap"}, caps);
        out = finishPrimitive(ctx, args, name,
                              MeshKernel::makeSweep(path, radius, sides, caps));
        return true;
    }
    if (name == "sphere") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "radius", "r", "segments",
                         "rings", "sides"});
        double radius = 1.0, segments = 16.0, rings = 8.0;
        if (!numberAlias(args, {"radius", "r"}, radius) && args.pos.size() > 0)
            radius = requireNumber(args.pos[0], args, "radius");
        if (args.pos.size() > 1) segments = requireNumber(args.pos[1], args, "segments");
        if (args.pos.size() > 2) rings = requireNumber(args.pos[2], args, "rings");
        numberAlias(args, {"segments", "sides"}, segments);
        numberAlias(args, {"rings"}, rings);
        out = finishPrimitive(
            ctx, args, name,
            MeshKernel::makeSphere(radius,
                                   std::max(3, static_cast<int>(std::lround(segments))),
                                   std::max(2, static_cast<int>(std::lround(rings)))));
        return true;
    }
    if (name == "icosphere") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "radius", "r",
                         "subdivisions", "subdiv"});
        double radius = 1.0, subdiv = 1.0;
        if (!numberAlias(args, {"radius", "r"}, radius) && args.pos.size() > 0)
            radius = requireNumber(args.pos[0], args, "radius");
        numberAlias(args, {"subdivisions", "subdiv"}, subdiv);
        if (args.pos.size() > 1) subdiv = requireNumber(args.pos[1], args, "subdivisions");
        out = finishPrimitive(
            ctx, args, name,
            MeshKernel::makeIcosphere(
                radius, std::max(0, static_cast<int>(std::lround(subdiv)))));
        return true;
    }
    if (name == "torus") {
        rejectUnknownKw(args, name,
                        {"name", "material", "at", "z0", "major_radius", "minor_radius",
                         "major", "minor", "R", "r", "major_segments", "minor_segments",
                         "segments", "sides", "rings"});
        double major = 1.0, minor = 0.25, majorSeg = 24.0, minorSeg = 12.0;
        if (!numberAlias(args, {"major_radius", "major", "R"}, major))
            if (args.pos.size() > 0) major = requireNumber(args.pos[0], args, "major_radius");
        if (!numberAlias(args, {"minor_radius", "minor", "r"}, minor))
            if (args.pos.size() > 1) minor = requireNumber(args.pos[1], args, "minor_radius");
        if (args.pos.size() > 2) majorSeg = requireNumber(args.pos[2], args, "major_segments");
        if (args.pos.size() > 3) minorSeg = requireNumber(args.pos[3], args, "minor_segments");
        numberAlias(args, {"major_segments", "segments"}, majorSeg);
        numberAlias(args, {"minor_segments", "sides", "rings"}, minorSeg);
        out = finishPrimitive(
            ctx, args, name,
            MeshKernel::makeTorus(major, minor,
                                  std::max(3, static_cast<int>(std::lround(majorSeg))),
                                  std::max(3, static_cast<int>(std::lround(minorSeg)))));
        return true;
    }
    (void)common;
    return false;
}

// ---------------------------------------------------------------------------
// Transform builtins
// ---------------------------------------------------------------------------

static bool tryTransform(const std::string& name, CallArgs& args, EvalContext& ctx,
                         Value& out) {
    if (name == "move" || name == "translate") {
        rejectUnknownKw(args, name, {"target", "offset", "x", "y", "z"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Vec3 offset{};
        if (const Value* kw = findKw(args, "offset")) {
            offset = parseVec3Value(*kw, args, "offset");
        } else if (args.pos.size() >= 2 && args.pos[0].isNumber()) {
            if (args.pos.size() > 3) {
                raise("ARGUMENT_ERROR", "move accepts at most 3 positional components",
                      args.line, args.column);
            }
            offset.x = requireNumber(args.pos[0], args, "offset");
            offset.y = requireNumber(args.pos[1], args, "offset");
            offset.z = args.pos.size() == 3 ? requireNumber(args.pos[2], args, "offset") : 0.0;
        } else if (!args.pos.empty()) {
            offset = parseVec3Value(args.pos[0], args, "offset");
        } else {
            offset.x = kwNumber(args, "x", 0.0);
            offset.y = kwNumber(args, "y", 0.0);
            offset.z = kwNumber(args, "z", 0.0);
        }
        MeshKernel::moveMesh(object.mesh, offset);
        object.pivot += offset;
        for (auto& [socketName, position] : object.sockets) {
            (void)socketName;
            position += offset;
        }
        out = Value(target);
        return true;
    }
    if (name == "rot" || name == "rotate") {
        rejectUnknownKw(args, name,
                        {"target", "degrees", "rotation", "x", "y", "z", "axis",
                         "angle", "pivot"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const bool hasPivot = findKw(args, "pivot") != nullptr;
        Vec3 pivot = hasPivot ? parseVec3Value(*findKw(args, "pivot"), args, "pivot")
                              : Vec3{};
        if (const Value* axisValue = findKw(args, "axis")) {
            const std::string axisText = requireString(*axisValue, args, "axis");
            const Vec3 axis = parseVec3Value(Value(axisText), args, "axis");
            double angle = kwNumber(args, "angle", 0.0);
            if (!hasKw(args, "angle") && !args.pos.empty()) {
                angle = requireNumber(args.pos[0], args, "angle");
            }
            const Vec3 n = axis.normalized();
            if (n.lengthSquared() <= 1e-12) {
                raise("ARGUMENT_ERROR", "rotation axis cannot be zero", args.line,
                      args.column);
            }
            const double radians = angle * PI / 180.0;
            const double c = std::cos(radians);
            const double s = std::sin(radians);
            const double t = 1.0 - c;
            Mat4 rot;
            rot.m[0] = t * n.x * n.x + c;
            rot.m[1] = t * n.x * n.y + s * n.z;
            rot.m[2] = t * n.x * n.z - s * n.y;
            rot.m[4] = t * n.x * n.y - s * n.z;
            rot.m[5] = t * n.y * n.y + c;
            rot.m[6] = t * n.y * n.z + s * n.x;
            rot.m[8] = t * n.x * n.z + s * n.y;
            rot.m[9] = t * n.y * n.z - s * n.x;
            rot.m[10] = t * n.z * n.z + c;
            rot.m[15] = 1.0;
            Mat4 matrix = Mat4::translation(pivot) * rot * Mat4::translation(-pivot);
            MeshKernel::transformMesh(object.mesh, matrix);
        } else {
            Vec3 degrees{};
            if (const Value* kw = findKw(args, "degrees")) {
                degrees = parseVec3Value(*kw, args, "degrees");
            } else if (const Value* kw = findKw(args, "rotation")) {
                degrees = parseVec3Value(*kw, args, "rotation");
            } else if (!args.pos.empty()) {
                degrees = parseVec3Value(args.pos[0], args, "degrees");
            } else {
                degrees.x = kwNumber(args, "x", 0.0);
                degrees.y = kwNumber(args, "y", 0.0);
                degrees.z = kwNumber(args, "z", 0.0);
            }
            MeshKernel::rotateMesh(object.mesh, degrees, pivot);
        }
        out = Value(target);
        return true;
    }
    if (name == "scale") {
        rejectUnknownKw(args, name, {"target", "factors", "factor", "x", "y", "z", "pivot"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Vec3 factors{1.0, 1.0, 1.0};
        if (const Value* kw = findKw(args, "factors")) {
            factors = parseVec3Value(*kw, args, "factors");
        } else if (const Value* kw = findKw(args, "factor")) {
            const double s = requireNumber(*kw, args, "factor");
            factors = {s, s, s};
        } else if (!args.pos.empty()) {
            factors = parseVec3Value(args.pos[0], args, "factors");
        } else {
            factors.x = kwNumber(args, "x", 1.0);
            factors.y = kwNumber(args, "y", 1.0);
            factors.z = kwNumber(args, "z", 1.0);
        }
        if (std::fabs(factors.x) <= 1e-12 || std::fabs(factors.y) <= 1e-12 ||
            std::fabs(factors.z) <= 1e-12) {
            raise("ARGUMENT_ERROR", "scale factors must be non-zero", args.line,
                  args.column);
        }
        const Vec3 pivot = findKw(args, "pivot")
                               ? parseVec3Value(*findKw(args, "pivot"), args, "pivot")
                               : Vec3{};
        MeshKernel::scaleMesh(object.mesh, factors, pivot);
        out = Value(target);
        return true;
    }
    if (name == "mirror") {
        rejectUnknownKw(args, name, {"target", "axis"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const std::string axisText = stringArg(args, 0, "axis", "x", true);
        const char axis = parseAxis(axisText, args, "axis");
        MeshKernel::mirrorMesh(object.mesh, axis);
        object.mesh = [&]() {
            MeshKernel::Mesh mesh = object.mesh;
            if (axisText == "-x" || axisText == "-y" || axisText == "-z") {
                // mirrorMesh already mirrors about the origin plane; a leading '-'
                // selects the same mirror operation for convenience.
            }
            return mesh;
        }();
        MeshKernel::recalcNormals(object.mesh);
        out = Value(target);
        return true;
    }
    if (name == "align") {
        rejectUnknownKw(args, name, {"target", "axis", "mode", "value", "to"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const std::string axisText = stringArg(args, 0, "axis", "x", true);
        const char axis = parseAxis(axisText, args, "axis");
        const std::string mode = stringArg(args, 1, "mode", "min", true);
        if (mode != "min" && mode != "max" && mode != "center") {
            raise("ARGUMENT_ERROR", "align mode must be min, max, or center, got '" +
                                        mode + "'",
                  args.line, args.column, "min|max|center", mode,
                  nearestName(mode, {"min", "max", "center"}));
        }
        double value = 0.0;
        if (const Value* kw = findKw(args, "value")) {
            value = requireNumber(*kw, args, "value");
        } else if (const Value* kw = findKw(args, "to")) {
            value = requireNumber(*kw, args, "to");
        } else if (args.pos.size() > 2) {
            value = requireNumber(args.pos[2], args, "value");
        }
        MeshKernel::alignMesh(object.mesh, axis, mode, value);
        out = Value(target);
        return true;
    }
    if (name == "on" || name == "align_z0") {
        rejectUnknownKw(args, name, {"target"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        MeshKernel::alignZ0(object.mesh);
        out = Value(target);
        return true;
    }
    if (name == "snap") {
        rejectUnknownKw(args, name, {"target", "step"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const double step = doubleArg(args, 0, "step", 0.01, false);
        if (step <= 1e-12) {
            raise("ARGUMENT_ERROR", "snap step must be positive", args.line, args.column);
        }
        MeshKernel::snapMesh(object.mesh, step);
        out = Value(target);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Edit and material builtins
// ---------------------------------------------------------------------------

static bool consumeSelection(CallArgs& args, EvalContext& ctx, Selection& sel) {
    if (const Value* kw = findKw(args, "selection")) {
        sel = requireSelection(*kw, ctx, args, "selection");
        return true;
    }
    if (const Value* kw = findKw(args, "faces")) {
        sel = requireSelection(*kw, ctx, args, "faces");
        return true;
    }
    if (!args.pos.empty()) {
        const Value& first = args.pos[0];
        const bool savedName = first.isString() &&
                               ctx.state.savedSelections.count(first.asString()) != 0;
        if (first.isSelection() || savedName) {
            sel = requireSelection(first, ctx, args, "selection");
            args.pos.erase(args.pos.begin());
            return true;
        }
    }
    return false;
}

static Selection validateSelection(const Selection& sel, Document& doc,
                                   const std::string& expectedObject,
                                   const std::string& expectedKind, CallArgs& args) {
    if (sel.kind != expectedKind) {
        raise("ARGUMENT_ERROR", "selection kind is " + sel.kind + ", expected " +
                                    expectedKind,
              args.line, args.column, expectedKind, sel.kind);
    }
    std::string name = sel.object;
    if (name.rfind("$", 0) == 0) name = name.substr(1);
    if (!expectedObject.empty() && name != expectedObject) {
        raise("ARGUMENT_ERROR", "selection belongs to object '" + sel.object +
                                    "', expected '" + expectedObject + "'",
              args.line, args.column);
    }
    if (doc.objects.count(name) == 0) {
        raise("NOT_FOUND", "selection object '" + sel.object + "' does not exist",
              args.line, args.column, "object", sel.object,
              nearestName(name, objectNames(doc)), "object");
    }
    return sel;
}

static MeshKernel::FaceSet faceSetFromSelection(const Selection& sel,
                                                const MeshKernel::Mesh& mesh,
                                                CallArgs& args) {
    MeshKernel::FaceSet faces;
    for (int index : sel.indices) {
        if (index < 0 || static_cast<std::size_t>(index) >= mesh.faces.size()) {
            raise("ARGUMENT_ERROR",
                  "face index " + std::to_string(index) + " is out of range",
                  args.line, args.column);
        }
        faces.insert(index);
    }
    return faces;
}

static MeshKernel::EdgeSet edgeSetFromSelection(const Selection& sel,
                                                const MeshKernel::Mesh& mesh,
                                                CallArgs& args) {
    // Edge indices use the canonical sorted edge list index of allEdges().
    const MeshKernel::EdgeSet all = MeshKernel::allEdges(mesh);
    std::vector<MeshKernel::Edge> edges(all.begin(), all.end());
    MeshKernel::EdgeSet result;
    for (int index : sel.indices) {
        if (index < 0 || static_cast<std::size_t>(index) >= edges.size()) {
            raise("ARGUMENT_ERROR",
                  "edge index " + std::to_string(index) + " is out of range",
                  args.line, args.column);
        }
        result.insert(edges[static_cast<std::size_t>(index)]);
    }
    return result;
}

[[maybe_unused]] static Value makeFaceSelection(const std::string& object, const MeshKernel::FaceSet& faces) {
    std::set<int> indices(faces.begin(), faces.end());
    return makeSelection("face", object, std::move(indices));
}

[[maybe_unused]] static Value makeEdgeSelection(const std::string& object, const MeshKernel::Mesh& mesh,
                               const MeshKernel::EdgeSet& edges) {
    const MeshKernel::EdgeSet all = MeshKernel::allEdges(mesh);
    std::vector<MeshKernel::Edge> ordered(all.begin(), all.end());
    std::set<int> indices;
    for (const auto& edge : edges) {
        auto it = std::lower_bound(ordered.begin(), ordered.end(), edge);
        if (it != ordered.end() && *it == edge) {
            indices.insert(static_cast<int>(std::distance(ordered.begin(), it)));
        }
    }
    return makeSelection("edge", object, std::move(indices));
}

[[maybe_unused]] static Value makeVertexSelection(const std::string& object, const std::set<int>& verts) {
    return makeSelection("vertex", object, verts);
}

[[maybe_unused]] static bool validateFaceIndices(const MeshKernel::Mesh& mesh,
                                const std::set<int>& indices, CallArgs& args) {
    for (int index : indices) {
        if (index < 0 || static_cast<std::size_t>(index) >= mesh.faces.size()) {
            raise("ARGUMENT_ERROR",
                  "face index " + std::to_string(index) + " is out of range",
                  args.line, args.column);
        }
    }
    return true;
}

static bool tryEdit(const std::string& name, CallArgs& args, EvalContext& ctx,
                    Value& out) {
    if (name == "extrude") {
        rejectUnknownKw(args, name, {"target", "selection", "distance", "amount"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Selection sel;
        const bool hasSel = consumeSelection(args, ctx, sel);
        double distance = 0.1;
        if (const Value* kw = findKw(args, "distance")) {
            distance = requireNumber(*kw, args, "distance");
        } else if (const Value* kw = findKw(args, "amount")) {
            distance = requireNumber(*kw, args, "amount");
        } else if (!args.pos.empty()) {
            distance = requireNumber(args.pos[0], args, "distance");
        }
        MeshKernel::FaceSet faces;
        if (hasSel) {
            validateSelection(sel, ctx.doc, target, "face", args);
            faces = faceSetFromSelection(sel, object.mesh, args);
        } else {
            faces = MeshKernel::allFaces(object.mesh);
        }
        std::string error;
        if (!MeshKernel::extrudeFaces(object.mesh, faces, distance, &error)) {
            raise("EVAL_ERROR", "extrude failed: " + error, args.line, args.column);
        }
        checkMeshLimit(object.mesh, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "inset") {
        rejectUnknownKw(args, name, {"target", "selection", "amount", "distance"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Selection sel;
        const bool hasSel = consumeSelection(args, ctx, sel);
        double amount = 0.1;
        if (const Value* kw = findKw(args, "amount")) {
            amount = requireNumber(*kw, args, "amount");
        } else if (const Value* kw = findKw(args, "distance")) {
            amount = requireNumber(*kw, args, "distance");
        } else if (!args.pos.empty()) {
            amount = requireNumber(args.pos[0], args, "amount");
        }
        MeshKernel::FaceSet faces;
        if (hasSel) {
            validateSelection(sel, ctx.doc, target, "face", args);
            faces = faceSetFromSelection(sel, object.mesh, args);
        } else {
            faces = MeshKernel::allFaces(object.mesh);
        }
        std::string error;
        if (!MeshKernel::insetFaces(object.mesh, faces, amount, &error)) {
            raise("EVAL_ERROR", "inset failed: " + error, args.line, args.column);
        }
        checkMeshLimit(object.mesh, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "bevel") {
        rejectUnknownKw(args, name,
                        {"target", "selection", "edges", "amount", "distance", "segments"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Selection sel;
        const bool hasSel = consumeSelection(args, ctx, sel);
        double amount = 0.1;
        if (const Value* kw = findKw(args, "amount")) {
            amount = requireNumber(*kw, args, "amount");
        } else if (const Value* kw = findKw(args, "distance")) {
            amount = requireNumber(*kw, args, "distance");
        } else if (!args.pos.empty()) {
            amount = requireNumber(args.pos[0], args, "amount");
        }
        const int segments = intArg(args, 0, "segments", 1, false, name);
        MeshKernel::EdgeSet edges;
        if (hasSel) {
            if (sel.kind == "face") {
                validateSelection(sel, ctx.doc, target, "face", args);
                edges = MeshKernel::edgesOfFaces(
                    object.mesh, faceSetFromSelection(sel, object.mesh, args));
            } else {
                validateSelection(sel, ctx.doc, target, "edge", args);
                edges = edgeSetFromSelection(sel, object.mesh, args);
            }
        } else {
            edges = MeshKernel::allEdges(object.mesh);
        }
        std::string error;
        bool ok = MeshKernel::bevelEdges(object.mesh, edges, amount,
                                         std::max(1, segments), &error);
        if (!ok) {
            // The direct all-edge bevel implementation has a known limitation;
            // fall back to the modifier path which is boundary-safe.
            MeshKernel::Modifier mod;
            mod.name = "bevel";
            mod.type = "bevel";
            mod.params = Json::Value::object();
            mod.params.set("amount", Json::Value::number(amount));
            mod.params.set("segments", Json::Value::number(segments));
            MeshKernel::Mesh tmp;
            std::string modError;
            if (MeshKernel::applyModifier(object.mesh, mod, tmp, &modError)) {
                object.mesh = std::move(tmp);
                ok = true;
            } else {
                error = modError.empty() ? error : modError;
            }
        }
        if (!ok) {
            raise("EVAL_ERROR", "bevel failed: " + error, args.line, args.column);
        }
        checkMeshLimit(object.mesh, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "subdivide") {
        rejectUnknownKw(args, name, {"target", "selection", "cuts", "levels"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Selection sel;
        const bool hasSel = consumeSelection(args, ctx, sel);
        int cuts = intArg(args, 0, "cuts", 1, false, name);
        if (!hasKw(args, "cuts") && !hasKw(args, "levels") && !args.pos.empty() &&
            args.pos[0].isNumber()) {
            cuts = static_cast<int>(std::lround(args.pos[0].asNumber()));
        }
        if (hasKw(args, "levels")) cuts = intArg(args, 0, "levels", 1, false, name);
        cuts = std::max(1, cuts);
        MeshKernel::FaceSet faces;
        if (hasSel) {
            validateSelection(sel, ctx.doc, target, "face", args);
            faces = faceSetFromSelection(sel, object.mesh, args);
        } else {
            faces = MeshKernel::allFaces(object.mesh);
        }
        std::string error;
        if (!MeshKernel::subdivideFaces(object.mesh, faces, cuts, &error)) {
            raise("EVAL_ERROR", "subdivide failed: " + error, args.line, args.column);
        }
        checkMeshLimit(object.mesh, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "triangulate") {
        rejectUnknownKw(args, name, {"target", "selection"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Selection sel;
        if (consumeSelection(args, ctx, sel)) {
            validateSelection(sel, ctx.doc, target, "face", args);
            MeshKernel::triangulateFaces(object.mesh,
                                         faceSetFromSelection(sel, object.mesh, args));
        } else {
            MeshKernel::triangulateMesh(object.mesh);
        }
        checkMeshLimit(object.mesh, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "flip") {
        rejectUnknownKw(args, name, {"target", "selection"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Selection sel;
        if (consumeSelection(args, ctx, sel)) {
            validateSelection(sel, ctx.doc, target, "face", args);
            MeshKernel::FaceSet faces = faceSetFromSelection(sel, object.mesh, args);
            MeshKernel::flipFaces(object.mesh, &faces);
        } else {
            MeshKernel::flipFaces(object.mesh, nullptr);
        }
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "recalc_normals" || name == "recalc") {
        rejectUnknownKw(args, name, {"target"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        MeshKernel::recalcNormals(object.mesh);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "join") {
        rejectUnknownKw(args, name, {"target", "other", "source"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string otherName = stringArg(args, 0, "other", "", false);
        if (otherName.empty()) otherName = stringArg(args, 0, "source", "", false);
        if (otherName.empty()) {
            raise("ARGUMENT_ERROR", "join requires another object name", args.line,
                  args.column, "other", "missing");
        }
        SceneObject& other = requireObject(ctx.doc, otherName, args.line, args.column);
        if (&other == &object) {
            raise("ARGUMENT_ERROR", "cannot join an object with itself", args.line,
                  args.column);
        }
        if (other.parent == target) other.parent.clear();
        for (const auto& child : other.children) {
            auto it = ctx.doc.objects.find(child);
            if (it != ctx.doc.objects.end()) it->second.parent = target;
            object.children.insert(child);
        }
        for (const auto& [cname, members] : ctx.doc.collections) {
            (void)cname;
            if (members.count(otherName) != 0) {
                // keep collection memberships; the joined geometry lives on target
            }
        }
        MeshKernel::appendMesh(object.mesh, other.mesh);
        ctx.doc.objects.erase(otherName);
        checkMeshLimit(object.mesh, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    if (name == "separate") {
        rejectUnknownKw(args, name, {"target", "by"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const std::string by = stringArg(args, 0, "by", "loose", false);
        std::vector<MeshKernel::Mesh> parts;
        if (by == "material" || by == "materials") {
            parts = MeshKernel::separateByMaterial(object.mesh);
        } else if (by == "loose" || by == "looseparts" || by == "loose_parts") {
            parts = MeshKernel::separateByLooseParts(object.mesh);
        } else {
            raise("ARGUMENT_ERROR", "separate by must be loose or material, got '" + by +
                                        "'",
                  args.line, args.column, "loose|material", by,
                  nearestName(by, {"loose", "material"}));
        }
        if (parts.empty()) {
            raise("EVAL_ERROR", "separate produced no parts", args.line, args.column);
        }
        Value::List names;
        object.mesh = parts[0];
        names.push_back(target);
        for (std::size_t i = 1; i < parts.size(); ++i) {
            const std::string partName =
                uniqueObjectName(ctx.doc, target + "_part_" + std::to_string(i + 1),
                                 target + "_part");
            SceneObject part = object;
            part.name = partName;
            part.mesh = parts[i];
            part.modifiers.modifiers.clear();
            part.children.clear();
            part.parent = target;
            object.children.insert(partName);
            ctx.doc.objects[partName] = std::move(part);
            names.push_back(partName);
        }
        out = Value(std::move(names));
        return true;
    }
    return false;
}

static bool applyMaterialProps(CallArgs& args, MeshKernel::Material& material) {
    bool changed = false;
    if (const Value* value = findKw(args, "base_color")) {
        material.base_color = parseColorValue(*value, args, "base_color");
        changed = true;
    } else if (const Value* value = findKw(args, "color")) {
        material.base_color = parseColorValue(*value, args, "color");
        changed = true;
    }
    if (hasKw(args, "metallic")) {
        material.metallic = kwNumber(args, "metallic", material.metallic);
        changed = true;
    }
    if (hasKw(args, "roughness")) {
        material.roughness = kwNumber(args, "roughness", material.roughness);
        changed = true;
    }
    if (hasKw(args, "alpha")) {
        material.alpha = kwNumber(args, "alpha", material.alpha);
        changed = true;
    }
    if (const Value* value = findKw(args, "emissive")) {
        material.emissive = parseColorValue(*value, args, "emissive");
        changed = true;
    }
    return changed;
}

static bool tryMaterial(const std::string& name, CallArgs& args, EvalContext& ctx,
                        Value& out) {
    if (name == "material" || name == "mat") {
        rejectUnknownKw(args, name,
                        {"target", "name", "base_color", "color", "metallic",
                         "roughness", "emissive", "alpha", "selection"});
        bool assigning = false;
        if (!args.pos.empty() && args.pos[0].isString()) {
            const std::string candidate = args.pos[0].asString();
            if (ctx.doc.objects.count(candidate) != 0) assigning = true;
        }
        if (hasKw(args, "target")) assigning = true;
        if (assigning) {
            const std::string target = consumeTarget(args, ctx, name);
            SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
            std::string materialName = kwString(args, "name", "");
            if (materialName.empty() && !args.pos.empty() && args.pos[0].isString()) {
                materialName = args.pos[0].asString();
            }
            if (materialName.empty()) {
                raise("ARGUMENT_ERROR", "material assignment requires a material name",
                      args.line, args.column, "name", "missing");
            }
            MeshKernel::Material material = ensureMaterial(ctx.doc, materialName);
            if (applyMaterialProps(args, material)) {
                ctx.doc.materials[materialName] = material;
                for (auto& [oname, other] : ctx.doc.objects) {
                    (void)oname;
                    for (auto& slot : other.mesh.materials) {
                        if (slot.name == materialName) slot = material;
                    }
                }
            }
            const std::set<int>* filter = nullptr;
            std::set<int> faceFilter;
            Selection sel;
            if (consumeSelection(args, ctx, sel)) {
                validateSelection(sel, ctx.doc, target, "face", args);
                faceFilter = sel.indices;
                filter = &faceFilter;
            }
            assignMaterialToFaces(ctx.doc, object.mesh, materialName, filter, args);
            out = Value(setCurrentObject(ctx, target));
            return true;
        }
        const std::string materialName = stringArg(args, 0, "name", "", true);
        if (materialName.empty()) {
            raise("ARGUMENT_ERROR", "material name cannot be empty", args.line,
                  args.column);
        }
        auto found = ctx.doc.materials.find(materialName);
        MeshKernel::Material material;
        if (found != ctx.doc.materials.end()) {
            material = found->second;
        } else {
            material.name = materialName;
        }
        applyMaterialProps(args, material);
        material.name = materialName;
        ctx.doc.materials[materialName] = material;
        out = Value(materialName);
        return true;
    }
    if (name == "assign_material") {
        rejectUnknownKw(args, name,
                        {"target", "selection", "material", "name"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string materialName = stringArg(args, 0, "material", "", false);
        if (materialName.empty()) materialName = stringArg(args, 0, "name", "", false);
        if (materialName.empty()) {
            raise("ARGUMENT_ERROR", "assign_material requires a material name",
                  args.line, args.column, "material", "missing");
        }
        Selection sel;
        std::set<int> faceFilter;
        const std::set<int>* filter = nullptr;
        if (consumeSelection(args, ctx, sel)) {
            validateSelection(sel, ctx.doc, target, "face", args);
            faceFilter = sel.indices;
            filter = &faceFilter;
        }
        ensureMaterial(ctx.doc, materialName);
        assignMaterialToFaces(ctx.doc, object.mesh, materialName, filter, args);
        out = Value(setCurrentObject(ctx, target));
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Selection, UV, modifiers, booleans, scene and history builtins
// ---------------------------------------------------------------------------

static std::set<int> parseIndexList(const Value& value, CallArgs& args,
                                    const std::string& label) {
    if (!value.isList()) {
        raise("ARGUMENT_ERROR", label + " must be a list of indices, got " +
                                    value.typeName(),
              args.line, args.column, "list", value.typeName());
    }
    std::set<int> result;
    for (const Value& item : value.asList()) {
        if (!item.isNumber() || item.asNumber() < 0 ||
            std::floor(item.asNumber()) != item.asNumber()) {
            raise("ARGUMENT_ERROR", label + " indices must be non-negative integers",
                  args.line, args.column, "index list");
        }
        result.insert(static_cast<int>(item.asNumber()));
    }
    return result;
}

static bool trySelection(const std::string& name, CallArgs& args, EvalContext& ctx,
                         Value& out) {
    if (name == "save" || name == "recall" || name == "get_selection") {
        rejectUnknownKw(args, name, {"name", "selection"});
        if (name == "save") {
            const std::string saved = stringArg(args, 0, "name", "", true);
            Selection sel;
            if (const Value* value = findKw(args, "selection")) {
                sel = requireSelection(*value, ctx, args, "selection");
            } else if (args.pos.size() > 1) {
                sel = requireSelection(args.pos[1], ctx, args, "selection");
            } else {
                sel = ctx.currentSelection;
            }
            if (sel.object.empty()) {
                raise("ARGUMENT_ERROR", "save requires a selection", args.line,
                      args.column, "selection", "missing");
            }
            ctx.state.savedSelections[saved] = sel;
            out = Value(sel);
            return true;
        }
        const std::string saved = stringArg(args, 0, "name", "", true);
        auto found = ctx.state.savedSelections.find(saved);
        if (found == ctx.state.savedSelections.end()) {
            std::vector<std::string> names;
            for (const auto& [key, value] : ctx.state.savedSelections) {
                (void)value;
                names.push_back(key);
            }
            raise("NOT_FOUND", "saved selection '" + saved + "' does not exist",
                  args.line, args.column, "saved selection", saved,
                  nearestName(saved, names));
        }
        ctx.currentSelection = found->second;
        out = Value(found->second);
        return true;
    }
    if (name == "select") {
        rejectUnknownKw(args, name,
                        {"target", "kind", "faces", "face", "edges", "edge",
                         "vertices", "vertex", "indices", "mode", "normal",
                         "direction", "material", "mat", "area", "area_min",
                         "area_max", "min_area", "max_area", "position", "pos",
                         "axis", "min", "max", "min_x", "max_x", "min_y", "max_y",
                         "min_z", "max_z", "boundary", "sharp", "angle",
                         "connected", "connectivity", "seed", "save", "save_as",
                         "name"});
        const std::string target = consumeTarget(args, ctx, name);
        const MeshKernel::Mesh& mesh =
            requireObject(ctx.doc, target, args.line, args.column).mesh;
        std::string kind = stringArg(args, 0, "kind", "face", false);
        std::set<int> indices;
        bool explicitSource = false;
        const Value* source = nullptr;
        if (const Value* v = findKw(args, "faces")) { kind = "face"; source = v; explicitSource = true; }
        else if (const Value* v = findKw(args, "face")) { kind = "face"; source = v; explicitSource = true; }
        else if (const Value* v = findKw(args, "edges")) { kind = "edge"; source = v; explicitSource = true; }
        else if (const Value* v = findKw(args, "edge")) { kind = "edge"; source = v; explicitSource = true; }
        else if (const Value* v = findKw(args, "vertices")) { kind = "vertex"; source = v; explicitSource = true; }
        else if (const Value* v = findKw(args, "vertex")) { kind = "vertex"; source = v; explicitSource = true; }
        else if (const Value* v = findKw(args, "indices")) { source = v; explicitSource = true; }
        else if (!args.pos.empty() && (args.pos[0].isList() || args.pos[0].isSelection() ||
                                       (args.pos[0].isString() &&
                                        ctx.state.savedSelections.count(args.pos[0].asString())))) {
            source = &args.pos[0];
            explicitSource = true;
        }
        if (source == nullptr) {
            indices = kind == "face"
                          ? [&] {
                                std::set<int> all;
                                for (std::size_t i = 0; i < mesh.faces.size(); ++i) all.insert(static_cast<int>(i));
                                return all;
                            }()
                      : kind == "edge" ? [&] {
                            std::set<int> all;
                            const auto edges = MeshKernel::allEdges(mesh);
                            for (std::size_t i = 0; i < edges.size(); ++i) all.insert(static_cast<int>(i));
                            return all;
                        }()
                      : [&] {
                            std::set<int> all;
                            for (std::size_t i = 0; i < mesh.positions.size(); ++i) all.insert(static_cast<int>(i));
                            return all;
                        }();
        } else if (source->isSelection() || (source->isString() &&
                   ctx.state.savedSelections.count(source->asString()))) {
            Selection sel = requireSelection(*source, ctx, args, "selection");
            validateSelection(sel, ctx.doc, target, sel.kind, args);
            indices = sel.indices;
            kind = sel.kind;
        } else {
            indices = parseIndexList(*source, args, kind);
        }
        const std::size_t limit = kind == "face"   ? mesh.faces.size()
                                  : kind == "edge" ? MeshKernel::allEdges(mesh).size()
                                                   : mesh.positions.size();
        for (int index : indices) {
            if (index < 0 || static_cast<std::size_t>(index) >= limit) {
                raise("ARGUMENT_ERROR",
                      kind + " index " + std::to_string(index) + " is out of range",
                      args.line, args.column);
            }
        }
        // Predicate filters (FR-007), applied to face selections.
        if (kind == "face") {
            auto filterFaces = [&](const std::set<int>& keep) {
                std::set<int> next;
                for (int index : indices) {
                    if (keep.count(index) != 0) next.insert(index);
                }
                indices = std::move(next);
            };
            if (const Value* normal = findKw(args, "normal")) {
                if (normal == nullptr) normal = findKw(args, "direction");
                if (normal->isString()) {
                    std::string text = normal->asString();
                    double sign = 1.0;
                    if (!text.empty() && (text[0] == '+' || text[0] == '-')) {
                        sign = text[0] == '-' ? -1.0 : 1.0;
                        text = text.substr(1);
                    }
                    char axis = text.empty() ? 'z' : text[0];
                    if (axis == 'x' || axis == 'y' || axis == 'z') {
                        filterFaces(sign > 0 ? MeshKernel::selectFacesByNormal(mesh, axis, 0.5, 1.0001)
                                             : MeshKernel::selectFacesByNormal(mesh, axis, -1.0001, -0.5));
                    } else {
                        raise("ARGUMENT_ERROR", "normal must be an axis like '+z', '-x' or a vector",
                              args.line, args.column, "+x|-x|+y|-y|+z|-z", text);
                    }
                } else if (normal->isList()) {
                    Vec3 want = parseVec3Value(*normal, args, "normal");
                    if (want.lengthSquared() > 1e-12) want = want.normalized();
                    std::set<int> keep;
                    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
                        if (MeshKernel::faceNormal(mesh, static_cast<int>(i)).normalized().dot(want) > 0.5) {
                            keep.insert(static_cast<int>(i));
                        }
                    }
                    filterFaces(keep);
                } else {
                    raise("ARGUMENT_ERROR", "normal predicate must be a string or vector",
                          args.line, args.column, "string|list", normal->typeName());
                }
            }
            if (const Value* material = findKw(args, "material")) {
                if (material == nullptr) material = findKw(args, "mat");
                int slot = 0;
                if (material->isNumber()) {
                    slot = static_cast<int>(std::lround(material->asNumber()));
                } else if (material->isString()) {
                    const std::string key = material->asString();
                    const int found = MeshKernel::findMaterial(mesh, key);
                    if (found >= 0) slot = found;
                    else {
                        auto mit = ctx.doc.materials.find(key);
                        slot = -1;
                        if (mit != ctx.doc.materials.end()) {
                            for (std::size_t i = 0; i < mesh.materials.size(); ++i) {
                                if (mesh.materials[i].name == key) slot = static_cast<int>(i);
                            }
                        }
                        if (slot < 0) {
                            std::set<int> none;
                            filterFaces(none);
                            slot = -1;
                        }
                    }
                    if (slot >= 0) filterFaces(MeshKernel::selectFacesByMaterial(mesh, slot));
                } else {
                    raise("ARGUMENT_ERROR", "material predicate must be a name or slot", args.line,
                          args.column, "string|number", material->typeName());
                }
            }
            if (hasKw(args, "area") || hasKw(args, "area_min") || hasKw(args, "min_area") ||
                hasKw(args, "area_max") || hasKw(args, "max_area")) {
                double minArea = 0.0, maxArea = 1e300;
                if (const Value* v = findKw(args, "area")) minArea = requireNumber(*v, args, "area");
                if (const Value* v = findKw(args, "area_min")) minArea = requireNumber(*v, args, "area_min");
                if (const Value* v = findKw(args, "min_area")) minArea = requireNumber(*v, args, "min_area");
                if (const Value* v = findKw(args, "area_max")) maxArea = requireNumber(*v, args, "area_max");
                if (const Value* v = findKw(args, "max_area")) maxArea = requireNumber(*v, args, "max_area");
                filterFaces(MeshKernel::selectFacesByArea(mesh, minArea, maxArea));
            }
            if (const Value* boundary = findKw(args, "boundary")) {
                if (!boundary->isBool()) {
                    raise("ARGUMENT_ERROR", "boundary must be a boolean", args.line,
                          args.column, "bool", boundary->typeName());
                }
                const MeshKernel::EdgeSet edges = MeshKernel::boundaryEdges(mesh);
                filterFaces(boundary->asBool() ? MeshKernel::facesOfEdges(mesh, edges)
                                               : MeshKernel::setDifference(MeshKernel::allFaces(mesh),
                                                    MeshKernel::facesOfEdges(mesh, edges)));
            }
            if (const Value* sharp = findKw(args, "sharp")) {
                double angle = 30.0;
                if (const Value* av = findKw(args, "angle")) angle = requireNumber(*av, args, "angle");
                if (sharp->isNumber()) angle = sharp->asNumber();
                filterFaces(MeshKernel::facesOfEdges(mesh, MeshKernel::sharpEdges(mesh, angle)));
            }
            if (hasKw(args, "connected") || hasKw(args, "connectivity") || hasKw(args, "seed")) {
                int seed = 0;
                if (const Value* v = findKw(args, "connected")) seed = static_cast<int>(std::lround(requireNumber(*v, args, "connected")));
                if (const Value* v = findKw(args, "connectivity")) seed = static_cast<int>(std::lround(requireNumber(*v, args, "connectivity")));
                if (const Value* v = findKw(args, "seed")) seed = static_cast<int>(std::lround(requireNumber(*v, args, "seed")));
                if (seed >= 0 && static_cast<std::size_t>(seed) < mesh.faces.size()) {
                    filterFaces(MeshKernel::selectConnectedFaces(mesh, seed));
                }
            }
            auto positionRange = [&](char axis, double lo, double hi) {
                filterFaces(MeshKernel::selectFacesByPosition(mesh, axis, lo, hi));
            };
            if (const Value* position = findKw(args, "position")) {
                if (position == nullptr) position = findKw(args, "pos");
                Vec2 range{-1e300, 1e300};
                if (position->isList() && position->asList().size() == 2) {
                    range.x = requireNumber(position->asList()[0], args, "position");
                    range.y = requireNumber(position->asList()[1], args, "position");
                } else {
                    raise("ARGUMENT_ERROR", "position must be [min, max]", args.line,
                          args.column, "list", position->typeName());
                }
                std::string axisText = stringArg(args, 0, "axis", "z", false);
                if (const Value* av = findKw(args, "axis")) axisText = requireString(*av, args, "axis");
                char axis = 'z';
                if (!axisText.empty()) axis = axisText[0];
                if (axis == 'x' || axis == 'y' || axis == 'z') positionRange(axis, range.x, range.y);
            }
            const char axes[3] = {'x', 'y', 'z'};
            for (char axis : axes) {
                const std::string loKey = std::string("min_") + axis;
                const std::string hiKey = std::string("max_") + axis;
                if (hasKw(args, loKey) || hasKw(args, hiKey)) {
                    double lo = -1e300, hi = 1e300;
                    if (const Value* v = findKw(args, loKey)) lo = requireNumber(*v, args, loKey);
                    if (const Value* v = findKw(args, hiKey)) hi = requireNumber(*v, args, hiKey);
                    positionRange(axis, lo, hi);
                }
            }
            if (hasKw(args, "min") || hasKw(args, "max")) {
                double lo = -1e300, hi = 1e300;
                if (const Value* v = findKw(args, "min")) lo = requireNumber(*v, args, "min");
                if (const Value* v = findKw(args, "max")) hi = requireNumber(*v, args, "max");
                std::string axisText = stringArg(args, 0, "axis", "z", false);
                if (const Value* av = findKw(args, "axis")) axisText = requireString(*av, args, "axis");
                const char axis = axisText.empty() ? 'z' : axisText[0];
                if (axis == 'x' || axis == 'y' || axis == 'z') positionRange(axis, lo, hi);
            }
        }
        const std::string mode = stringArg(args, 0, "mode", "replace", false);
        std::set<int> finalIndices;
        if (mode == "replace") {
            finalIndices = indices;
        } else if (mode == "add") {
            finalIndices = ctx.currentSelection.indices;
            finalIndices.insert(indices.begin(), indices.end());
        } else if (mode == "subtract") {
            finalIndices = ctx.currentSelection.indices;
            for (int index : indices) finalIndices.erase(index);
        } else if (mode == "toggle") {
            finalIndices = ctx.currentSelection.indices;
            for (int index : indices) {
                if (!finalIndices.erase(index)) finalIndices.insert(index);
            }
        } else {
            raise("ARGUMENT_ERROR",
                  "mode must be replace, add, subtract, or toggle", args.line,
                  args.column, "replace|add|subtract|toggle", mode);
        }
        (void)explicitSource;
        ctx.currentSelection = Selection{kind, target, finalIndices};
        if (const Value* save = findKw(args, "save")) {
            if (save->isString()) ctx.state.savedSelections[save->asString()] = ctx.currentSelection;
        }
        if (const Value* save = findKw(args, "save_as")) {
            if (save->isString()) ctx.state.savedSelections[save->asString()] = ctx.currentSelection;
        }
        out = Value(ctx.currentSelection);
        return true;
    }
    if (name == "deselect" || name == "clear_selection") {
        rejectUnknownKw(args, name, {"target"});
        std::string target = ctx.currentObject;
        if (!args.pos.empty() && args.pos[0].isString()) {
            target = args.pos[0].asString();
        }
        ctx.currentSelection = Selection{"face", target, {}};
        out = Value(ctx.currentSelection);
        return true;
    }
    if (name == "save_selection") {
        rejectUnknownKw(args, name, {"selection"});
        const std::string saved = stringArg(args, 0, "name", "", true);
        Selection sel;
        if (const Value* value = findKw(args, "selection")) {
            sel = requireSelection(*value, ctx, args, "selection");
        } else if (!args.pos.empty() && args.pos.size() > 1) {
            sel = requireSelection(args.pos[1], ctx, args, "selection");
        } else if (!ctx.currentSelection.object.empty()) {
            sel = ctx.currentSelection;
        } else {
            raise("ARGUMENT_ERROR", "save_selection requires a selection",
                  args.line, args.column, "selection", "missing");
        }
        ctx.state.savedSelections[saved] = sel;
        out = Value(sel);
        return true;
    }
    if (name == "current_selection" || name == "selection") {
        rejectUnknownKw(args, name, {});
        out = Value(ctx.currentSelection);
        return true;
    }
    return false;
}

static bool tryUv(const std::string& name, CallArgs& args, EvalContext& ctx,
                  Value& out) {
    if (name == "uv_unwrap" || name == "unwrap" || name == "uv_project") {
        rejectUnknownKw(args, name,
                        {"target", "mode", "axis", "scale", "offset", "selection",
                         "pack", "padding"});
        Selection uvSel;
        const bool hasUvSel = consumeSelection(args, ctx, uvSel);
        if (hasUvSel) {
            std::string selName = uvSel.object;
            if (selName.rfind("$", 0) == 0) selName = selName.substr(1);
            ctx.currentObject = selName;
            ctx.state.currentObject = selName;
        }
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        if (hasUvSel) validateSelection(uvSel, ctx.doc, target, "face", args);
        if (object.mesh.positions.empty()) {
            raise("OPERATION_ERROR", "cannot unwrap an empty mesh", args.line,
                  args.column);
        }
        const std::string mode =
            stringArg(args, 0, "mode", name == "uv_unwrap" ? "box" : "planar", false);
        const double scale = doubleArg(args, 1, "scale", 1.0, false);
        std::string axisText = stringArg(args, 2, "axis", "z", false);
        if (const Value* av = findKw(args, "axis")) axisText = requireString(*av, args, "axis");
        if (axisText == "+x") axisText = "x";
        if (axisText == "+y") axisText = "y";
        if (axisText == "+z") axisText = "z";
        Vec2 offset{0.0, 0.0};
        if (const Value* value = findKw(args, "offset")) {
            offset = parseVec2Value(*value, args, "offset");
        }
        std::vector<std::vector<Vec2>> savedUVs;
        if (hasUvSel) {
            savedUVs.reserve(object.mesh.faces.size());
            for (const auto& face : object.mesh.faces) savedUVs.push_back(face.uvs);
        }
        if (mode == "box" || mode == "cube" || mode == "smart") {
            MeshKernel::boxProjectUV(object.mesh, scale, offset);
        } else if (mode == "planar") {
            const char axis = parseAxis(axisText, args, "axis");
            MeshKernel::planarProjectUV(object.mesh, axis, scale, offset);
        } else {
            raise("ARGUMENT_ERROR", "mode must be planar or box", args.line,
                  args.column, "planar|box", mode);
        }
        if (hasUvSel) {
            for (std::size_t i = 0; i < object.mesh.faces.size(); ++i) {
                if (uvSel.indices.count(static_cast<int>(i)) == 0) {
                    object.mesh.faces[i].uvs = savedUVs[i];
                }
            }
        }
        const Value* packValue = findKw(args, "pack");
        const bool pack = packValue != nullptr && packValue->isBool() && packValue->asBool();
        if (pack) {
            double padding = 0.02;
            if (const Value* pv = findKw(args, "padding")) {
                padding = requireNumber(*pv, args, "padding");
                if (padding < 0.0 || padding > 0.49) {
                    raise("ARGUMENT_ERROR", "padding must be between 0 and 0.49",
                          args.line, args.column, "0..0.49", std::to_string(padding));
                }
            }
            double minU = 1e300, minV = 1e300, maxU = -1e300, maxV = -1e300;
            for (const auto& face : object.mesh.faces) {
                for (const auto& uv : face.uvs) {
                    minU = std::min(minU, uv.x);
                    maxU = std::max(maxU, uv.x);
                    minV = std::min(minV, uv.y);
                    maxV = std::max(maxV, uv.y);
                }
            }
            const double spanU = maxU - minU;
            const double spanV = maxV - minV;
            const double span = std::max(spanU, spanV);
            if (span > 1e-12) {
                const double fit = (1.0 - 2.0 * padding) / span;
                const double offU = padding + ((1.0 - 2.0 * padding) - spanU * fit) * 0.5 -
                                    minU * fit;
                const double offV = padding + ((1.0 - 2.0 * padding) - spanV * fit) * 0.5 -
                                    minV * fit;
                for (auto& face : object.mesh.faces) {
                    for (auto& uv : face.uvs) {
                        uv.x = uv.x * fit + offU;
                        uv.y = uv.y * fit + offV;
                    }
                }
            }
        }
        out = Value(target);
        return true;
    }
    if (name == "uv_scale") {
        rejectUnknownKw(args, name, {"target", "selection", "scale", "uv", "u", "v"});
        Selection uvSel;
        if (consumeSelection(args, ctx, uvSel)) {
            std::string selName = uvSel.object;
            if (selName.rfind("$", 0) == 0) selName = selName.substr(1);
            ctx.currentObject = selName;
            ctx.state.currentObject = selName;
        }
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        Vec2 scale{1.0, 1.0};
        const Value* value = findKw(args, "scale");
        if (value == nullptr) value = findKw(args, "uv");
        if (value != nullptr) {
            scale = parseVec2Value(*value, args, "scale");
        } else if (hasKw(args, "u") || hasKw(args, "v")) {
            scale.x = doubleArg(args, 0, "u", 1.0, false);
            scale.y = doubleArg(args, 0, "v", 1.0, false);
        } else if (!args.pos.empty()) {
            scale = parseVec2Value(args.pos[0], args, "scale");
        }
        MeshKernel::scaleUVs(object.mesh, scale);
        out = Value(target);
        return true;
    }
    if (name == "uv_flip") {
        rejectUnknownKw(args, name, {"target", "axis"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const std::string axis = stringArg(args, 0, "axis", "u", false);
        for (auto& face : object.mesh.faces) {
            for (Vec2& uv : face.uvs) {
                if (axis == "u" || axis == "x" || axis == "horizontal") {
                    uv.x = 1.0 - uv.x;
                } else {
                    uv.y = 1.0 - uv.y;
                }
            }
        }
        out = Value(target);
        return true;
    }
    if (name == "mark_seam" || name == "seam") {
        rejectUnknownKw(args, name, {"target", "selection", "edge", "edges"});
        Selection seamSel;
        const bool hasSeamSel = consumeSelection(args, ctx, seamSel);
        if (hasSeamSel) {
            std::string selName = seamSel.object;
            if (selName.rfind("$", 0) == 0) selName = selName.substr(1);
            ctx.currentObject = selName;
            ctx.state.currentObject = selName;
        }
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        MeshKernel::EdgeSet edges;
        if (hasSeamSel) {
            validateSelection(seamSel, ctx.doc, target, "edge", args);
            edges = edgeSetFromSelection(seamSel, object.mesh, args);
        } else if (const Value* value = findKw(args, "edges")) {
            Selection sel;
            sel.kind = "edge";
            sel.object = target;
            sel.indices = parseIndexList(*value, args, "edge");
            edges = edgeSetFromSelection(sel, object.mesh, args);
        } else if (const Value* value = findKw(args, "edge")) {
            Selection sel;
            sel.kind = "edge";
            sel.object = target;
            sel.indices = parseIndexList(*value, args, "edge");
            edges = edgeSetFromSelection(sel, object.mesh, args);
        } else if (!args.pos.empty() && args.pos[0].isList()) {
            Selection sel;
            sel.kind = "edge";
            sel.object = target;
            sel.indices = parseIndexList(args.pos[0], args, "edge");
            edges = edgeSetFromSelection(sel, object.mesh, args);
        } else {
            const auto all = MeshKernel::allEdges(object.mesh);
            for (const auto& e : all) edges.insert(e);
        }
        for (const auto& e : edges) MeshKernel::markSeam(object.mesh, e.first, e.second);
        out = Value(target);
        return true;
    }
    if (name == "uv_metrics") {
        rejectUnknownKw(args, name, {"target"});
        const std::string target = consumeTarget(args, ctx, name);
        const SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const MeshKernel::UvMetrics metrics = MeshKernel::computeUvMetrics(object.mesh);
        Value::List list;
        list.emplace_back("average_texel_density=" + std::to_string(metrics.average_texel_density));
        list.emplace_back("min_texel_density=" + std::to_string(metrics.min_texel_density));
        list.emplace_back("max_texel_density=" + std::to_string(metrics.max_texel_density));
        list.emplace_back("uv_coverage=" + std::to_string(metrics.uv_coverage));
        list.emplace_back("out_of_range_faces=" + std::to_string(metrics.out_of_range_faces));
        out = Value(std::move(list));
        return true;
    }
    return false;
}

static bool tryModifiers(const std::string& name, CallArgs& args, EvalContext& ctx,
                         Value& out) {
    if (name == "smooth" || name == "flat" || name == "auto_smooth" ||
        name == "shade_smooth" || name == "shade_flat") {
        rejectUnknownKw(args, name, {"target", "selection", "faces", "angle", "degrees"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        MeshKernel::FaceSet mask;
        const MeshKernel::FaceSet* maskPtr = nullptr;
        Selection sel;
        if (consumeSelection(args, ctx, sel)) {
            validateSelection(sel, ctx.doc, target, "face", args);
            mask = faceSetFromSelection(sel, object.mesh, args);
            maskPtr = &mask;
        }
        if (name == "auto_smooth") {
            double angle = doubleArg(args, 0, "angle", 30.0, false);
            numberAlias(args, {"degrees"}, angle);
            MeshKernel::autoSmooth(object.mesh, angle, maskPtr);
        } else {
            const bool enable = name != "flat" && name != "shade_flat";
            MeshKernel::setSmooth(object.mesh, enable, maskPtr);
        }
        out = Value(target);
        return true;
    }
    if (name == "add_modifier" || name == "mod") {
        rejectUnknownKw(args, name,
                        {"target", "type", "name", "amount", "segments", "levels",
                         "cuts", "axis", "count", "operation", "object", "cutter",
                         "ratio", "thickness", "offset", "mirror_axis", "enabled"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string type = stringArg(args, 0, "type", "", false);
        if (type.empty()) {
            raise("ARGUMENT_ERROR", "add_modifier requires a modifier type",
                  args.line, args.column, "bevel|subsurf|mirror|array|...", "missing");
        }
        Json::Value params = Json::Value::object();
        for (const auto& [key, value] : args.kw) {
            if (key == "target" || key == "type" || key == "name") continue;
            params.set(key, value.toJson());
        }
        const std::string requested = stringArg(args, 1, "name", "", false);
        std::string error;
        std::string addedName;
        if (!MeshKernel::addModifier(object.modifiers, type, params, requested,
                                     &error, &addedName)) {
            raise("OPERATION_ERROR", error.empty() ? "failed to add modifier" : error,
                  args.line, args.column, type, type);
        }
        out = Value(addedName);
        return true;
    }
    if (name == "update_modifier") {
        rejectUnknownKw(args, name,
                        {"target", "name", "amount", "segments", "levels", "cuts",
                         "axis", "count", "operation", "object", "cutter", "ratio",
                         "thickness", "offset", "mirror_axis", "enabled"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string modName = stringArg(args, 0, "name", "", false);
        if (modName.empty()) modName = args.pos.size() > 1 && args.pos[1].isString() ? args.pos[1].asString() : "";
        if (modName.empty()) {
            raise("ARGUMENT_ERROR", "update_modifier requires a modifier name",
                  args.line, args.column, "modifier name", "missing");
        }
        Json::Value params = Json::Value::object();
        for (const auto& [key, value] : args.kw) {
            if (key == "target" || key == "name") continue;
            params.set(key, value.toJson());
        }
        std::string error;
        if (!MeshKernel::updateModifier(object.modifiers, modName, params, &error)) {
            raise("NOT_FOUND", error.empty() ? "modifier not found" : error,
                  args.line, args.column, "modifier", modName);
        }
        out = Value(modName);
        return true;
    }
    if (name == "reorder_modifier") {
        rejectUnknownKw(args, name, {"target", "name", "index", "to"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string modName = stringArg(args, 0, "name", "", false);
        if (modName.empty()) modName = args.pos.size() > 1 && args.pos[1].isString() ? args.pos[1].asString() : "";
        int index = -1;
        if (const Value* v = findKw(args, "index")) index = static_cast<int>(std::lround(requireNumber(*v, args, "index")));
        else if (const Value* v = findKw(args, "to")) index = static_cast<int>(std::lround(requireNumber(*v, args, "to")));
        else if (args.pos.size() > 2) index = static_cast<int>(std::lround(requireNumber(args.pos[2], args, "index")));
        if (modName.empty() || index < 0) {
            raise("ARGUMENT_ERROR", "reorder_modifier requires a name and non-negative index",
                  args.line, args.column);
        }
        std::string error;
        if (!MeshKernel::reorderModifier(object.modifiers, modName, index, &error)) {
            raise("NOT_FOUND", error.empty() ? "modifier not found" : error,
                  args.line, args.column, "modifier", modName);
        }
        out = Value(modName);
        return true;
    }
    if (name == "toggle_modifier") {
        rejectUnknownKw(args, name, {"target", "name", "enabled", "value"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string modName = stringArg(args, 0, "name", "", false);
        if (modName.empty()) modName = args.pos.size() > 1 && args.pos[1].isString() ? args.pos[1].asString() : "";
        bool enabled = true;
        if (const Value* v = findKw(args, "enabled")) {
            if (!v->isBool()) raise("ARGUMENT_ERROR", "enabled must be a bool", args.line, args.column, "bool", v->typeName());
            enabled = v->asBool();
        } else if (const Value* v = findKw(args, "value")) {
            if (!v->isBool()) raise("ARGUMENT_ERROR", "value must be a bool", args.line, args.column, "bool", v->typeName());
            enabled = v->asBool();
        } else if (args.pos.size() > 2) {
            enabled = truthy(args.pos[2]);
        }
        if (modName.empty()) {
            raise("ARGUMENT_ERROR", "toggle_modifier requires a modifier name",
                  args.line, args.column, "modifier name", "missing");
        }
        std::string error;
        if (!MeshKernel::setModifierEnabled(object.modifiers, modName, enabled, &error)) {
            raise("NOT_FOUND", error.empty() ? "modifier not found" : error,
                  args.line, args.column, "modifier", modName);
        }
        out = Value(modName);
        return true;
    }
    if (name == "apply_modifiers") {
        rejectUnknownKw(args, name, {"target"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string error;
        MeshKernel::Mesh evaluated;
        if (!MeshKernel::applyModifiers(object.mesh, object.modifiers, evaluated,
                                        &error)) {
            raise("OPERATION_ERROR",
                  error.empty() ? "failed to apply modifiers" : error, args.line,
                  args.column);
        }
        object.mesh = std::move(evaluated);
        object.modifiers.modifiers.clear();
        out = Value(target);
        return true;
    }
    if (name == "remove_modifier") {
        rejectUnknownKw(args, name, {"target", "name"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const std::string modName = stringArg(args, 0, "name", "", true);
        std::string error;
        if (!MeshKernel::removeModifier(object.modifiers, modName, &error)) {
            raise("NOT_FOUND", error.empty() ? "modifier not found" : error,
                  args.line, args.column, "modifier", modName,
                  nearestName(modName, [&] {
                      std::vector<std::string> names;
                      for (const auto& m : object.modifiers.modifiers) names.push_back(m.name);
                      return names;
                  }()));
        }
        out = Value(target);
        return true;
    }
    if (name == "modifiers" || name == "list_modifiers") {
        rejectUnknownKw(args, name, {"target"});
        std::string target = ctx.currentObject;
        if (!args.pos.empty() && args.pos[0].isString()) {
            target = args.pos[0].asString();
        } else if (const Value* kw = findKw(args, "target")) {
            target = requireString(*kw, args, "target");
        }
        const SceneObject& object =
            requireObject(ctx.doc, target, args.line, args.column);
        Value::List list;
        for (const auto& modifier : object.modifiers.modifiers) {
            list.emplace_back(modifier.name + ":" + modifier.type +
                              (modifier.enabled ? ":on" : ":off"));
        }
        out = Value(std::move(list));
        return true;
    }
    if (name == "boolean") {
        rejectUnknownKw(args, name,
                        {"target", "cutter", "other", "with", "operation", "op",
                         "keep_cutter", "apply"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        std::string cutter = stringArg(args, 0, "cutter", "", false);
        if (cutter.empty()) cutter = stringArg(args, 0, "other", "", false);
        if (cutter.empty()) cutter = stringArg(args, 0, "with", "", false);
        if (cutter.empty() && !args.pos.empty() && args.pos[0].isString()) {
            cutter = args.pos[0].asString();
        }
        if (cutter.empty()) {
            raise("ARGUMENT_ERROR", "boolean requires a cutter object",
                  args.line, args.column, "object", "missing");
        }
        if (cutter == target) {
            raise("ARGUMENT_ERROR", "boolean cutter must differ from target",
                  args.line, args.column);
        }
        const SceneObject& cutterObject =
            requireObject(ctx.doc, cutter, args.line, args.column);
        std::string op = stringArg(args, 1, "operation", "", false);
        if (op.empty()) op = stringArg(args, 1, "op", "difference", false);
        if (op == "subtract") op = "difference";
        if (op == "intersection") op = "intersect";
        std::string error;
        MeshKernel::Mesh result =
            MeshKernel::booleanMesh(object.mesh, cutterObject.mesh, op, &error);
        if (!error.empty()) {
            raise("OPERATION_ERROR", error, args.line, args.column);
        }
        object.mesh = std::move(result);
        const bool keep = boolArg(args, 2, "keep_cutter", false);
        if (!keep && args.kw.count("operation") == 0 &&
            args.kw.count("op") == 0 && args.pos.size() > 2 &&
            args.pos[2].isBool()) {
            // Positional third argument is keep_cutter; handled by boolArg above.
        }
        if (!keep) {
            ctx.doc.objects.erase(cutter);
            for (auto& [otherName, other] : ctx.doc.objects) {
                (void)otherName;
                other.children.erase(cutter);
            }
        }
        out = Value(target);
        return true;
    }
    return false;
}

static bool tryScene(const std::string& name, CallArgs& args, EvalContext& ctx,
                     Value& out) {
    if (name == "rename" || name == "rename_object") {
        rejectUnknownKw(args, name, {"target", "name"});
        const std::string target = consumeTarget(args, ctx, name);
        const std::string next = stringArg(args, 0, "name", "", true);
        if (next == target) {
            out = Value(target);
            return true;
        }
        if (ctx.doc.objects.count(next) != 0) {
            raise("ALREADY_EXISTS", "object '" + next + "' already exists",
                  args.line, args.column, "unique name", next);
        }
        if (!validResourceName(next)) {
            raise("ARGUMENT_ERROR", "invalid object name '" + next + "'",
                  args.line, args.column);
        }
        SceneObject moved = std::move(ctx.doc.objects[target]);
        ctx.doc.objects.erase(target);
        moved.name = next;
        for (auto& [otherName, other] : ctx.doc.objects) {
            (void)otherName;
            if (other.parent == target) other.parent = next;
            if (other.children.erase(target) != 0) other.children.insert(next);
        }
        ctx.doc.objects[next] = std::move(moved);
        for (auto& [nameKey, child] : ctx.doc.objects) {
            (void)nameKey;
            auto it = child.sockets.find(target);
            (void)it;
        }
        out = Value(setCurrentObject(ctx, next));
        return true;
    }
    if (name == "duplicate") {
        rejectUnknownKw(args, name, {"target", "name"});
        const std::string target = consumeTarget(args, ctx, name);
        const SceneObject& source =
            requireObject(ctx.doc, target, args.line, args.column);
        std::string next = stringArg(args, 0, "name", "", false);
        if (next.empty()) next = uniqueObjectName(ctx.doc, target + "_copy", "Object");
        if (ctx.doc.objects.count(next) != 0) {
            raise("ALREADY_EXISTS", "object '" + next + "' already exists",
                  args.line, args.column);
        }
        SceneObject copy = source;
        copy.name = next;
        copy.parent.clear();
        ctx.doc.objects[next] = std::move(copy);
        out = Value(setCurrentObject(ctx, next));
        return true;
    }
    if (name == "inst" || name == "instance") {
        rejectUnknownKw(args, name, {"name", "source", "position"});
        std::string next = stringArg(args, 0, "name", "", false);
        std::string sourceName = stringArg(args, 1, "source", "", false);
        if (next.empty() || sourceName.empty()) {
            raise("ARGUMENT_ERROR", "inst expects a new object name and a source object",
                  args.line, args.column, "inst(\"copy\", \"prototype\")", "missing");
        }
        if (next == sourceName) {
            raise("ALREADY_EXISTS", "instance source and name must differ",
                  args.line, args.column, "unique name", next);
        }
        const SceneObject& source =
            requireObject(ctx.doc, sourceName, args.line, args.column);
        if (ctx.doc.objects.count(next) != 0) {
            raise("ALREADY_EXISTS", "object '" + next + "' already exists",
                  args.line, args.column, "unique name", next);
        }
        SceneObject copy = source;
        copy.name = next;
        copy.parent.clear();
        if (const Value* pv = findKw(args, "position")) {
            const Vec3 offset = parseVec3Value(*pv, args, "position");
            for (Vec3& position : copy.mesh.positions) position = position + offset;
        }
        ctx.doc.objects[next] = std::move(copy);
        out = Value(setCurrentObject(ctx, next));
        return true;
    }
    if (name == "delete_object" || name == "remove" || name == "delete") {
        rejectUnknownKw(args, name, {"target", "name"});
        std::string target;
        if (const Value* kw = findKw(args, "target")) {
            target = requireString(*kw, args, "target");
        } else if (const Value* kw = findKw(args, "name")) {
            target = requireString(*kw, args, "name");
        } else if (!args.pos.empty() && args.pos[0].isString()) {
            target = args.pos[0].asString();
        } else {
            target = ctx.currentObject;
        }
        requireObject(ctx.doc, target, args.line, args.column);
        ctx.doc.objects.erase(target);
        for (auto& [otherName, other] : ctx.doc.objects) {
            (void)otherName;
            other.children.erase(target);
            if (other.parent == target) other.parent.clear();
        }
        if (ctx.currentObject == target) {
            ctx.currentObject.clear();
            ctx.state.currentObject.clear();
            if (!ctx.doc.objects.empty()) {
                setCurrentObject(ctx, ctx.doc.objects.begin()->first);
            }
        }
        out = Value(true);
        return true;
    }
    if (name == "parent" || name == "set_parent") {
        rejectUnknownKw(args, name, {"target", "parent"});
        const std::string childName = consumeTarget(args, ctx, name);
        std::string parentName = stringArg(args, 0, "parent", "", false);
        if (parentName.empty() && !args.pos.empty() && args.pos[0].isString()) {
            parentName = args.pos[0].asString();
        }
        if (parentName.empty()) {
            raise("ARGUMENT_ERROR", name + " requires a parent object",
                  args.line, args.column, "parent", "missing");
        }
        SceneObject& child =
            requireObject(ctx.doc, childName, args.line, args.column);
        requireObject(ctx.doc, parentName, args.line, args.column);
        if (parentName == childName) {
            raise("ARGUMENT_ERROR", "an object cannot parent itself", args.line,
                  args.column);
        }
        if (!child.parent.empty()) {
            auto old = ctx.doc.objects.find(child.parent);
            if (old != ctx.doc.objects.end()) old->second.children.erase(childName);
        }
        child.parent = parentName;
        ctx.doc.objects[parentName].children.insert(childName);
        if (documentHasCycle(ctx.doc)) {
            ctx.doc.objects[parentName].children.erase(childName);
            child.parent.clear();
            raise("OPERATION_ERROR", "parenting would create a cycle", args.line,
                  args.column);
        }
        out = Value(childName);
        return true;
    }
    if (name == "unparent") {
        rejectUnknownKw(args, name, {"target"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& child = requireObject(ctx.doc, target, args.line, args.column);
        if (!child.parent.empty()) {
            auto old = ctx.doc.objects.find(child.parent);
            if (old != ctx.doc.objects.end()) old->second.children.erase(target);
            child.parent.clear();
        }
        out = Value(target);
        return true;
    }
    if (name == "tag") {
        rejectUnknownKw(args, name, {"target", "tag", "tags"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        if (const Value* kw = findKw(args, "tags")) {
            if (!kw->isList()) {
                raise("ARGUMENT_ERROR", "tags must be a list", args.line, args.column);
            }
            for (const Value& item : kw->asList()) {
                object.tags.insert(requireString(item, args, "tags"));
            }
        } else if (!args.pos.empty()) {
            if (args.pos[0].isList()) {
                for (const Value& item : args.pos[0].asList()) {
                    object.tags.insert(requireString(item, args, "tag"));
                }
            } else {
                object.tags.insert(stringArg(args, 0, "tag", "", true));
            }
        } else {
            object.tags.insert(stringArg(args, 0, "tag", "", true));
        }
        out = Value(target);
        return true;
    }
    if (name == "untag") {
        rejectUnknownKw(args, name, {"target", "tag"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        object.tags.erase(stringArg(args, 0, "tag", "", true));
        out = Value(target);
        return true;
    }
    if (name == "visible" || name == "set_visible") {
        rejectUnknownKw(args, name, {"target", "visible", "value"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        if (const Value* value = findKw(args, "visible")) {
            if (!value->isBool()) {
                raise("ARGUMENT_ERROR", "visible must be a bool", args.line, args.column);
            }
            object.visible = value->asBool();
        } else if (const Value* value = findKw(args, "value")) {
            if (!value->isBool()) {
                raise("ARGUMENT_ERROR", "visible must be a bool", args.line, args.column);
            }
            object.visible = value->asBool();
        } else {
            object.visible = boolArg(args, 0, "visible", true);
        }
        out = Value(object.visible);
        return true;
    }
    if (name == "collection") {
        rejectUnknownKw(args, name, {"target", "name"});
        const std::string target = consumeTarget(args, ctx, name);
        SceneObject& object = requireObject(ctx.doc, target, args.line, args.column);
        const std::string collection = stringArg(args, 0, "name", "Default", false);
        object.collection = collection;
        ctx.doc.collections[collection].insert(target);
        for (auto& [key, members] : ctx.doc.collections) {
            (void)key;
            if (key != collection) members.erase(target);
        }
        out = Value(target);
        return true;
    }
    if (name == "lod") {
        rejectUnknownKw(args, name,
                        {"target", "name", "levels", "ratio", "ratios", "count",
                         "preserve_uv"});
        std::string firstPos;
        if (!args.pos.empty() && args.pos[0].isString()) firstPos = args.pos[0].asString();
        std::string base;
        std::string target;
        const bool firstExists = !firstPos.empty() && ctx.doc.objects.count(firstPos) != 0;
        if (hasKw(args, "name")) {
            base = requireString(*findKw(args, "name"), args, "name");
            if (hasKw(args, "target")) target = requireString(*findKw(args, "target"), args, "target");
            else if (firstExists) target = firstPos;
            else target = ctx.currentObject;
        } else if (!firstPos.empty() && firstExists && !hasKw(args, "target")) {
            target = firstPos;
            base = target;
            if (args.pos.size() >= 2) args.pos.erase(args.pos.begin());
        } else if (!firstPos.empty()) {
            base = firstPos;
            if (hasKw(args, "target")) target = requireString(*findKw(args, "target"), args, "target");
            else target = ctx.currentObject;
        } else {
            target = ctx.currentObject;
            base = target;
        }
        const std::string sourceName =
            requireObject(ctx.doc, target, args.line, args.column).name;
        const SceneObject source = ctx.doc.objects.at(sourceName);
        std::vector<double> ratios;
        if (const Value* r = findKw(args, "ratios")) {
            if (r->isNumber()) {
                ratios.push_back(r->asNumber());
            } else if (r->isList()) {
                for (const Value& item : r->asList()) {
                    if (!item.isNumber()) {
                        raise("ARGUMENT_ERROR", "ratios must be numbers", args.line,
                              args.column, "list[number]", item.typeName());
                    }
                    ratios.push_back(item.asNumber());
                }
            } else {
                raise("ARGUMENT_ERROR", "ratios must be a list of numbers", args.line,
                      args.column, "list[number]", r->typeName());
            }
        }
        int levels = 0;
        if (!ratios.empty()) {
            levels = static_cast<int>(ratios.size());
        } else {
            levels = intArg(args, 0, "levels", 2, false, name);
            if (levels == 0) levels = intArg(args, 1, "count", 2, false, name);
        }
        if (levels < 0 || levels > 6) {
            raise("ARGUMENT_ERROR", "levels must be between 0 and 6", args.line,
                  args.column);
        }
        const double ratio = doubleArg(args, 1, "ratio", 0.5, false);
        if (base.empty()) base = sourceName;
        Value::List names;
        for (int level = 1; level <= levels; ++level) {
            std::string nameNext;
            if (base == sourceName && ratios.empty()) {
                nameNext = sourceName + "_lod_" + std::to_string(level);
            } else if (hasKw(args, "name") || base != sourceName) {
                nameNext = base + "_" + std::to_string(level);
            } else {
                nameNext = base + "_lod_" + std::to_string(level);
            }
            if (ctx.doc.objects.count(nameNext) != 0) {
                raise("ALREADY_EXISTS", "object '" + nameNext + "' already exists",
                      args.line, args.column);
            }
            SceneObject lod = source;
            lod.name = nameNext;
            lod.lod_level = level;
            lod.parent.clear();
            const double r = ratios.empty() ? std::pow(ratio, static_cast<double>(level))
                                            : ratios[static_cast<std::size_t>(level - 1)];
            lod.mesh = MeshKernel::generateLod(source.mesh, r);
            ctx.doc.objects[nameNext] = std::move(lod);
            names.emplace_back(nameNext);
        }
        out = Value(std::move(names));
        return true;
    }
    if (name == "collision" || name == "make_collision") {
        rejectUnknownKw(args, name, {"target", "type", "name", "source"});
        std::string firstPos;
        if (!args.pos.empty() && args.pos[0].isString()) firstPos = args.pos[0].asString();
        std::string target;
        std::string collisionName;
        const bool firstExists = !firstPos.empty() && ctx.doc.objects.count(firstPos) != 0;
        if (hasKw(args, "source")) {
            target = requireString(*findKw(args, "source"), args, "source");
            collisionName = hasKw(args, "name") ? requireString(*findKw(args, "name"), args, "name") : firstPos;
        } else if (hasKw(args, "target")) {
            target = requireString(*findKw(args, "target"), args, "target");
            collisionName = hasKw(args, "name") ? requireString(*findKw(args, "name"), args, "name") : firstPos;
        } else if (!firstPos.empty() && firstExists) {
            target = firstPos;
            collisionName = hasKw(args, "name") ? requireString(*findKw(args, "name"), args, "name") : "";
        } else if (!firstPos.empty()) {
            collisionName = firstPos;
            target = ctx.currentObject;
        } else {
            target = ctx.currentObject;
            collisionName = hasKw(args, "name") ? requireString(*findKw(args, "name"), args, "name") : "";
        }
        const std::string canonicalTarget = requireObject(ctx.doc, target, args.line, args.column).name;
        const SceneObject source = ctx.doc.objects.at(canonicalTarget);
        target = canonicalTarget;
        std::string type = stringArg(args, 0, "type", "box", false);
        if (type == "trimesh") type = "mesh";
        if (type != "box" && type != "convex" && type != "mesh") {
            raise("ARGUMENT_ERROR", "unknown collision type '" + type + "'", args.line,
                  args.column, "box|convex|mesh", type);
        }
        if (collisionName.empty()) collisionName = target + "_collision";
        if (ctx.doc.objects.count(collisionName) != 0) {
            raise("ALREADY_EXISTS", "object '" + collisionName + "' already exists",
                  args.line, args.column);
        }
        SceneObject proxy = source;
        proxy.name = collisionName;
        proxy.collision = true;
        proxy.collision_source = target;
        proxy.parent.clear();
        proxy.modifiers.modifiers.clear();
        proxy.tags.insert("collision");
        proxy.mesh = MeshKernel::collisionProxy(source.mesh, type);
        ctx.doc.objects[collisionName] = std::move(proxy);
        out = Value(collisionName);
        return true;
    }
    if (name == "validate") {
        rejectUnknownKw(args, name, {"target", "profile", "overrides"});
        std::string target;
        if (const Value* kw = findKw(args, "target")) {
            target = requireString(*kw, args, "target");
        } else if (!args.pos.empty() && args.pos[0].isString()) {
            target = args.pos[0].asString();
        }
        if (!target.empty()) requireObject(ctx.doc, target, args.line, args.column);
        const std::string profile =
            stringArg(args, 0, "profile", ctx.doc.profile, false);
        Json::Value overrides = ctx.doc.overrides;
        if (const Value* value = findKw(args, "overrides")) {
            overrides = value->toJson();
        }
        const auto findings = validateDocument(ctx.doc, profile, overrides);
        Value::List list;
        for (const Finding& finding : findings) {
            if (!target.empty() && finding.entity != target && finding.entity != "*" &&
                finding.entity != "document") {
                continue;
            }
            std::string line = std::string(severityName(finding.severity)) + " " +
                               finding.rule;
            if (!finding.entity.empty()) line += " " + finding.entity;
            if (finding.has_measured) {
                line += " measured=" + std::to_string(finding.measured);
            }
            if (finding.has_threshold) {
                line += " threshold=" + std::to_string(finding.threshold);
            }
            if (!finding.hint.empty()) line += " hint=" + finding.hint;
            list.emplace_back(std::move(line));
        }
        out = Value(std::move(list));
        return true;
    }
    if (name == "stats") {
        rejectUnknownKw(args, name, {});
        const Json::Value stats = documentStats(ctx.doc);
        Value::List list;
        if (stats.isObject()) {
            for (const auto& [key, value] : stats.asObject()) {
                if (value.isNumber()) {
                    list.emplace_back(key + "=" +
                                      std::to_string(value.asNumber()));
                } else if (value.isString()) {
                    list.emplace_back(key + "=" + value.asString());
                } else if (value.isBool()) {
                    list.emplace_back(key + "=" + (value.asBool() ? "true" : "false"));
                }
            }
        }
        out = Value(std::move(list));
        return true;
    }
    if (name == "checkpoint" || name == "undo" || name == "redo" ||
        name == "rollback" || name == "reset") {
        rejectUnknownKw(args, name, {"message", "name", "steps", "to"});
        std::string argument;
        if (const Value* message = findKw(args, "message")) {
            argument = requireString(*message, args, "message");
        } else if (const Value* label = findKw(args, "name")) {
            argument = requireString(*label, args, "name");
        } else if (!args.pos.empty() && args.pos[0].isString()) {
            argument = args.pos[0].asString();
        } else if (!args.pos.empty() && args.pos[0].isNumber()) {
            argument = std::to_string(static_cast<long long>(args.pos[0].asNumber()));
        }
        if (!ctx.state.history) {
            raise("UNSUPPORTED", name + " is unavailable in this runtime", args.line,
                  args.column);
        }
        std::string error;
        if (!ctx.state.history(name, argument, error)) {
            raise("OPERATION_ERROR", error.empty() ? name + " failed" : error,
                  args.line, args.column);
        }
        out = Value(true);
        return true;
    }
    if (name == "str" || name == "string") {
        rejectUnknownKw(args, name, {"value"});
        const Value* value = findKw(args, "value");
        if (value == nullptr && !args.pos.empty()) value = &args.pos[0];
        if (value == nullptr) {
            raise("ARGUMENT_ERROR", name + " expects a value", args.line, args.column);
        }
        out = Value(valueToString(*value));
        return true;
    }
    if (name == "format") {
        rejectUnknownKw(args, name, {"template", "text", "value"});
        const Value* tmpl = findKw(args, "template");
        if (tmpl == nullptr) tmpl = findKw(args, "text");
        if (tmpl == nullptr && !args.pos.empty()) tmpl = &args.pos[0];
        if (tmpl == nullptr || !tmpl->isString()) {
            raise("ARGUMENT_ERROR", "format expects a template string", args.line,
                  args.column, "string");
        }
        const std::string& pattern = tmpl->asString();
        std::string result;
        std::size_t autoIndex = 0;
        std::size_t valueIndex = 0;
        auto nextValue = [&]() -> const Value* {
            if (1 + valueIndex < args.pos.size()) return &args.pos[1 + valueIndex++];
            return nullptr;
        };
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            if (pattern[i] == '%' && i + 1 < pattern.size()) {
                std::size_t j = i + 1;
                std::string precision;
                if (pattern[j] == '.') {
                    ++j;
                    while (j < pattern.size() &&
                           std::isdigit(static_cast<unsigned char>(pattern[j]))) {
                        precision.push_back(pattern[j++]);
                    }
                }
                while (j < pattern.size() && (pattern[j] == 'l' || pattern[j] == 'h')) ++j;
                if (j < pattern.size() &&
                    (pattern[j] == 's' || pattern[j] == 'd' || pattern[j] == 'i' ||
                     pattern[j] == 'f' || pattern[j] == 'g')) {
                    const char spec = pattern[j];
                    const Value* value = nextValue();
                    if (spec == 'f') {
                        const double number = value != nullptr && value->isNumber()
                                                  ? value->asNumber()
                                                  : 0.0;
                        char buffer[64];
                        const std::string fmt = "%." + (precision.empty() ? std::string("6") : precision) + "f";
                        std::snprintf(buffer, sizeof(buffer), fmt.c_str(), number);
                        result += buffer;
                    } else if (spec == 'd' || spec == 'i') {
                        const double number = value != nullptr && value->isNumber()
                                                  ? value->asNumber()
                                                  : 0.0;
                        result += std::to_string(static_cast<long long>(std::llround(number)));
                    } else if (spec == 'g') {
                        const double number = value != nullptr && value->isNumber()
                                                  ? value->asNumber()
                                                  : 0.0;
                        result += valueToString(Value(number));
                    } else if (value != nullptr) {
                        result += valueToString(*value);
                    }
                    i = j;
                    continue;
                }
            }
            if (pattern[i] == '{') {
                const std::size_t close = pattern.find('}', i + 1);
                if (close != std::string::npos) {
                    const std::string inner = pattern.substr(i + 1, close - i - 1);
                    std::size_t index = autoIndex++;
                    if (!inner.empty()) {
                        try { index = static_cast<std::size_t>(std::stoul(inner)); }
                        catch (const std::exception&) { index = autoIndex - 1; }
                    }
                    if (1 + index < args.pos.size()) {
                        result += valueToString(args.pos[1 + index]);
                    } else {
                        result += "{}";
                    }
                    i = close;
                    continue;
                }
            }
            result.push_back(pattern[i]);
        }
        out = Value(result);
        return true;
    }
    if (name == "sin" || name == "cos" || name == "tan" || name == "asin" ||
        name == "acos" || name == "atan" || name == "sqrt" || name == "abs" ||
        name == "floor" || name == "ceil" || name == "round" || name == "radians" ||
        name == "degrees" || name == "sign") {
        rejectUnknownKw(args, name, {"x", "value"});
        const Value* value = findKw(args, "x");
        if (value == nullptr) value = findKw(args, "value");
        if (value == nullptr && !args.pos.empty()) value = &args.pos[0];
        if (value == nullptr) {
            raise("ARGUMENT_ERROR", name + " requires a number", args.line, args.column);
        }
        const double x = requireNumber(*value, args, name);
        double r = 0.0;
        if (name == "sin") r = std::sin(x);
        else if (name == "cos") r = std::cos(x);
        else if (name == "tan") r = std::tan(x);
        else if (name == "asin") r = std::asin(x);
        else if (name == "acos") r = std::acos(x);
        else if (name == "atan") r = std::atan(x);
        else if (name == "sqrt") {
            if (x < 0.0) raise("ARGUMENT_ERROR", "sqrt of negative number", args.line,
                               args.column);
            r = std::sqrt(x);
        } else if (name == "abs") r = std::fabs(x);
        else if (name == "floor") r = std::floor(x);
        else if (name == "ceil") r = std::ceil(x);
        else if (name == "round") r = std::round(x);
        else if (name == "radians") r = x * std::numbers::pi / 180.0;
        else if (name == "degrees") r = x * 180.0 / std::numbers::pi;
        else r = (x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : 0.0));
        out = Value(r);
        return true;
    }
    if (name == "pi") {
        rejectUnknownKw(args, name, {});
        out = Value(std::numbers::pi);
        return true;
    }
    if (name == "atan2" || name == "pow" || name == "min" || name == "max" ||
        name == "lerp") {
        rejectUnknownKw(args, name, {"a", "b", "x", "y", "z", "t"});
        auto numberAt = [&](std::size_t index, const char* key) -> double {
            if (const Value* kw = findKw(args, key)) return requireNumber(*kw, args, key);
            if (index < args.pos.size()) return requireNumber(args.pos[index], args, key);
            raise("ARGUMENT_ERROR", name + " requires two numbers", args.line, args.column);
        };
        double r = 0.0;
        if (name == "pow") {
            r = std::pow(numberAt(0, "x"), numberAt(1, "y"));
        } else if (name == "atan2") {
            r = std::atan2(numberAt(0, "y"), numberAt(1, "x"));
        } else if (name == "min" || name == "max") {
            if (args.pos.size() == 1 && args.pos[0].isList()) {
                const auto& list = args.pos[0].asList();
                if (list.empty()) raise("ARGUMENT_ERROR", name + " requires values",
                                        args.line, args.column);
                r = requireNumber(list[0], args, name);
                for (const Value& item : list) {
                    const double v = requireNumber(item, args, name);
                    r = name == "min" ? std::min(r, v) : std::max(r, v);
                }
            } else {
                r = numberAt(0, "a");
                const double b = numberAt(1, "b");
                r = name == "min" ? std::min(r, b) : std::max(r, b);
            }
        } else {
            const double a = numberAt(0, "a");
            const double b = numberAt(1, "b");
            const Value* tv = findKw(args, "t");
            if (tv == nullptr && args.pos.size() > 2) tv = &args.pos[2];
            if (tv == nullptr) raise("ARGUMENT_ERROR", "lerp requires a, b, and t",
                                     args.line, args.column);
            const double t = requireNumber(*tv, args, "t");
            r = a + (b - a) * t;
        }
        out = Value(r);
        return true;
    }
    return false;
}

static const std::vector<std::string>& allBuiltinNames() {
    static const std::vector<std::string> names = {
        "box",          "plane",        "circle",      "polygon",
        "cylinder",     "cone",         "loft",        "revolve",
        "sweep",        "sphere",       "icosphere",
        "torus",        "move",         "translate",   "rot",
        "on",
        "rotate",       "scale",        "mirror",      "align",
        "align_z0",     "snap",         "extrude",     "inset",
        "bevel",        "subdivide",    "triangulate", "flip",
        "recalc_normals", "recalc",     "join",        "separate",
        "material",     "mat",          "assign_material",
        "select",       "deselect",     "clear_selection",
        "save_selection", "current_selection", "selection",
        "uv_unwrap",    "unwrap",       "uv_project",  "uv_scale",
        "uv_flip",      "mark_seam",    "seam",        "uv_metrics",
        "add_modifier", "mod",           "apply_modifiers",
        "remove_modifier", "update_modifier", "reorder_modifier",
        "toggle_modifier", "modifiers", "list_modifiers",
        "boolean",      "rename",       "rename_object", "duplicate",
        "inst",         "instance",
        "delete_object", "remove",      "delete",      "parent",
        "set_parent",   "unparent",     "tag",         "untag",
        "visible",      "set_visible",  "collection",  "lod",
        "collision",    "make_collision", "validate",  "stats",
        "checkpoint",   "undo",         "redo",        "rollback",
        "reset",        "range",        "len",         "expect",
        "str",          "string",       "format",      "sin",
        "cos",          "tan",          "asin",        "acos",
        "atan",         "atan2",        "sqrt",        "pow",
        "abs",          "min",          "max",         "floor",
        "ceil",         "round",        "lerp",        "pi",
        "radians",      "degrees",      "sign",
        "units",        "save",         "recall",      "get_selection",
        "profile",      "cad",          "intent",      "smooth",
        "flat",
        "shade_smooth", "shade_flat",   "auto_smooth",
    };
    return names;
}

static Value callBuiltin(const std::string& name, CallArgs args, EvalContext& ctx) {
    Value out;
    if (tryCore(name, args, ctx, out)) return out;
    if (tryPrimitive(name, args, ctx, out)) return out;
    if (tryTransform(name, args, ctx, out)) return out;
    if (tryEdit(name, args, ctx, out)) return out;
    if (tryMaterial(name, args, ctx, out)) return out;
    if (trySelection(name, args, ctx, out)) return out;
    if (tryUv(name, args, ctx, out)) return out;
    if (tryModifiers(name, args, ctx, out)) return out;
    if (tryScene(name, args, ctx, out)) return out;
    raise("UNKNOWN_OPERATION", "unknown operation '" + name + "'", args.line,
          args.column, "builtin", name, nearestName(name, allBuiltinNames()));
}

std::vector<std::string> builtinNames() { return allBuiltinNames(); }

std::string grammarText() {
    return R"(Program: statements separated by newlines.
Statement: expression | name = expression | def name(params) = expression
Expression: literal | variable | list | call | unary | binary | conditional
  Literals: numbers, "strings", true, false, [items...]
  Lists: [expr, ...] and [expr for x in iterable if condition]
  Operators: + - * / % == != < <= > >= and or not
             | (selection union / pipe), & (selection intersect),
             - (selection subtract)
  Conditional: if cond then a else b | a if cond else b
  Call: name(positional, ..., key=value, ...)
  Pipe: value | operation(args...) injects value as the first argument
  Lambda-style macro: def name(a, b=default) = expression
Selections: select(target, [indices]) or select(target, faces=[...]);
  saved selections can be combined with | & -.
History: checkpoint, undo, redo, rollback, reset use the runtime history bridge.
)";
}

std::string suggestionsFor(const std::string& name) {
    std::vector<std::string> candidates = allBuiltinNames();
    return nearestName(name, candidates, 3);
}

EvalOutcome evaluate(const std::string& source, Document& document,
                     RuntimeState& state) {
    EvalOutcome outcome;
    try {
        Lexer lexer(source);
        Parser parser(lexer.tokenize());
        std::vector<Stmt> program = parser.parseProgram();
        EvalContext ctx{document, state};
        ctx.currentObject = state.currentObject;
        Value last;
        for (const Stmt& statement : program) {
            last = evalStmt(statement, ctx);
        }
        state.currentObject = ctx.currentObject;
        outcome.ok = true;
        outcome.value = last;
        return outcome;
    } catch (const Fail& fail) {
        outcome.ok = false;
        outcome.error.code = fail.code;
        outcome.error.message = fail.message;
        outcome.error.hasLine = fail.hasPosition;
        outcome.error.line = fail.line;
        outcome.error.hasColumn = fail.hasPosition;
        outcome.error.column = fail.column;
        outcome.error.expected = fail.expected;
        outcome.error.found = fail.found;
        outcome.error.suggestion = fail.suggestion;
        outcome.error.topic = fail.topic;
        if (outcome.error.topic.empty()) {
            if (outcome.error.code == "PARSE_ERROR" || outcome.error.code == "LEX_ERROR") {
                outcome.error.topic = "syntax";
            } else if (outcome.error.code == "ARGUMENT_ERROR") {
                outcome.error.topic = "arguments";
            } else if (outcome.error.code == "UNKNOWN_OPERATION") {
                outcome.error.topic = "language";
            }
        }
        return outcome;
    } catch (const std::exception& error) {
        outcome.ok = false;
        outcome.error.code = "EVAL_ERROR";
        outcome.error.message = error.what();
        return outcome;
    }
}

}  // namespace hypr3d::Lang
