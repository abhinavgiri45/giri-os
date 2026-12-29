if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-control-native")
    return()
endif()

find_package(Qt6 REQUIRED COMPONENTS Network)

add_executable(giri-control-native
    src/main.cpp
)

set_target_properties(giri-control-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-control-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girihw
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Widgets
)

target_compile_definitions(giri-control-native
    PRIVATE
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

giri_configure_cxx_target(giri-control-native)

install(TARGETS giri-control-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
