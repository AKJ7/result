# vcpkg overlay port of `result`, built from this checkout:
#
#   vcpkg install result --overlay-ports=<checkout>/ports
#
# or, in a manifest project, "vcpkg-configuration.json": { "overlay-ports": ["<checkout>/ports"] }.

set(SOURCE_PATH "${CMAKE_CURRENT_LIST_DIR}/../..")

set(VCPKG_BUILD_TYPE release) # header-only

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DRESULT_BUILD_TESTS=OFF
        -DRESULT_BUILD_EXAMPLES=OFF
        -DRESULT_BUILD_BENCHMARKS=OFF
        -DRESULT_INSTALL=ON
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH share/cmake/result)

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/share/doc")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
