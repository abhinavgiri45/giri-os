cmake_minimum_required(VERSION 3.25)

project(GiriOSNative
    VERSION 0.1.0
    DESCRIPTION "Giri OS 0.1.0-beta.1 Native C17/C++20 System Libraries, Giri Horizon, and GiriGlassKit"
    LANGUAGES C CXX
)

add_compile_definitions(
    GIRI_OS_VERSION="0.1.0-beta.1"
    GIRI_DESKTOP_IDENTITY="Giri Horizon"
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
add_subdirectory(native/c/giriaccounts)
add_subdirectory(native/cpp/giri-shell-core)

# ==============================================================================
# Native C++20 Glass Design System & Verification Harness (Phase 2)
# ==============================================================================
if(GIRI_BUILD_GLASS)
    if(GIRI_REQUIRE_GLASS)
        find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
    else()
        find_package(Qt6 QUIET COMPONENTS Core Gui Widgets)
    endif()
    add_subdirectory(native/cpp/giri-glass)
    add_subdirectory(native/cpp/giri-lock-ui)
    add_subdirectory(native/cpp/giri-greeter-native)
    add_subdirectory(native/cpp/giri-account-switcher)
    add_subdirectory(native/cpp/giri-control-native)
    add_subdirectory(native/cpp/giri-space-native)
    add_subdirectory(native/cpp/giri-firstboot-native)
    add_subdirectory(native/cpp/giri-welcome-native)
    add_subdirectory(native/cpp/giri-update-native)
    add_subdirectory(native/cpp/giri-search-native)
    add_subdirectory(native/cpp/giri-recovery-native)
    add_subdirectory(native/cpp/giri-nightlight-native)
    add_subdirectory(native/cpp/giri-hello-native)
    add_subdirectory(native/cpp/giri-files-native)
    add_subdirectory(native/cpp/giri-osk-native)
    add_subdirectory(native/cpp/giri-store-native)
    add_subdirectory(native/cpp/giri-install-user-native)
endif()

# ==============================================================================
# Native CTest / GoogleTest Suite
# ==============================================================================
if(GIRI_BUILD_TESTS)
    include(CTest)
    enable_testing()
    add_subdirectory(native/tests)
endif()
