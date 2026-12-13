include(CheckIncludeFile)
check_include_file("vulkan/vulkan.h" GIRI_HAVE_VULKAN_H)

add_library(girihw STATIC
    src/girihw.c
)

add_library(GiriOS::girihw ALIAS girihw)

target_include_directories(girihw
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
)

if(GIRI_HAVE_VULKAN_H)
    target_compile_definitions(girihw PRIVATE GIRI_HAVE_VULKAN_H=1)
endif()

if(UNIX)
    target_link_libraries(girihw PRIVATE ${CMAKE_DL_LIBS})
endif()

giri_configure_c_target(girihw)

add_executable(giri-hw-native
    src/main.c
)

target_link_libraries(giri-hw-native PRIVATE girihw)
giri_configure_c_target(giri-hw-native)

install(TARGETS girihw giri-hw-native
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/girihw
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
