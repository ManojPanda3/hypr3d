cmake_minimum_required(VERSION 3.20)

project(hypr3d
    VERSION 0.1.0
    DESCRIPTION "hypr3d C++ project"
    LANGUAGES CXX
)

# --- Global settings ---------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HYPR3D_ENABLE_VULKAN "Enable optional Vulkan rendering backend" OFF)

# Generate compile_commands.json for clangd / IDEs
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    # Optimized by default; pass -DCMAKE_BUILD_TYPE=Debug for debugging.
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

add_compile_options(
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall>
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wextra>
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wpedantic>
)

# --- Library -----------------------------------------------------------------
add_library(hypr3d_lib STATIC
    src/hypr3d.cpp
    src/math.cpp
    src/mesh.cpp
    src/json.cpp
    src/util.cpp
    src/modifiers.cpp
    src/document.cpp
    src/validate.cpp
    src/lang.cpp
    src/render.cpp
    src/io.cpp
    src/agent.cpp
    src/viewer.cpp
)

set_target_properties(hypr3d_lib PROPERTIES OUTPUT_NAME hypr3d)

target_include_directories(hypr3d_lib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

find_package(ZLIB REQUIRED)
target_link_libraries(hypr3d_lib PUBLIC ZLIB::ZLIB)

if(HYPR3D_ENABLE_VULKAN)
    target_compile_definitions(hypr3d_lib PUBLIC HYPR3D_ENABLE_VULKAN=1)
else()
    target_compile_definitions(hypr3d_lib PUBLIC HYPR3D_ENABLE_VULKAN=0)
endif()

# --- Executable --------------------------------------------------------------
add_executable(hypr3d
    src/main.cpp
)

target_link_libraries(hypr3d PRIVATE hypr3d_lib)

# --- Tests -------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
