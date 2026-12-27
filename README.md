# ncei-cpp

[![CI](https://github.com/Reddimus/ncei-cpp/actions/workflows/ci.yml/badge.svg)](https://github.com/Reddimus/ncei-cpp/actions/workflows/ci.yml)
[![Docs](https://github.com/Reddimus/ncei-cpp/actions/workflows/docs.yml/badge.svg)](https://reddimus.github.io/ncei-cpp/)
[![Release](https://img.shields.io/github/v/release/Reddimus/ncei-cpp)](https://github.com/Reddimus/ncei-cpp/releases)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://en.cppreference.com/w/cpp/23)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![Sponsor](https://img.shields.io/badge/Sponsor-GitHub%20Sponsors-ea4aaa?logo=githubsponsors&logoColor=white)](https://github.com/sponsors/Reddimus)

C++23 SDK for [NOAA NCEI](https://www.ncei.noaa.gov/) (National Centers for Environmental Information) climate data APIs and global monitoring indices.

Access decades of historical weather observations—temperature, precipitation, wind, snow, station metadata, and global anomaly series—with typed `std::expected<T, Error>` returns, private compile-time JSON parsing, RFC 4180 CSV/SSV decoding, and built-in rate-limit accounting.

## Choosing the Right Client

NCEI exposes distinct web APIs with different authentication and rate-limit rules. Pick the client that matches your workflow:

| Client | Auth | Limits & Pagination | Best For |
|--------|------|---------------------|----------|
| `CDOClient` | Free token (`token` header) | 5 req/sec + 10,000 req/day (UTC), 1-year window auto-split, 1-based pagination | Discovering datasets/locations/stations and fetching normalized CDO v2 `DataRecord` streams |
| `DataServiceClient` | **None (tokenless)** | Bulk query without CDO's daily token cap | Fast bulk CSV/JSON/SSV extracts (`daily-summaries`, `global-hourly`, etc.), station search, and dataset field metadata |
| `MonitoringClient` | **None (tokenless)** | Static climate monitoring endpoints | Global temperature anomalies (NCEI Climate at a Glance, NASA GISTEMP v4) and Arctic sea-ice extent (NSIDC v4) |

Request a free CDO API token at [ncdc.noaa.gov/cdo-web/token](https://www.ncei.noaa.gov/cdo-web/token) if you use `CDOClient`. `DataServiceClient` and `MonitoringClient` work out of the box with no credentials.

## Visual Tour

### Architecture & Dual Rate-Limit Pipeline

![ncei-cpp architecture and dual rate-limit overview](docs/assets/architecture.svg)

### Terminal Walkthrough

![ncei-cpp offline test and benchmark walkthrough](docs/assets/demo.gif)

<details>
<summary>Static terminal capture preview</summary>

![ncei-cpp static terminal capture](docs/assets/demo-preview.png)

</details>

### CDO Multi-Year Request & Rate-Limit Flow

```mermaid
sequenceDiagram
    participant App
    participant CDOClient
    participant RateLimiter
    participant Retry as with_retry
    participant HttpClient
    participant CDO as CDO API v2

    App->>CDOClient: get_data_all(3-year range)
    CDOClient->>CDOClient: validate limit/offset & split_date_range(365d)
    loop Each 1-year chunk
        loop Each 1-based page (offset 1, 1001, ...)
            CDOClient->>Retry: execute attempt
            Retry->>RateLimiter: check UTC daily cap & acquire burst token
            alt Daily quota exhausted
                RateLimiter-->>Retry: fail fast (QuotaExceeded)
            else Token granted
                RateLimiter-->>Retry: 1 burst + 1 daily token charged
                Retry->>HttpClient: GET /data?... + token header
                HttpClient->>CDO: HTTPS GET (redirects disabled)
                CDO-->>HttpClient: 200 JSON or 429 + Retry-After
                alt Transient 429 / 5xx
                    Retry->>Retry: sleep min(Retry-After, max_delay)
                end
            end
            CDOClient->>CDOClient: bounded Glaze v9.1.0 decode & progress check
        end
    end
    CDOClient-->>App: Result<vector<DataRecord>>
```

### Access Data Service Tokenless Flow

```mermaid
sequenceDiagram
    participant App
    participant DS as DataServiceClient
    participant HttpClient
    participant ADS as Access Data Service

    App->>DS: get_data(CSV / JSON / SSV) or search_data()
    DS->>DS: validate dataset & encode query (literal CSV commas)
    DS->>HttpClient: GET /data/v1 or /search/v1/data (no auth header)
    HttpClient->>ADS: HTTPS GET (64 MiB body limit)
    ADS-->>HttpClient: CSV / JSON / SSV payload
    DS->>DS: DelimitedParser (BOM/CRLF) or Glaze v9.1.0 decode
    DS-->>App: Result<DataPointCollection> or Result<vector<DataSearchResult>>
```

## Quick Start

### Access Data Service (No Token Required)

```cpp
#include "ncei/ncei.hpp"
#include <iostream>

int main() {
    ncei::DataServiceClient::Config config;
    ncei::DataServiceClient client(std::move(config));

    ncei::DataRequestParams params;
    params.dataset = "daily-summaries";
    params.stations = {{"USW00013874"}};
    params.start_date = "2024-01-01";
    params.end_date = "2024-12-31";
    params.data_types = {{"TMAX", "TMIN", "PRCP"}};
    params.format = ncei::ResponseFormat::JSON;

    ncei::Result<ncei::DataPointCollection> data = client.get_data(params);
    if (!data) {
        std::cerr << data.error().message << "\n";
        return 1;
    }

    for (const ncei::DataPoint& point : data->records) {
        std::optional<double> tmax = point.get_double("TMAX");
        if (tmax) {
            std::cout << point.date << " TMAX=" << *tmax << "\n";
        }
    }
    return 0;
}
```

### CDO Web Services v2 (Free API Token)

```cpp
#include "ncei/ncei.hpp"
#include <iostream>

int main() {
    ncei::CDOClient::Config config;
    config.token = "YOUR_CDO_TOKEN"; // from ncei.noaa.gov/cdo-web/token
    ncei::CDOClient client(std::move(config));

    ncei::GetDataParams params;
    params.dataset_id = "GHCND";
    params.start_date = "2024-01-01";
    params.end_date = "2024-01-07";
    params.station_id = "GHCND:USW00013874";
    params.data_type_ids = {{"TMAX", "TMIN"}};

    ncei::Result<std::vector<ncei::DataRecord>> data = client.get_data_all(params);
    if (!data) {
        std::cerr << data.error().message << "\n";
        return 1;
    }

    for (const ncei::DataRecord& record : *data) {
        std::cout << record.date << " " << record.datatype << " = " << record.value << "\n";
    }
    return 0;
}
```

### Global Climate Monitoring Feeds (No Token Required)

```cpp
#include "ncei/ncei.hpp"
#include <iostream>

int main() {
    ncei::MonitoringClient::Config config;
    ncei::MonitoringClient client(std::move(config));

    ncei::Result<ncei::CagSeries> series = client.get_cag_global_annual(2020, 2024);
    if (!series) {
        std::cerr << series.error().message << "\n";
        return 1;
    }

    for (const ncei::ClimatePoint& pt : series->data) {
        std::cout << pt.period << ": " << pt.value << " " << series->units << "\n";
    }
    return 0;
}
```

## API Coverage

### CDO Web Services v2 (`CDOClient`, Token Required)

| Endpoint | Methods |
|----------|---------|
| Datasets | `get_datasets(params)`, `get_dataset(id)` |
| Data Categories | `get_data_categories(params)`, `get_data_category(id)` |
| Data Types | `get_data_types(params)`, `get_data_type(id)` |
| Location Categories | `get_location_categories(params)`, `get_location_category(id)` |
| Locations | `get_locations(params)`, `get_location(id)` |
| Stations | `get_stations(params)`, `get_station(id)` |
| Data | `get_data(params)`, `get_data_all(params)` |

### Access Data Service (`DataServiceClient`, Tokenless)

| Endpoint | Methods |
|----------|---------|
| Data (`data/v1`) | `get_data(params)`, `get_data_raw(params)` |
| Search (`search/v1/data`) | `search_data(params)` |
| Metadata (`support/v3`) | `get_dataset_metadata(dataset_id)` |

### Climate Monitoring (`MonitoringClient`, Tokenless)

| Feed | Method |
|------|--------|
| NCEI Climate at a Glance (Global Land + Ocean) | `get_cag_global_annual(start_year, end_year)` |
| NASA GISTEMP v4 Annual Index | `get_gistemp_global()` |
| NSIDC Sea Ice Index v4 (Monthly & Daily) | `get_nsidc_arctic_extent(monthly, month)` |

## Operational Contracts & Scope Caveats

- **Error model:** Request, HTTP, and parse failures return `ncei::Result<T>` (`std::expected<T, Error>`). Date helpers validate `YYYY-MM-DD` and throw `std::invalid_argument` / `std::out_of_range`; `CDOClient::get_data_all()` converts date exceptions into `ErrorCode::InvalidRequest`. Ordinary allocation failures may throw.
- **Rate limits & HTTP 429:** `CDOClient` enforces both a 5 req/sec token bucket and a 10,000/day UTC counter (covering this limiter instance only). Every retry consumes both budgets. Exhausted daily quotas fail fast with `ErrorCode::QuotaExceeded` rather than blocking until UTC midnight. `with_retry` honors HTTP `Retry-After` headers (delta-seconds and IMF-fixdate, capped at `RetryPolicy::max_delay`) and skips retries on HTTP 429 daily-quota exhaustion.
- **Bounds & security:** CDO request parameters validate `limit` in `[1, 1000]` and `offset >= 1` before consuming quota. `HttpClient` restricts protocols to `http,https`, caps decompressed response bodies at 64 MiB (`max_response_bytes = 0` disables the cap), and disables automatic redirects whenever extra request headers (such as the CDO `token` header) are present.
- **CSV / JSON parsing:** `DelimitedParser` strips leading UTF-8 BOMs and handles LF, CRLF, bare CR, quoted newlines, and RFC 4180 escaped quotes. Glaze v9.1.0 is private to `ncei_core` / `ncei_models` and never appears in installed headers; reads validate complete bounded buffers without requiring NUL termination.
- **NetCDF and PDF scope caveat:** `DataServiceClient::get_data()` intentionally rejects `ResponseFormat::PDF` and `ResponseFormat::NetCDF` upfront with `ErrorCode::InvalidRequest`. Raw PDF or NetCDF payloads can be downloaded verbatim through `DataServiceClient::get_data_raw()`, **no PDF or NetCDF decoder is included**, and `NCEI_ENABLE_NETCDF` is a reserved build option.
- **Thread safety:** `CDOClient`, `DataServiceClient`, `MonitoringClient`, and `HttpClient` require external synchronization (one client per thread or an external mutex). `RateLimiter` and `LruCache` are thread-safe.

## Building & Requirements

[Build and test from source on Windows 11 or Ubuntu under WSL 2](CONTRIBUTING.md#windows-11-and-ubuntu-on-wsl).

### Compiler & Dependency Floors

| Requirement | Minimum Version | Integration |
|-------------|-----------------|-------------|
| C++23 compiler | GCC 13+, Clang 17+ (Clang 18+ for `clang-tidy` / libFuzzer), AppleClang 16+, MSVC 19.44+ (VS 2022 17.14+) | Toolchain |
| CMake | 3.31+ | Build system |
| libcurl | 7.85+ (thread-safe `curl_global_init`) | `find_package(CURL 7.85 REQUIRED)` |
| Glaze | v9.1.0 (private; MIT) | `FetchContent` (pinned archive + SHA-256) |
| GoogleTest | v1.18.0 (tests only) | `FetchContent` (pinned archive + SHA-256) |
| Google Benchmark | v1.10.0 (opt-in benchmarks only) | `FetchContent` (pinned archive + SHA-256) |

### Common Commands

```bash
make build                                          # Release build
make test CMAKE_ARGS="-DNCEI_WARNINGS_AS_ERRORS=ON" # Build and run unit, property & corpus tests
make debug                                          # Separate Debug build in build-debug/
make bench                                          # Offline Glaze parse-throughput check
make docs                                           # Build Doxygen HTML reference in build-docs/html
make consumers                                      # Verify installed & FetchContent consumers
make lint                                           # Check clang-format + explicit local types
make format                                         # Format C++ sources in place
```

### CMake Options

| Option | Default | Description |
|--------|---------|-------------|
| `NCEI_BUILD_TESTS` | `ON` (top-level) | Build unit, property-based, and corpus-replay tests |
| `NCEI_BUILD_EXAMPLES` | `ON` (top-level) | Build example programs |
| `NCEI_BUILD_BENCHMARKS` | `OFF` | Build opt-in Google Benchmark suite (`benchmarks/`) |
| `NCEI_CHECK_PARSE_TIMING` | `OFF` | Enforce the parser time limit in Release CTest runs. CI enables this. `make bench` checks timing independently. |
| `NCEI_BUILD_FUZZERS` | `OFF` | Build LLVM Clang `libFuzzer` targets (`tests/fuzz/`); disables install targets |
| `NCEI_ENABLE_LTO` | `ON` (top-level) | Enable interprocedural optimization for Release builds |
| `NCEI_NATIVE_ARCH` | `OFF` | Pass `-march=native` on Release builds |
| `NCEI_ENABLE_NETCDF` | `OFF` | Reserved; no NetCDF decoder is included |
| `NCEI_ENABLE_SANITIZERS` | `OFF` | Enable non-recoverable ASan + UBSan (`-fno-sanitize-recover=all`) |
| `NCEI_ENABLE_THREAD_SANITIZER` | `OFF` | Enable ThreadSanitizer (mutually exclusive with ASan/fuzzers/MSVC) |
| `NCEI_ENABLE_COVERAGE` | `OFF` | Enable gcov coverage instrumentation |
| `NCEI_WARNINGS_AS_ERRORS` | `OFF` | Enable `-Werror` / `/WX` on repo-owned targets |

Embedded builds (`FetchContent` / `add_subdirectory`) default tests, examples, benchmarks, fuzzers, and LTO to `OFF` and preserve parent release flags.

## Using as a Dependency

### CMake `FetchContent`

```cmake
include(FetchContent)
FetchContent_Declare(ncei-cpp
    GIT_REPOSITORY https://github.com/Reddimus/ncei-cpp.git
    GIT_TAG v0.5.1
)
FetchContent_MakeAvailable(ncei-cpp)
target_link_libraries(myapp PRIVATE ncei::ncei)
```

### Installed CMake Package

```cmake
find_package(ncei CONFIG REQUIRED)
target_link_libraries(myapp PRIVATE ncei::ncei)
```

### vcpkg & Homebrew Scaffolding

- **vcpkg:** Root [vcpkg.json](vcpkg.json) pins the manifest baseline; [ports/ncei-cpp/](ports/ncei-cpp/) and [versions/](versions/) provide custom filesystem-registry scaffolding with offline `glaze v9.1.0` staging (`git-tree` entries are populated once the release tag is published).
- **Homebrew:** [Formula/ncei-cpp.rb](Formula/ncei-cpp.rb) provides formula scaffolding with offline `glaze v9.1.0` resource staging (use `--HEAD` until tagged release checksums are populated).

## Examples

```bash
export NCEI_CDO_TOKEN="your_token_here"
make run-basic_cdo_usage        # List CDO datasets and categories
make run-historical_temperature # Daily TMAX/TMIN for a station
make run-multi_year_data        # Automatic 1-year date splitting
make run-format_comparison      # CSV vs JSON comparison (no token)
make run-data_service_search    # Dataset field metadata (no token)
```

## References

- [CDO Web Services v2 Documentation](https://www.ncei.noaa.gov/cdo-web/webservices/v2)
- [NCEI Access Data Service API Documentation](https://www.ncei.noaa.gov/support/access-data-service-api-user-documentation)
- [NCEI Climate at a Glance](https://www.ncei.noaa.gov/access/monitoring/climate-at-a-glance/)
- [CDO API Token Registration](https://www.ncei.noaa.gov/cdo-web/token)
- [API Reference (Doxygen)](https://reddimus.github.io/ncei-cpp/)

## Contributing & License

See [CONTRIBUTING.md](CONTRIBUTING.md) for local build, sanitizer, `clang-tidy`, fuzzing, benchmark, and consumer verification instructions. Security disclosures follow [SECURITY.md](SECURITY.md).

Licensed under the [MIT License](LICENSE).
