cmake_minimum_required(VERSION 3.25)

project(GiriOSNative
    VERSION 0.2.0
    DESCRIPTION "Giri OS Phase 2 Native C17/C++20 System Libraries and GiriGlassKit"
    LANGUAGES C CXX
)

# ==============================================================================
# Build Options
# ==============================================================================
option(GIRI_BUILD_GLASS         "Build C++20 Qt 6 GiriGlassKit and demo app"     ON)
option(GIRI_REQUIRE_GLASS       "Fail configuration if Qt6/XCB Glass deps missing" OFF)
option(GIRI_BUILD_TESTS         "Build CTest / GoogleTest native test suites"    ON)
option(GIRI_REQUIRE_TESTS       "Fail configuration if GTest is missing"         OFF)
option(GIRI_WARNINGS_AS_ERRORS  "Treat compiler warnings as errors (-Werror)"    ON)
option(GIRI_ENABLE_SANITIZERS   "Enable ASan and UBSan in native test builds"    OFF)

# Default to Release-with-debug-info if single-config generator has no build type
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "CMake build type" FORCE)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)
include("${CMAKE_CURRENT_SOURCE_DIR}/native/cmake/CompilerWarnings.cmake")

# ==============================================================================
# Native C17 Foundation Libraries (Phase 2)
# ==============================================================================
add_subdirectory(native/c/girihw)
add_subdirectory(native/c/girisys)

# ==============================================================================
# Native C++20 Glass Design System & Verification Harness (Phase 2)
# ==============================================================================
if(GIRI_BUILD_GLASS)
    add_subdirectory(native/cpp/giri-glass)
endif()

# ==============================================================================
# Native CTest / GoogleTest Suite
# ==============================================================================
if(GIRI_BUILD_TESTS)
    include(CTest)
    enable_testing()
    add_subdirectory(native/tests)
endif()
