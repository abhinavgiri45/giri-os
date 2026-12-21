add_library(giriaccounts STATIC
    src/giriaccounts.c
)

add_library(GiriOS::giriaccounts ALIAS giriaccounts)

target_include_directories(giriaccounts
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
)

giri_configure_c_target(giriaccounts)

install(TARGETS giriaccounts
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/giriaccounts
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
