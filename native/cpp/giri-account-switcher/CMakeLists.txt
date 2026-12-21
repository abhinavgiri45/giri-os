if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-account-switcher-native")
    return()
endif()

add_executable(giri-account-switcher-native
    src/main.cpp
)

target_link_libraries(giri-account-switcher-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

giri_configure_cxx_target(giri-account-switcher-native)

install(TARGETS giri-account-switcher-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
