find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(GIRI_SYSTEMD QUIET IMPORTED_TARGET libsystemd)
    pkg_check_modules(GIRI_LIBPULSE QUIET IMPORTED_TARGET libpulse)
endif()

find_package(X11 QUIET)

add_library(girisys STATIC
    src/girisys_proc.c
    src/girisys_dbus.c
    src/girisys_audio.c
    src/girisys_media.c
    src/girisys_x11.c
    src/girisys_wm.c
    src/girisys_a11y.c
)

add_library(GiriOS::girisys ALIAS girisys)

target_include_directories(girisys
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
)

if(GIRI_SYSTEMD_FOUND)
    target_compile_definitions(girisys PRIVATE GIRI_HAVE_SDBUS=1)
    target_link_libraries(girisys PRIVATE PkgConfig::GIRI_SYSTEMD)
endif()

if(GIRI_LIBPULSE_FOUND)
    target_compile_definitions(girisys PRIVATE GIRI_HAVE_PULSE=1)
    target_link_libraries(girisys PRIVATE PkgConfig::GIRI_LIBPULSE)
endif()

if(X11_FOUND)
    target_compile_definitions(girisys PRIVATE GIRI_HAVE_X11=1)
    target_link_libraries(girisys PRIVATE X11::X11)
    if(X11_Xrandr_FOUND)
        target_compile_definitions(girisys PRIVATE GIRI_HAVE_XRANDR=1)
        if(TARGET X11::Xrandr)
            target_link_libraries(girisys PRIVATE X11::Xrandr)
        else()
            target_link_libraries(girisys PRIVATE ${X11_Xrandr_LIB})
        endif()
    endif()
endif()

giri_configure_c_target(girisys)

add_executable(giri-cm-check
    src/giri_cm_check.c
)
target_link_libraries(giri-cm-check PRIVATE girisys)
giri_configure_c_target(giri-cm-check)

install(TARGETS girisys
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(TARGETS giri-cm-check
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/girisys
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
