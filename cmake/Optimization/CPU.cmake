# CPU baseline for distributable binaries. x86-64 already guarantees SSE2.
set(IRRCRY_CPU_BASELINE "x86-64/SSE2" CACHE STRING "Minimum CPU instruction-set baseline")

function(irrcry_apply_cpu_baseline target_name)
    if(MSVC)
        # MSVC x64 uses SSE2 as its baseline. Do not add /arch:AVX here: it would
        # make the whole binary unsafe on CPUs without AVX.
        if(CMAKE_SIZEOF_VOID_P EQUAL 8)
            target_compile_definitions(${target_name} PRIVATE IRRCRY_CPU_BASELINE_SSE2=1)
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND CMAKE_SIZEOF_VOID_P EQUAL 8
           AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
        target_compile_options(${target_name} PRIVATE -march=x86-64 -mtune=generic)
        target_compile_definitions(${target_name} PRIVATE IRRCRY_CPU_BASELINE_SSE2=1)
    endif()
endfunction()
