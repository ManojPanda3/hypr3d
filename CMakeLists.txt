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
option(HYPR3D_USE_SYSTEM_ZLIB "Use system zlib if available; otherwise fetch zlib" ON)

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
    # Release builds use -O3 (CMake's default for GCC/Clang); keep it explicit.
    $<$<CONFIG:Release>:$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-O3>>
    $<$<CONFIG:Release>:$<$<CXX_COMPILER_ID:MSVC>:/O2>>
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

# Prefer the system zlib, but fall back to FetchContent so Windows/MSVC and
# cross-compiled builds work without a preinstalled zlib package.
set(HYPR3D_ZLIB_TARGET "")
if(HYPR3D_USE_SYSTEM_ZLIB)
    find_package(ZLIB QUIET)
    if(ZLIB_FOUND)
        set(HYPR3D_ZLIB_TARGET ZLIB::ZLIB)
    endif()
endif()
if(NOT HYPR3D_ZLIB_TARGET)
    include(FetchContent)
    set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(ZLIB_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(ZLIB_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(ZLIB_BUILD_STATIC ON CACHE BOOL "" FORCE)
    set(ZLIB_INSTALL OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(zlib
        GIT_REPOSITORY https://github.com/madler/zlib.git
        GIT_TAG v1.3.1
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(zlib)
    if(TARGET zlibstatic)
        set(HYPR3D_ZLIB_TARGET zlibstatic)
    elseif(TARGET ZLIB::ZLIB)
        set(HYPR3D_ZLIB_TARGET ZLIB::ZLIB)
    else()
        set(HYPR3D_ZLIB_TARGET zlib)
    endif()
endif()
target_link_libraries(hypr3d_lib PUBLIC ${HYPR3D_ZLIB_TARGET})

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
