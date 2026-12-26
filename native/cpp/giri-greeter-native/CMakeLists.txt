cmake_minimum_required(VERSION 3.25)

find_package(Qt6 QUIET COMPONENTS Core Gui Widgets)
if(NOT Qt6_FOUND)
    message(STATUS "Qt6 Core/Gui/Widgets not found: skipping giri-greeter-native")
    return()
endif()

find_package(PkgConfig QUIET)
set(GIRI_HAS_LIGHTDM FALSE)
if(PkgConfig_FOUND)
    pkg_check_modules(LIGHTDM_GOBJECT QUIET IMPORTED_TARGET liblightdm-gobject-1)
    pkg_check_modules(GLIB_GOBJECT QUIET IMPORTED_TARGET glib-2.0 gobject-2.0)
    if(LIGHTDM_GOBJECT_FOUND AND GLIB_GOBJECT_FOUND)
        set(GIRI_HAS_LIGHTDM TRUE)
        message(STATUS "Found liblightdm-gobject-1 + glib/gobject-2.0: enabling live PAM/LightDM backend in giri-greeter-native")
    else()
        message(STATUS "liblightdm-gobject-1 not found: building giri-greeter-native in offline/verify mode")
    endif()
endif()

add_executable(giri-greeter-native
    src/LightDmBridge.cpp
    src/main.cpp
)

target_include_directories(giri-greeter-native
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(giri-greeter-native
    PRIVATE
        QT_NO_KEYWORDS
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

target_link_libraries(giri-greeter-native
    PRIVATE
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

if(GIRI_HAS_LIGHTDM)
    target_compile_definitions(giri-greeter-native PRIVATE GIRI_HAVE_LIGHTDM_GOBJECT=1)
    target_link_libraries(giri-greeter-native PRIVATE PkgConfig::LIGHTDM_GOBJECT PkgConfig::GLIB_GOBJECT)
endif()

giri_configure_cxx_target(giri-greeter-native)

install(TARGETS giri-greeter-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES ${CMAKE_SOURCE_DIR}/desktop/giri-space/greeter/giri-greeter-native.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/xgreeters
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
)
