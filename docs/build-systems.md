# Using `result` without cx

`result` is header-only, so any build that puts `include/` on the include path and compiles as
C++20 can use it. The repository also carries the configuration of six build systems and package
managers. Each one gives the same library: the headers under `include/result/` and the C++20
module `modules/result.cppm` (`import result;`).

| Build system | Files | What you get | Version from |
| --- | --- | --- | --- |
| [cx](#cx) | `cx.toml` | the package, tests, examples, benchmarks, docs | `cx.toml` |
| [CMake](#cmake) | `CMakeLists.txt`, `cmake/` | `result::result`, `find_package(result)`, tests, examples, benchmarks | `cx.toml` |
| [Conan 2](#conan-2) | `conanfile.py`, `test_package/` | the package `result/<version>` | `cx.toml` |
| [vcpkg](#vcpkg) | `vcpkg.json`, `ports/result/` | an overlay port, and the test dependencies of the CMake build | its own manifests |
| [xmake](#xmake) | `xmake.lua` | the target `result`, tests, examples, benchmarks | `cx.toml` |
| [mcpp](#mcpp) | `mcpp.toml` | the package `akj7.result`, the module, tests | its own manifest |

`cx.toml` holds the version. CMake, Conan and xmake read it from there; `vcpkg.json`,
`ports/result/vcpkg.json` and `mcpp.toml` repeat it, and `scripts/release.sh` stops a release whose
manifests disagree.

## What an installed package contains

The CMake install, the Conan package, the vcpkg port and `xmake install` lay out the same files:

| Path | Content |
| --- | --- |
| `include/result/` | the headers |
| `share/result/modules/result.cppm` | the module interface unit, to add to your build (see [Modules](#modules)) |
| `share/result/gdb/`, `share/result/lldb/`, `share/result/natvis/` | the debugger printers |
| `share/cmake/result/` (CMake), `share/result/` (vcpkg) | the CMake package: `result-config.cmake` and its version file (Conan's `CMakeDeps` generates its own) |

Conan puts the license under `licenses/`, vcpkg puts it under `share/result/copyright`, and the
others put it under `share/doc/result/`.

## cx

The project's own build: see [Usage](../README.md#usage) and [Development](../README.md#development)
in the README.

```toml
[dependencies]
result = "^1"
```

## CMake

CMake 3.23 or newer. The library is the interface target `result::result`, which requires C++20
(`cxx_std_20`) from whatever links it.

From an installed copy:

```cmake
find_package(result 1 CONFIG REQUIRED)
target_link_libraries(app PRIVATE result::result)
```

The version check accepts any 1.x at or above the one asked for (`SameMajorVersion`).

From source, without installing:

```cmake
include(FetchContent)
FetchContent_Declare(result GIT_REPOSITORY https://github.com/AKJ7/result GIT_TAG <tag>)
FetchContent_MakeAvailable(result)
target_link_libraries(app PRIVATE result::result)
```

`add_subdirectory(<checkout>)` works the same way. As a subproject it defines only the library:
no tests, and no install rules unless `RESULT_INSTALL` is on.

Building this repository:

```console
$ cmake -B build -DRESULT_BUILD_EXAMPLES=ON -DRESULT_BUILD_BENCHMARKS=ON
$ cmake --build build
$ ctest --test-dir build
$ cmake --install build --prefix <dir>
```

| Option | Default | Effect |
| --- | --- | --- |
| `RESULT_BUILD_TESTS` | on at the top level | one GoogleTest program per `tests/*.cpp`, registered with CTest |
| `RESULT_BUILD_EXAMPLES` | off | one program per `examples/*.cpp`, `example_<name>` (`testing` only together with the tests) |
| `RESULT_BUILD_BENCHMARKS` | off | one program per `benches/*.cpp`, `bench_<name>` |
| `RESULT_WARNINGS_AS_ERRORS` | off | `-Werror` (`/WX`) for the programs above |
| `RESULT_INSTALL` | on at the top level | the install rules |
| `RESULT_CMAKE_DIR` | `share/cmake/result` | where the CMake package is installed |

The tests, examples and benchmarks build with the warnings of cx's `strict` lint level. The tests
use an installed GoogleTest (1.14 or newer) when `find_package(GTest)` finds one, and otherwise
download v1.17.0, with GoogleMock (without it, `testing_matchers.cpp` is skipped); the benchmarks do the same with Google Benchmark (1.8 or newer, else v1.10.0).
Every test file is its own program, as with cx: `no_format.cpp`, `panic_abort.cpp` and `testing_minimal.cpp` define
`RESULT_NO_FORMAT` and `RESULT_NO_EXCEPTIONS`, which every translation unit of a program must agree
on.

## Conan 2

`conanfile.py` is a header-library recipe; its package ID doesn't depend on the settings, so one
package serves every configuration. `validate()` requires C++20 (`compiler.cppstd=20` or newer in
the profile).

```console
$ conan create .
```

packages it into the local cache and builds and runs `test_package/` against it. Then, in a
consumer:

```python
def requirements(self):
    self.requires("result/1.5.0")
```

With the `CMakeDeps` generator, `find_package(result CONFIG REQUIRED)` and `result::result` work as
with an installed CMake package; `PkgConfigDeps` writes `result.pc`. The recipe isn't on
ConanCenter.

## vcpkg

`ports/result/` is an overlay port that builds from the checkout it is in, through the CMake
build:

```console
$ vcpkg install result --overlay-ports=<checkout>/ports
```

In a manifest project, add the port directory to `vcpkg-configuration.json` and depend on it in
`vcpkg.json`:

```json
{ "overlay-ports": ["<checkout>/ports"] }
```

```json
{ "dependencies": ["result"] }
```

Then `find_package(result CONFIG REQUIRED)` and `result::result`, as with CMake. The port isn't in
vcpkg's registry: a registry port downloads a tagged release, which needs a tag that contains the
CMake build.

The root `vcpkg.json` is the manifest of this repository: its `tests` and `benchmarks` features
provide GoogleTest and Google Benchmark to the CMake build, instead of downloading them.

```console
$ cmake -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake \
        -DVCPKG_MANIFEST_FEATURES="tests;benchmarks" -DRESULT_BUILD_BENCHMARKS=ON
```

## xmake

xmake 2.8.5 or newer. In another xmake project:

```lua
includes("<checkout>")

target("app")
    set_kind("binary")
    add_files("src/*.cpp")
    add_deps("result")
```

Building this repository:

```console
$ xmake f --tests=y --examples=y --benchmarks=y --werror=y
$ xmake
$ xmake test
$ xmake install -o <dir>
```

The options are off by default. The tests and benchmarks take GoogleTest and Google Benchmark from
xmake's package repository, and build with the same warnings as with CMake.

## mcpp

[mcpp](https://github.com/mcpp-community/mcpp) is a modules-first build tool, and the mcpp package
*is* the module: its library root is `modules/result.cppm`. It also exports `include/`, so its
consumers can include the headers instead of importing.

The package is in the [mcpp index](https://mcpplibs.github.io/mcpp-index/), so
`mcpp add akj7.result@1.5.0` adds it:

```toml
[dependencies]
akj7.result = "1.5.0"   # any 1.x from 1.5.0 on
# or, from git or a checkout:
akj7.result = { git = "https://github.com/AKJ7/result", tag = "<tag>" }
akj7.result = { path = "<checkout>" }
```

```cpp
import result;
#include <result/macros.hpp>   // RESULT_TRY, RESULT_MAIN, ...: macros can't be exported
```

mcpp compiles a module graph at one standard, the root package's, so the module follows the
consumer's `standard` (C++23 gives the `std::expected` interop). The package's identity is
`akj7.result`: the namespace is the dotted part, and a bare `result` would mean the default
`mcpplibs` namespace.

Building and testing this repository:

```console
$ mcpp build
$ mcpp test
```

`mcpp test` builds every `tests/*.cpp` as its own program with GoogleTest (`compat.gtest`).
`tests/headers/` and `tests/debuggers/` aren't tests mcpp runs: the scripts in `scripts/` drive
them. mcpp builds with its own toolchain (GCC 16 by default, downloaded on first use), not the
system compiler.

## Modules

`import result;` needs GCC 15, or Clang 20 or newer. Where to find the module interface unit:

- **mcpp** builds it as the package; nothing to add.
- **CMake**: the package that the CMake install and vcpkg provide sets `result_MODULE_INTERFACE` to
  its path. Add it to a
  `CXX_MODULES` file set of one of your targets (CMake 3.28 or newer, with Ninja):

  ```cmake
  find_package(result 1 CONFIG REQUIRED)
  cmake_path(GET result_MODULE_INTERFACE PARENT_PATH result_module_dir)
  add_library(result_module)
  target_sources(result_module PUBLIC FILE_SET CXX_MODULES
                 BASE_DIRS "${result_module_dir}" FILES "${result_MODULE_INTERFACE}")
  target_link_libraries(result_module PUBLIC result::result)
  ```

  From source, the file is `modules/result.cppm` in the checkout.
- **Conan, xmake**: `share/result/modules/result.cppm` in the installed package.
- **cx**: copy it into your package's `src/`.

Include `<coroutine>` before the import to use `co_await` with `Result` and `Option`. Every
translation unit must agree on `RESULT_NO_EXCEPTIONS` and `RESULT_NO_FORMAT`, the module's
included.
