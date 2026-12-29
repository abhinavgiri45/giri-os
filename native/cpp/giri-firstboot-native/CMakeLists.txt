cmake_minimum_required(VERSION 3.25)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_executable(giri-firstboot-native
    src/main.cpp
)

set_target_properties(giri-firstboot-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-firstboot-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-firstboot-native)

install(TARGETS giri-firstboot-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
