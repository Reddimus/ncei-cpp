# Core library (error, rate limiting, retry, date_range, csv_parser)
#
# Glaze is header-only and pulled in via include-path only (matching how
# nlohmann was integrated pre-migration). This sidesteps CMake's "INTERFACE
# target not in export set" error that fires if we link glaze::glaze
# directly onto these installable static libs.
add_library(ncei_core STATIC
    core/error.cpp
    core/rate_limit.cpp
    core/retry.cpp
    core/date_range.cpp
    core/csv_parser.cpp
)
target_compile_features(ncei_core PUBLIC cxx_std_23)
target_include_directories(ncei_core PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# HTTP client library
add_library(ncei_http STATIC
    http/client.cpp
)
target_link_libraries(ncei_http PUBLIC ncei_core CURL::libcurl)
target_include_directories(ncei_http PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# Models library (CDO + Data Service)
add_library(ncei_models STATIC
    models/common.cpp
    models/cdo/dataset.cpp
    models/cdo/data_category.cpp
    models/cdo/data_type.cpp
    models/cdo/location_category.cpp
    models/cdo/location.cpp
    models/cdo/station.cpp
    models/cdo/data.cpp
    models/data_service/data_point.cpp
    models/data_service/search_result.cpp
    models/data_service/dataset_metadata.cpp
    models/climate_index.cpp
)
target_link_libraries(ncei_models PUBLIC ncei_core)
target_include_directories(ncei_models PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# CDO Client library
add_library(ncei_cdo STATIC
    api/cdo_client.cpp
)
target_link_libraries(ncei_cdo PUBLIC ncei_core ncei_http ncei_models)
target_include_directories(ncei_cdo PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# Data Service Client library
add_library(ncei_data STATIC
    api/data_service_client.cpp
    api/monitoring_client.cpp
)
target_link_libraries(ncei_data PUBLIC ncei_core ncei_http ncei_models)
target_include_directories(ncei_data PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# Main SDK library (combines all)
add_library(ncei INTERFACE)
target_link_libraries(ncei INTERFACE ncei_core ncei_http ncei_models ncei_cdo ncei_data)

add_library(ncei::ncei ALIAS ncei)
target_include_directories(ncei_core SYSTEM PRIVATE ${glaze_SOURCE_DIR}/include)
target_include_directories(ncei_models SYSTEM PRIVATE ${glaze_SOURCE_DIR}/include)

foreach(ncei_lib IN ITEMS ncei_core ncei_http ncei_models ncei_cdo ncei_data)
    ncei_apply_warnings(${ncei_lib})
    if(NCEI_BUILD_FUZZERS)
        target_compile_options(${ncei_lib} PRIVATE -fsanitize=fuzzer-no-link)
    endif()
endforeach()

if(WIN32)
    target_compile_definitions(ncei_http PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
