if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-install-user-native")
    return()
endif()

add_executable(giri-install-user-native
    src/main.cpp
)

set_target_properties(giri-install-user-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-install-user-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

target_compile_definitions(giri-install-user-native
    PRIVATE
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

giri_configure_cxx_target(giri-install-user-native)

install(TARGETS giri-install-user-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
