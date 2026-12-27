#include "hypr3d/hypr3d.hpp"

namespace hypr3d {

const char* version() noexcept {
    return "0.1.0";
}

std::string greet(const std::string& name) {
    return "Hello, " + name + "!";
}

}  // namespace hypr3d
