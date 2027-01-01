function(hypr3d_add_test target source)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE hypr3d_lib)
    # Tests use assert() for checks; keep them active in Release builds too.
    target_compile_options(${target} PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-UNDEBUG>
        $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG>)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

hypr3d_add_test(test_hypr3d test_hypr3d.cpp)
hypr3d_add_test(test_foundation test_foundation.cpp)
hypr3d_add_test(test_mesh test_mesh.cpp)
hypr3d_add_test(test_lang test_lang.cpp)
hypr3d_add_test(test_agent test_agent.cpp)
hypr3d_add_test(test_render test_render.cpp)

if(NOT WIN32)
    add_executable(test_cli test_cli.cpp)
    target_link_libraries(test_cli PRIVATE hypr3d_lib)
    add_test(NAME test_cli COMMAND test_cli $<TARGET_FILE:hypr3d>)
endif()
