# hypr3d

Basic C++17 project template built with CMake.

## Layout

```
.
├── CMakeLists.txt
├── include/hypr3d/      # Public headers
├── src/                 # Library sources + main.cpp
└── tests/               # CTest-based tests
```

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
```

Run the executable:

```bash
./build/bin/hypr3d
./build/bin/hypr3d Alice
```

Run the tests:

```bash
ctest --test-dir build --output-on-failure
```

## Adding sources

- Public headers go in `include/hypr3d/` and are included as `#include "hypr3d/foo.hpp"`.
- Library `.cpp` files go in `src/` and must be listed under `add_library(hypr3d_lib ...)` in `CMakeLists.txt`.
- `compile_commands.json` is generated in `build/` for clangd/IDEs.
