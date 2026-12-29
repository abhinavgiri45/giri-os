cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-files-native
    src/main.cpp
)

set_target_properties(giri-files-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-files-native
    PRIVATE
        GiriOS::shell_core
        GiriOS::giriglass
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-files-native)

install(TARGETS giri-files-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
