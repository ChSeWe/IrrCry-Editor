function(irrcry_apply_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus /Zc:preprocessor
        )
        if(IRRCRY_ENABLE_EXTENDED_WARNINGS)
            # /analyze is target-scoped: third-party/imported code is not modified
            # unless a project target explicitly compiles those sources.
            target_compile_options(${target_name} PRIVATE /analyze)
        endif()
        if(IRRCRY_WARNINGS_AS_ERRORS)
            target_compile_options(${target_name} PRIVATE /WX)
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target_name} PRIVATE
            -Wall -Wextra -Wpedantic
        )
        if(IRRCRY_ENABLE_EXTENDED_WARNINGS)
            target_compile_options(${target_name} PRIVATE
                -Wconversion
                -Wsign-conversion
                -Wshadow
                -Wformat=2
                -Wundef
                -Wcast-align
                -Wnull-dereference
                -Wdouble-promotion
                -Wimplicit-fallthrough
            )
        endif()
        if(IRRCRY_WARNINGS_AS_ERRORS)
            target_compile_options(${target_name} PRIVATE -Werror)
        endif()
    endif()

    # Sanitizers are deliberately restricted to Debug. A cache option left ON must
    # never instrument Release/RelWithDebInfo/MinSizeRel deliverables or their DLLs.
    if(IRRCRY_ENABLE_SANITIZERS AND MSVC)
        target_compile_options(${target_name} PRIVATE
            "$<$<CONFIG:Debug>:/fsanitize=address>"
        )
    elseif(IRRCRY_ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target_name} PRIVATE
            "$<$<CONFIG:Debug>:-fsanitize=address,undefined>"
            "$<$<CONFIG:Debug>:-fno-omit-frame-pointer>"
        )
        get_target_property(_irrcry_type ${target_name} TYPE)
        if(NOT _irrcry_type STREQUAL "STATIC_LIBRARY" AND
           NOT _irrcry_type STREQUAL "OBJECT_LIBRARY" AND
           NOT _irrcry_type STREQUAL "INTERFACE_LIBRARY")
            target_link_options(${target_name} PRIVATE
                "$<$<CONFIG:Debug>:-fsanitize=address,undefined>"
            )
        endif()
    endif()
endfunction()
