#pragma once

#include "hypr3d/document.hpp"
#include "hypr3d/json.hpp"
#include "hypr3d/lang.hpp"

#include <map>
#include <string>
#include <vector>

namespace hypr3d {

/// Stateful modeling session used by the CLI and MCP transports.
class Session {
public:
    explicit Session(std::string root);

    Json::Value call(const std::string& tool, const Json::Value& args);

    const Document& document() const { return doc_; }
    Document& document() { return doc_; }
    const std::string& root() const { return root_; }

private:
    std::string root_;
    Document doc_;
    Lang::RuntimeState state_;
    std::vector<Document> history_;
    std::size_t historyIndex_ = 0;
    std::map<std::string, Document> checkpoints_;

    Json::Value create(const Json::Value& args);
    Json::Value read(const Json::Value& args);
    Json::Value update(const Json::Value& args);
    Json::Value remove(const Json::Value& args);
    Json::Value run(const Json::Value& args);
    Json::Value render(const Json::Value& args);
    Json::Value exportFile(const Json::Value& args);
    Json::Value spec(const Json::Value& args);

    void pushHistory();
    bool historyCommand(const std::string& command, const std::string& argument,
                        std::string& error);
    bool applyScript(const std::string& script, Document& doc, Lang::RuntimeState& state,
                     std::vector<std::pair<std::string, std::string>>& pendingHistory,
                     Json::Value& errorOut);
    bool applyProps(Document& doc, SceneObject& object, const Json::Value& props,
                    std::string& code, std::string& message);
    bool applyOps(Document& doc, const std::string& objectName, const Json::Value& ops,
                  std::string& code, std::string& message);
    std::string resolveObjectName(const Document& doc, const std::string& target) const;
    std::string uniqueName(const Document& doc, const std::string& requested,
                           const std::string& prefix) const;

    static Json::Value ok(const Json::Value& result);
    static Json::Value fail(const std::string& code, const std::string& message);
    static Json::Value fail(const Lang::Error& error);
    static Json::Value errorJson(const std::string& code, const std::string& message,
                                 const std::string& field);
};

/// Returns the eight tool definitions with JSON input schemas.
Json::Value toolDefinitions();
std::size_t toolSchemaBytes();

/// Runs the newline-delimited JSON-RPC 2.0 MCP server on stdin/stdout.
int runMcpServer(const std::string& root);

}  // namespace hypr3d
