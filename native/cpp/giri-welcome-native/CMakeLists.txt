cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-welcome-native
    src/main.cpp
)

set_target_properties(giri-welcome-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-welcome-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-welcome-native)

install(TARGETS giri-welcome-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
