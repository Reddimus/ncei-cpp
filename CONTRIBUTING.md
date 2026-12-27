# Contributing

Thank you for contributing to **ncei-cpp**.

## Prerequisites

- CMake 3.31+ and Ninja (recommended) or Make
- C++23 compiler (GCC 13+, Clang 17+, AppleClang 16+, or MSVC 19.44+)
- libcurl 7.85+ with thread-safe initialization
- Python 3, `clang-format` (LLVM 18+), and `doxygen` (for API docs)
- Optional: LLVM Clang 18+ (`clang-tidy`, `libFuzzer`) and Node/npx (`markdownlint-cli2`)

Glaze v9.1.0, GoogleTest v1.18.0, and opt-in Google Benchmark v1.10.0 are fetched by CMake using pinned release archives and SHA-256 hashes.

## Windows 11 and Ubuntu on WSL

Run these commands from the repository root. Each platform needs its own build directory.

### Windows 11 or later (x64)

Install Visual Studio 2022 17.14+ with **Desktop development with C++**, Git, Python 3,
Ninja and CMake 3.31+. From Start, open **x64 Native Tools Command Prompt
for VS 2022** and run `powershell -NoProfile`. Check that `$env:VSCMD_ARG_TGT_ARCH`
prints `x64` and `cl` reports version 19.44 or newer for x64.
If `cmake --version` selects an older bundled copy, put the newer CMake
`bin` directory first on `PATH` in that shell. Set `$env:VCPKG_ROOT` to a
[bootstrapped vcpkg checkout](https://learn.microsoft.com/vcpkg/get_started/get-started).
CMake installs dependencies from `vcpkg.json` on the first configure.

```powershell
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build-windows --parallel 4
ctest --test-dir build-windows --output-on-failure
```

### Ubuntu on WSL 2

Use Ubuntu 24.04 or 26.04 with GCC 13+ and CMake 3.31+. Clone with Linux Git
under `~/src` and run the commands in Ubuntu.
Ubuntu 24.04 ships CMake 3.28, so the commands below install a newer copy with pipx.

```bash
sudo apt update
sudo apt install build-essential git cmake ninja-build pkg-config python3 pipx \
  libcurl4-openssl-dev
. /etc/os-release
if [ "$VERSION_ID" = "24.04" ]; then
  pipx install 'cmake>=3.31'
  export PATH="$HOME/.local/bin:$PATH"
fi
cmake -S . -B build-wsl -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-wsl --parallel 4
ctest --test-dir build-wsl --output-on-failure
```

## Day-to-Day Verification Loop

```sh
make format
make lint
make test CMAKE_ARGS="-DNCEI_WARNINGS_AS_ERRORS=ON"
make consumers
make docs
python3 tools/test_install_hooks.py
npx --yes markdownlint-cli2 "**/*.md"
```

- `make format` formats `src/`, `include/`, `tests/`, `examples/`, and `benchmarks/`.
- `make lint` checks formatting (respecting `CLANG_FORMAT=...`) and runs `tools/cpp_auto_audit.py`.
- `make consumers` installs the SDK into a scratch prefix, verifies no private dependency headers (`glaze`, `gtest`, `gmock`, `benchmark`) leak, compiles every C++ snippet from `README.md`, and tests both installed `find_package(ncei)` and `FetchContent` consumers.
- `make install-hooks` installs a lint-only Git `pre-commit` hook while preserving custom hooks (verified by `python3 tools/test_install_hooks.py`).

## Sanitizers, Static Analysis & Benchmarks

### AddressSanitizer + UndefinedBehaviorSanitizer (Non-Recoverable)

```sh
cmake -S . -B build-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DNCEI_ENABLE_SANITIZERS=ON \
  -DNCEI_ENABLE_LTO=OFF \
  -DNCEI_WARNINGS_AS_ERRORS=ON
cmake --build build-asan -j
ASAN_OPTIONS=detect_leaks=1:strict_string_checks=1:abort_on_error=1 \
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  ctest --test-dir build-asan --output-on-failure
```

### ThreadSanitizer

```sh
cmake -S . -B build-tsan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DNCEI_ENABLE_THREAD_SANITIZER=ON \
  -DNCEI_ENABLE_LTO=OFF \
  -DNCEI_WARNINGS_AS_ERRORS=ON
cmake --build build-tsan -j
TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 \
  ctest --test-dir build-tsan --output-on-failure
```

### `clang-tidy`

```sh
cmake -S . -B build-tidy -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=clang++-18 \
  -DCMAKE_CXX_FLAGS="-stdlib=libc++" \
  -DCMAKE_EXE_LINKER_FLAGS="-stdlib=libc++" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DNCEI_BUILD_TESTS=OFF -DNCEI_BUILD_EXAMPLES=OFF -DNCEI_ENABLE_LTO=OFF
find src -name '*.cpp' | sort | xargs clang-tidy-18 -p build-tidy --quiet
```

### Google Benchmark Suite

```sh
cmake -S . -B build-bench -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DNCEI_BUILD_BENCHMARKS=ON \
  -DNCEI_WARNINGS_AS_ERRORS=ON
cmake --build build-bench -j
./build-bench/benchmarks/ncei_benchmarks --benchmark_dry_run=true
```

Global `operator new` / `operator delete` allocation counters live in `benchmarks/alloc_counter.{hpp,cpp}` as a separate translation unit to stay warning-clean on GCC 15 (`-Werror=mismatched-new-delete`).

## Fuzzing with LLVM Clang (`libFuzzer`)

`NCEI_BUILD_FUZZERS` requires LLVM Clang (AppleClang, GCC, and MSVC are rejected) and disables install targets so instrumented libraries are never installed.

Always copy the committed seed corpus into a temporary scratch directory before exploratory runs so new inputs do not dirty `tests/fuzz/corpus/`:

```sh
cmake -S . -B build-fuzz -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DNCEI_BUILD_FUZZERS=ON \
  -DNCEI_BUILD_TESTS=OFF \
  -DNCEI_BUILD_EXAMPLES=OFF \
  -DNCEI_ENABLE_LTO=OFF \
  -DNCEI_WARNINGS_AS_ERRORS=ON
cmake --build build-fuzz -j

# Deterministic replay of committed seeds (zero mutations)
for target in fuzz_cdo_json fuzz_data_service fuzz_monitoring fuzz_date_url; do
  ./build-fuzz/tests/fuzz/$target -runs=0 tests/fuzz/corpus/$target/*
done

# Exploratory fuzzing inside a scratch corpus directory
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
for target in fuzz_cdo_json fuzz_data_service fuzz_monitoring fuzz_date_url; do
  mkdir -p "$scratch/$target"
  cp tests/fuzz/corpus/$target/* "$scratch/$target/"
  ./build-fuzz/tests/fuzz/$target "$scratch/$target" -runs=2000
done
```

On macOS, pass `-DCMAKE_CXX_COMPILER=$(brew --prefix llvm)/bin/clang++` (Homebrew LLVM Clang) and ensure `SDKROOT=$(xcrun --show-sdk-path)`.

## Coding Conventions

- C++23, namespace `ncei`, tabs (4-width), 100-column limit.
- Use explicit local types everywhere except iterators, structured bindings, and lambda closures (`tools/cpp_auto_audit.py`).
- Keep Glaze private (`src/json.hpp`, bounded reads with `null_terminated = false`, `skip_null_members_on_read = true`, `validate_trailing_whitespace = true`).
- Encode opaque URL components via `src/url.hpp` while preserving literal `,` separators in comma-delimited parameters (`encode_csv` / `encode_csv_string`).
- Return expected request, HTTP, and parse failures via `Result<T>`; date helpers validate `YYYY-MM-DD` and throw (`get_data_all` converts date errors into `Result` failures).
- Avoid duplicating multi-line blocks across `src/` and `include/`; factor shared helpers cleanly.
- Update `CHANGELOG.md` for user-visible changes and add regression tests for bug fixes.

## Releasing

See [RELEASING.md](RELEASING.md) for the release checklist and tag workflow. Contributions are licensed under the MIT License.
