add_executable(ncei_tests
    test_error.cpp
    test_regressions.cpp
    test_http.cpp
    test_rate_limit.cpp
    test_retry.cpp
    test_cache.cpp
    test_date_range.cpp
    test_csv_parser.cpp
    test_pagination.cpp
    test_format.cpp
    test_cdo_models.cpp
    test_cdo_client.cpp
    test_data_service_models.cpp
    test_data_service_client.cpp
    test_climate_index.cpp
    test_audit_v05.cpp
    test_properties.cpp
    test_fuzz_corpus.cpp
    fuzz/fuzz_inputs.cpp
)
target_link_libraries(ncei_tests PRIVATE
    ncei_core ncei_http ncei_models ncei_cdo ncei_data
    GTest::gtest_main
)
target_include_directories(ncei_tests SYSTEM PRIVATE ${glaze_SOURCE_DIR}/include)
target_compile_definitions(ncei_tests PRIVATE
    NCEI_FUZZ_CORPUS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus"
)
ncei_apply_warnings(ncei_tests)
include(GoogleTest)
gtest_discover_tests(ncei_tests)

# Glaze deserializer tests — verifies parse output shape, null-safety,
# missing-field defaults, dynamic DataPoint attributes, and CDO envelopes.
add_executable(ncei_glaze_test
    glaze_test.cpp
)
target_link_libraries(ncei_glaze_test PRIVATE
    gtest_main
    ncei_core ncei_models
)
target_include_directories(ncei_glaze_test SYSTEM PRIVATE ${glaze_SOURCE_DIR}/include)
ncei_apply_warnings(ncei_glaze_test)
add_test(NAME ncei_glaze_test COMMAND ncei_glaze_test)

# Glaze parse-throughput regression guard.
add_executable(ncei_parse_benchmark
    parse_benchmark.cpp
)
target_link_libraries(ncei_parse_benchmark PRIVATE
    ncei_core ncei_models
)
target_include_directories(ncei_parse_benchmark SYSTEM PRIVATE ${glaze_SOURCE_DIR}/include)
ncei_apply_warnings(ncei_parse_benchmark)
# Keep hardware-dependent limits opt-in for local CTest runs. Release CI
# enables them explicitly. The standalone benchmark always times by default.
option(NCEI_CHECK_PARSE_TIMING "Enforce the parser time limit in Release tests" OFF)
if(NOT NCEI_CHECK_PARSE_TIMING OR NCEI_ENABLE_SANITIZERS OR NCEI_ENABLE_THREAD_SANITIZER
   OR NCEI_ENABLE_COVERAGE)
    add_test(NAME ncei_parse_benchmark COMMAND ncei_parse_benchmark --no-timing)
else()
    add_test(NAME ncei_parse_benchmark COMMAND ncei_parse_benchmark $<$<CONFIG:Debug>:--no-timing>)
    set_tests_properties(ncei_parse_benchmark PROPERTIES RUN_SERIAL TRUE)
endif()
set_tests_properties(ncei_parse_benchmark PROPERTIES TIMEOUT 30)

if(WIN32)
    target_link_libraries(ncei_tests PRIVATE ws2_32)
    target_compile_definitions(ncei_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
