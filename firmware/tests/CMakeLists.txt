include(GoogleTest)

add_executable(totem_tests
    test_smoke.cpp
    bus/test_value.cpp
)
target_link_libraries(totem_tests PRIVATE totem_core GTest::gtest_main)
gtest_discover_tests(totem_tests)
