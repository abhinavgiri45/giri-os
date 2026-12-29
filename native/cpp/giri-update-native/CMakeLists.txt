cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-update-native
    src/main.cpp
)

set_target_properties(giri-update-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-update-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

target_compile_definitions(giri-update-native
    PRIVATE
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

giri_configure_cxx_target(giri-update-native)

install(TARGETS giri-update-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
