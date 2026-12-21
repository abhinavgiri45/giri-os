if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-control-native")
    return()
endif()

add_executable(giri-control-native
    src/main.cpp
)

target_link_libraries(giri-control-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::girihw
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-control-native)

install(TARGETS giri-control-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
