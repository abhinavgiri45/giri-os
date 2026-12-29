if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-store-native")
    return()
endif()

find_package(Qt6 REQUIRED COMPONENTS Network)

add_executable(giri-store-native
    src/main.cpp
)

set_target_properties(giri-store-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-store-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Widgets
)

target_compile_definitions(giri-store-native
    PRIVATE
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

giri_configure_cxx_target(giri-store-native)

install(TARGETS giri-store-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
