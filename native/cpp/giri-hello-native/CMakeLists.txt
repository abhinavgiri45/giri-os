cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-hello-native
    src/main.cpp
)

set_target_properties(giri-hello-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-hello-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-hello-native)

install(TARGETS giri-hello-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
