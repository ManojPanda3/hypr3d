add_executable(test_hypr3d
    test_hypr3d.cpp
)

target_link_libraries(test_hypr3d PRIVATE hypr3d_lib)

add_test(NAME hypr3d_tests COMMAND test_hypr3d)
