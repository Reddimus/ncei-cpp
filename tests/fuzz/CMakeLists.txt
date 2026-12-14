foreach(fuzz_target IN ITEMS
    fuzz_cdo_json
    fuzz_data_service
    fuzz_monitoring
    fuzz_date_url
)
    add_executable(${fuzz_target}
        ${fuzz_target}.cpp
        fuzz_inputs.cpp
    )
    target_link_libraries(${fuzz_target} PRIVATE
        ncei_core
        ncei_models
    )
    target_compile_options(${fuzz_target} PRIVATE -fsanitize=fuzzer)
    target_link_options(${fuzz_target} PRIVATE -fsanitize=fuzzer)
    ncei_apply_warnings(${fuzz_target})
endforeach()
