#include "hypr3d/hypr3d.hpp"

#include <cassert>
#include <iostream>

int main() {
    assert(hypr3d::greet("world") == "Hello, world!");
    assert(hypr3d::greet("hypr3d") == "Hello, hypr3d!");
    assert(hypr3d::version() != nullptr);
    std::cout << "All tests passed.\n";
    return 0;
}
