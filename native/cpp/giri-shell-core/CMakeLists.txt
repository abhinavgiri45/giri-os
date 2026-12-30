add_library(giri_shell_core STATIC
    src/ShellCore.cpp
    src/AppDiscovery.cpp
    src/ConfigStore.cpp
    src/FirstBootModel.cpp
    src/UpdateClient.cpp
    src/QuickSearchModel.cpp
    src/NightLightModel.cpp
    src/FileOpsModel.cpp
    src/TopbarModel.cpp
    src/DriverCatalogModel.cpp
    src/MultiUserStateMachine.cpp
    src/AccessibilityConfig.cpp
    src/GiriLocale.cpp
    src/StoreModel.cpp
    src/CalamaresConfigValidator.cpp
    src/R2UpdateBackend.cpp
    src/ReleaseSecurity.cpp
    src/DualStorageBackend.cpp
    src/ReleaseMigrationEngine.cpp
    src/OsRollbackManager.cpp
)

add_library(GiriOS::shell_core ALIAS giri_shell_core)

target_include_directories(giri_shell_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(giri_shell_core
    PUBLIC
        GiriOS::girisys
)

target_compile_definitions(giri_shell_core
    PUBLIC
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE
)

giri_configure_cxx_target(giri_shell_core)

install(TARGETS giri_shell_core
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/girishell
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
