if(GIRI_REQUIRE_GLASS)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
else()
    find_package(Qt6 QUIET COMPONENTS Core Gui Widgets Svg)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(XCB QUIET IMPORTED_TARGET xcb)
    endif()
endif()

if(NOT Qt6_FOUND)
    message(STATUS "Qt6 not found: skipping GiriGlassKit and giri-glass-demo")
    return()
endif()

find_package(fmt QUIET)

set(CMAKE_AUTOMOC ON)

add_library(giriglass STATIC
    include/giriglass/GlassThemeManager.hpp
    include/giriglass/GlassSurface.hpp
    include/giriglass/GlassWindow.hpp
    include/giriglass/GiriBranding.hpp
    src/GlassTokens.cpp
    src/GlassThemeManager.cpp
    src/GlassSurface.cpp
    src/GlassWindow.cpp
    src/GlassIcons.cpp
    src/GiriBranding.cpp
)

add_library(GiriOS::giriglass ALIAS giriglass)

target_include_directories(giriglass
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(giriglass
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Svg
        GiriOS::girihw
        GiriOS::girisys
)

if(fmt_FOUND)
    target_compile_definitions(giriglass PRIVATE GIRI_HAVE_FMT=1)
    target_link_libraries(giriglass PRIVATE fmt::fmt)
endif()

if(XCB_FOUND)
    target_compile_definitions(giriglass PRIVATE GIRI_HAVE_XCB=1)
    target_link_libraries(giriglass PRIVATE PkgConfig::XCB)
endif()

giri_configure_cxx_target(giriglass)

add_executable(giri-glass-demo
    demo/main.cpp
)

target_link_libraries(giri-glass-demo
    PRIVATE
        GiriOS::giriglass
        GiriOS::girihw
        GiriOS::girisys
)

giri_configure_cxx_target(giri-glass-demo)

install(TARGETS giriglass giri-glass-demo
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/giriglass
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
