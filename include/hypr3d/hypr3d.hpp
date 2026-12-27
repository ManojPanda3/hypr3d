#pragma once

#include "hypr3d/json.hpp"
#include "hypr3d/util.hpp"

#include <string>

namespace hypr3d {

/// Returns the library version string.
const char* version() noexcept;

/// Returns a greeting for the given name.
std::string greet(const std::string& name);

}  // namespace hypr3d
