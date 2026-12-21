if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-space-native")
    return()
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SPACE_XCB QUIET IMPORTED_TARGET xcb)
endif()

add_executable(giri-space-native
    src/main.cpp
)

target_link_libraries(giri-space-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girisys
        GiriOS::girihw
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

if(SPACE_XCB_FOUND)
    target_compile_definitions(giri-space-native PRIVATE GIRI_SPACE_HAVE_XCB=1)
    target_link_libraries(giri-space-native PRIVATE PkgConfig::SPACE_XCB)
endif()

giri_configure_cxx_target(giri-space-native)

install(TARGETS giri-space-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
