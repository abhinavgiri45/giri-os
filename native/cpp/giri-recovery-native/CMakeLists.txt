cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-recovery-native
    src/main.cpp
)

set_target_properties(giri-recovery-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-recovery-native
    PRIVATE
        GiriOS::giriglass
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-recovery-native)

install(TARGETS giri-recovery-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
