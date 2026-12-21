if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-space-native")
    return()
endif()

add_executable(giri-space-native
    src/main.cpp
)

target_link_libraries(giri-space-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girisys
        GiriOS::girihw
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-space-native)

install(TARGETS giri-space-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
