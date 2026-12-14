add_executable(ncei_benchmarks
    alloc_counter.cpp
    ncei_benchmarks.cpp
)
target_link_libraries(ncei_benchmarks PRIVATE
    ncei_core
    ncei_models
    benchmark::benchmark_main
)
ncei_apply_warnings(ncei_benchmarks)
