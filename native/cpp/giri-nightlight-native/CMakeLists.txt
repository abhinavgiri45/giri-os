cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-nightlight-native
    src/main.cpp
)

set_target_properties(giri-nightlight-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-nightlight-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-nightlight-native)

install(TARGETS giri-nightlight-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
