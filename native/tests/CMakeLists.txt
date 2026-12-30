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

# 2b. C17 libgiriaccounts unit tests
add_executable(giri_test_giriaccounts
    test_giriaccounts.cpp
)
target_link_libraries(giri_test_giriaccounts
    PRIVATE
        GiriOS::giriaccounts
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giriaccounts)
add_test(NAME giri_test_giriaccounts COMMAND giri_test_giriaccounts)

# 2c. C++20 giri_shell_core unit tests (OverlayCoordinator, DockModel, Personalization, LockLayout)
add_executable(giri_test_girishell_core
    test_girishell_core.cpp
)
target_link_libraries(giri_test_girishell_core
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_girishell_core)
add_test(NAME giri_test_girishell_core COMMAND giri_test_girishell_core)

# 2d. C++20 M1.3 subsystem unit tests (FirstBootModel, UpdateClient, QuickSearchModel, NightLightModel)
add_executable(giri_test_giri_m1_3
    test_giri_m1_3.cpp
)
target_link_libraries(giri_test_giri_m1_3
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_m1_3)
add_test(NAME giri_test_giri_m1_3 COMMAND giri_test_giri_m1_3)

# 2e. C++20 Topbar redesign & DriverCatalogModel unit tests
add_executable(giri_test_giri_topbar_drivers
    test_giri_topbar_drivers.cpp
)
target_link_libraries(giri_test_giri_topbar_drivers
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_topbar_drivers)
add_test(NAME giri_test_giri_topbar_drivers COMMAND giri_test_giri_topbar_drivers)

# 2f. C++20 Clock/Date deterministic & Dock EWMH strut geometry unit tests
add_executable(giri_test_giri_clock_dock
    test_giri_clock_dock.cpp
)
target_link_libraries(giri_test_giri_clock_dock
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_clock_dock)
add_test(NAME giri_test_giri_clock_dock COMMAND giri_test_giri_clock_dock)

# 2g. C++20 M1.7 multi-user state machine unit tests
add_executable(giri_test_giri_multiuser
    test_giri_multiuser.cpp
)
target_link_libraries(giri_test_giri_multiuser
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_multiuser)
add_test(NAME giri_test_giri_multiuser COMMAND giri_test_giri_multiuser)

# 2h. C++20 M1.10 i18n, Store/Updater lock, Calamares safety & Hardware Advisor tests
add_executable(giri_test_giri_m1_10
    test_giri_m1_10.cpp
)
target_link_libraries(giri_test_giri_m1_10
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_m1_10)
add_test(NAME giri_test_giri_m1_10 COMMAND giri_test_giri_m1_10)

# 2i. C++20 M1.10 Universal Debian Release Migration & Automatic OS Rollback tests
add_executable(giri_test_giri_migration
    test_giri_migration.cpp
)
target_link_libraries(giri_test_giri_migration
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_migration)
add_test(NAME giri_test_giri_migration COMMAND giri_test_giri_migration)

# 2j. C++20 M1.10 Cloudflare R2 backend mock loopback & security tests (NOT live R2)
add_executable(giri_test_giri_r2_backend
    test_giri_r2_backend.cpp
)
target_link_libraries(giri_test_giri_r2_backend
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_r2_backend)
add_test(NAME giri_test_giri_r2_backend COMMAND giri_test_giri_r2_backend)

# 2k. C++20 Release signing & dual-backend (Backblaze B2 primary + private GitHub fallback) mock tests
add_executable(giri_test_giri_dual_storage
    test_giri_dual_storage.cpp
)
target_link_libraries(giri_test_giri_dual_storage
    PRIVATE
        GiriOS::shell_core
        GiriOS::girisys
        GTest::gtest
        GTest::gtest_main
)
giri_configure_cxx_target(giri_test_giri_dual_storage)
add_test(NAME giri_test_giri_dual_storage COMMAND giri_test_giri_dual_storage)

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
