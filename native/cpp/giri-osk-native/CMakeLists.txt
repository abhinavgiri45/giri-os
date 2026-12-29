if(NOT TARGET GiriOS::giriglass)
    message(STATUS "GiriGlassKit unavailable: skipping giri-osk-native")
    return()
endif()

find_package(X11 QUIET)

add_executable(giri-osk-native
    src/main.cpp
)

set_target_properties(giri-osk-native PROPERTIES
    AUTOMOC ON
)

target_link_libraries(giri-osk-native
    PRIVATE
        GiriOS::giriglass
        GiriOS::shell_core
        GiriOS::girisys
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

if(X11_FOUND)
    target_compile_definitions(giri-osk-native PRIVATE GIRI_OSK_HAVE_X11=1)
    target_link_libraries(giri-osk-native PRIVATE X11::X11)
    if(X11_XTest_FOUND)
        target_compile_definitions(giri-osk-native PRIVATE GIRI_OSK_HAVE_XTEST=1)
        if(TARGET X11::XTest)
            target_link_libraries(giri-osk-native PRIVATE X11::XTest)
        else()
            target_link_libraries(giri-osk-native PRIVATE ${X11_XTest_LIB})
        endif()
    endif()
endif()

target_compile_definitions(giri-osk-native
    PRIVATE
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

giri_configure_cxx_target(giri-osk-native)

install(TARGETS giri-osk-native
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
