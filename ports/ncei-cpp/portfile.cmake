vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Reddimus/ncei-cpp
    REF "v${VERSION}"
    SHA512 13692df6e68f251455c5c5be6a634a22994d7cbc6834827289d9beba429d284639d886549ac86316f2a22f380c5054f1f2dd29985012d35594c8d31c9184b8b1
    HEAD_REF main
)

vcpkg_from_github(
    OUT_SOURCE_PATH GLAZE_SOURCE_PATH
    REPO stephenberry/glaze
    REF v9.1.0
    SHA512 220c4648ffe06959f3a524df632f972c92c5cf419edf5e71b17201b49bda339730cb3c33b8d07b042c4e7917c1d221d212e7ca640dc1f666acf8b4138a6e3f7d
    HEAD_REF main
)

vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        "-DFETCHCONTENT_SOURCE_DIR_GLAZE=${GLAZE_SOURCE_PATH}"
        -DNCEI_BUILD_TESTS=OFF
        -DNCEI_BUILD_EXAMPLES=OFF
        -DNCEI_BUILD_BENCHMARKS=OFF
        -DNCEI_BUILD_FUZZERS=OFF
        -DNCEI_ENABLE_LTO=OFF
)

vcpkg_cmake_build()
vcpkg_cmake_install()

vcpkg_cmake_config_fixup(
    PACKAGE_NAME ncei
    CONFIG_PATH lib/cmake/ncei
)

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
