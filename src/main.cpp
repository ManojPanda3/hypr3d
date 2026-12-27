#include "hypr3d/hypr3d.hpp"

#include <iostream>

int main(int argc, char** argv) {
    const std::string name = (argc > 1) ? argv[1] : "world";
    std::cout << hypr3d::greet(name) << " (hypr3d " << hypr3d::version() << ")\n";
    return 0;
}
