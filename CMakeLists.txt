cmake_minimum_required(VERSION 3.31)
project(ncei-cpp VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

# Options
option(NCEI_BUILD_TESTS "Build tests" ${PROJECT_IS_TOP_LEVEL})
option(NCEI_BUILD_EXAMPLES "Build examples" ${PROJECT_IS_TOP_LEVEL})
option(NCEI_BUILD_BENCHMARKS "Build Google Benchmark suite" OFF)
option(NCEI_BUILD_FUZZERS "Build libFuzzer targets (LLVM Clang only)" OFF)
option(NCEI_ENABLE_LTO "Enable Link Time Optimization" ${PROJECT_IS_TOP_LEVEL})
option(NCEI_NATIVE_ARCH "Use -march=native for CPU-specific tuning" OFF)
option(NCEI_ENABLE_NETCDF "Enable NetCDF format support" OFF)
option(NCEI_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(NCEI_ENABLE_THREAD_SANITIZER "Enable ThreadSanitizer" OFF)
option(NCEI_ENABLE_COVERAGE "Enable code coverage instrumentation (gcov)" OFF)
option(NCEI_WARNINGS_AS_ERRORS "Treat compiler warnings as errors on SDK targets" OFF)

# Option compatibility guards
if(NCEI_ENABLE_SANITIZERS AND NCEI_ENABLE_THREAD_SANITIZER)
    message(FATAL_ERROR "NCEI_ENABLE_SANITIZERS and NCEI_ENABLE_THREAD_SANITIZER cannot be enabled together")
endif()

if(NCEI_ENABLE_THREAD_SANITIZER AND MSVC)
    message(FATAL_ERROR "NCEI_ENABLE_THREAD_SANITIZER is not supported with MSVC")
endif()

if(NCEI_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR MSVC)
        message(FATAL_ERROR "NCEI_BUILD_FUZZERS requires LLVM Clang (AppleClang, GCC, and MSVC are unsupported)")
    endif()
    if(NCEI_ENABLE_THREAD_SANITIZER)
        message(FATAL_ERROR "NCEI_BUILD_FUZZERS is incompatible with NCEI_ENABLE_THREAD_SANITIZER")
    endif()
    if(NCEI_BUILD_BENCHMARKS)
        message(FATAL_ERROR "NCEI_BUILD_FUZZERS is incompatible with NCEI_BUILD_BENCHMARKS")
    endif()
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
    set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=fuzzer")
    check_cxx_source_compiles(
        "extern \"C\" int LLVMFuzzerTestOneInput(const unsigned char*, decltype(sizeof(0))) { return 0; }"
        NCEI_HAS_LIBFUZZER
    )
    cmake_pop_check_state()
    if(NOT NCEI_HAS_LIBFUZZER)
        message(FATAL_ERROR "NCEI_BUILD_FUZZERS requires a Clang toolchain with libFuzzer runtime support")
    endif()
endif()

# Enable LTO if requested and supported (skipped under fuzzing/sanitizers/coverage)
if(NCEI_ENABLE_LTO AND NOT NCEI_BUILD_FUZZERS AND NOT NCEI_ENABLE_SANITIZERS AND NOT NCEI_ENABLE_THREAD_SANITIZER AND NOT NCEI_ENABLE_COVERAGE)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT LTO_SUPPORTED OUTPUT LTO_ERROR)
    if(LTO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        message(STATUS "LTO enabled for Release builds")
    else()
        message(WARNING "LTO not supported: ${LTO_ERROR}")
    endif()
endif()

# Native tuning is opt-in; preserve parent release flags.
if(NCEI_NATIVE_ARCH AND NOT MSVC)
    add_compile_options($<$<CONFIG:Release>:-march=native>)
endif()

# Sanitizer instrumentation
if(NCEI_ENABLE_SANITIZERS OR NCEI_BUILD_FUZZERS)
    if(MSVC)
        add_compile_options(/fsanitize=address)
        message(STATUS "Sanitizers enabled (MSVC ASan)")
    else()
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
        message(STATUS "Sanitizers enabled (ASan + UBSan, non-recoverable)")
    endif()
endif()

if(NCEI_ENABLE_THREAD_SANITIZER)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
    message(STATUS "ThreadSanitizer enabled (TSan)")
endif()

# Code coverage support
if(NCEI_ENABLE_COVERAGE)
    add_compile_options(--coverage -fprofile-arcs -ftest-coverage)
    add_link_options(--coverage)
    message(STATUS "Code coverage enabled")
endif()

# Apply strict warnings to repo-owned targets only (keeps FetchContent deps unaffected).
function(ncei_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 $<$<BOOL:${NCEI_WARNINGS_AS_ERRORS}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic $<$<BOOL:${NCEI_WARNINGS_AS_ERRORS}>:-Werror>)
    endif()
endfunction()

# Find dependencies
find_package(CURL 7.85 REQUIRED)

include(FetchContent)

# Glaze — JSON library (compile-time reflection). License: MIT.
FetchContent_Declare(
    glaze
    URL https://github.com/stephenberry/glaze/archive/refs/tags/v9.1.0.tar.gz
    URL_HASH SHA256=55f8a675397c505f9bee6c160e1c26b0085868f185d04d7a7727531fdbff4bd4
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(glaze)

# Include directories
include_directories(${PROJECT_SOURCE_DIR}/include)

# Add subdirectories
add_subdirectory(src)

if(NCEI_BUILD_TESTS)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
        URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL
    )
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
    enable_testing()
    add_subdirectory(tests)
endif()

if(NCEI_BUILD_FUZZERS)
    add_subdirectory(tests/fuzz)
endif()

if(NCEI_BUILD_BENCHMARKS)
    FetchContent_Declare(
        benchmark
        URL https://github.com/google/benchmark/archive/refs/tags/v1.10.0.tar.gz
        URL_HASH SHA256=acc5c7c0fbed855c4aaa2d7c3c36fb82b0c15c28f4e151e3f679c2fc0aa404af
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL
    )
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_INSTALL_TOOLS OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(benchmark)
    add_subdirectory(benchmarks)
endif()

if(NCEI_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# Install targets (disabled when building fuzzer-instrumented binaries)
if(NOT NCEI_BUILD_FUZZERS)
    set(NCEI_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/ncei")

    install(TARGETS ncei_core ncei_http ncei_models ncei_cdo ncei_data ncei
        EXPORT nceiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )
    install(DIRECTORY include/ncei DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/nceiConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/nceiConfig.cmake
        INSTALL_DESTINATION ${NCEI_INSTALL_CMAKEDIR}
    )
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/nceiConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    export(EXPORT nceiTargets
        FILE ${CMAKE_CURRENT_BINARY_DIR}/nceiTargets.cmake
        NAMESPACE ncei::
    )
    install(EXPORT nceiTargets
        FILE nceiTargets.cmake
        NAMESPACE ncei::
        DESTINATION ${NCEI_INSTALL_CMAKEDIR}
    )
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/nceiConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/nceiConfigVersion.cmake
        DESTINATION ${NCEI_INSTALL_CMAKEDIR}
    )
else()
    message(STATUS "Install targets disabled while NCEI_BUILD_FUZZERS=ON")
endif()
