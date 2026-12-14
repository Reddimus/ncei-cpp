# CDO examples
foreach(example_name IN ITEMS
    basic_cdo_usage
    historical_temperature
    multi_year_data
    format_comparison
    data_service_search
)
    add_executable(${example_name} ${example_name}.cpp)
    target_link_libraries(${example_name} PRIVATE ncei)
    ncei_apply_warnings(${example_name})
endforeach()
