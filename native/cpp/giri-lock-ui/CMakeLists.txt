find_package(Qt6 QUIET COMPONENTS Core Gui)

if(NOT Qt6_FOUND)
    message(STATUS "Qt6 Core/Gui not found: skipping giri-lock-ui-native")
    return()
endif()

add_executable(giri-lock-ui-native
    src/main.cpp
)

target_link_libraries(giri-lock-ui-native
    PRIVATE
        GiriOS::shell_core
        GiriOS::giriaccounts
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
)

giri_configure_cxx_target(giri-lock-ui-native)

install(TARGETS giri-lock-ui-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
