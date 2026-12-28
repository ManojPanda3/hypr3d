#pragma once

#include "hypr3d/document.hpp"

#include <vector>

namespace hypr3d {

enum class Severity { Error, Warning, Info };

struct Finding {
    std::string entity;
    std::string rule;
    Severity severity = Severity::Error;
    bool has_measured = false;
    double measured = 0.0;
    bool has_threshold = false;
    double threshold = 0.0;
    std::string hint;
};

const char* severityName(Severity severity);
Json::Value findingToJson(const Finding& finding);
std::vector<Finding> validateDocument(const Document& doc,
                                      const std::string& profile = "",
                                      const Json::Value& overrides = Json::Value::object());
Json::Value findingsToJson(const std::vector<Finding>& findings);

}  // namespace hypr3d
