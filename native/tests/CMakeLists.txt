if(GIRI_REQUIRE_TESTS)
    find_package(GTest REQUIRED)
else()
    find_package(GTest QUIET)
endif()

if(NOT GTest_FOUND)
    message(STATUS "GTest not found: skipping native CTest executables")
    return()
endif()

# 1. C17 libgirihw unit tests
add_executable(giri_test_girihw
    test_girihw.cpp
)
target_include_directories(giri_test_girihw
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../c/common
)
target_link_libraries(giri_test_girihw
    PRIVATE
        GiriOS::girihw
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_girihw)
add_test(NAME giri_test_girihw COMMAND giri_test_girihw)

# 2. C17 libgirisys unit tests
add_executable(giri_test_girisys
    test_girisys.cpp
)
target_link_libraries(giri_test_girisys
    PRIVATE
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_girisys)
add_test(NAME giri_test_girisys COMMAND giri_test_girisys)

# 3. C++20 GiriGlassKit tests (only when Qt6 target exists)
if(TARGET GiriOS::giriglass)
    add_executable(giri_test_giriglass
        test_giriglass.cpp
    )
    target_link_libraries(giri_test_giriglass
        PRIVATE
            GiriOS::giriglass
            GiriOS::girihw
            GiriOS::girisys
            GTest::gtest
            GTest::gtest_main
    )
    giri_configure_cxx_target(giri_test_giriglass)
    add_test(NAME giri_test_giriglass COMMAND giri_test_giriglass)
    set_tests_properties(giri_test_giriglass PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()
