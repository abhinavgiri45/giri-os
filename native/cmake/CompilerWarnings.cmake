# Giri OS Native Compiler Policy (Debian 12 Bookworm: GCC 12.2 / Clang 14)

function(giri_apply_hardening_and_sanitizers target)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" OR CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE
            -fstack-protector-strong
            -fno-common
        )
        # _FORTIFY_SOURCE=2 requires optimization >= O1 on glibc
        target_compile_options(${target} PRIVATE
            $<$<AND:$<NOT:$<CONFIG:Debug>>,$<NOT:$<BOOL:${GIRI_ENABLE_SANITIZERS}>>>:-D_FORTIFY_SOURCE=2>
        )
        if(GIRI_ENABLE_SANITIZERS)
            target_compile_options(${target} PRIVATE
                -fsanitize=address,undefined
                -fno-omit-frame-pointer
            )
            target_link_options(${target} PRIVATE
                -fsanitize=address,undefined
            )
        elseif(UNIX AND NOT APPLE)
            target_link_options(${target} PRIVATE
                -Wl,-z,relro,-z,now
                -Wl,-z,noexecstack
            )
        endif()
    endif()
endfunction()

function(giri_configure_c_target target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_definitions(${target} PRIVATE
        _POSIX_C_SOURCE=200809L
        _XOPEN_SOURCE=700
        _DEFAULT_SOURCE
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Wstrict-prototypes
            -Wmissing-prototypes
            -Wshadow
            -Wformat=2
            -Wundef
        )
        if(GIRI_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
    giri_apply_hardening_and_sanitizers(${target})
endfunction()

function(giri_configure_cxx_target target)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Wshadow
            -Wnon-virtual-dtor
            -Woverloaded-virtual
            -Wformat=2
            -Wundef
        )
        if(GIRI_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
    giri_apply_hardening_and_sanitizers(${target})
endfunction()
