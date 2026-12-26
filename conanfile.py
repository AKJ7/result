"""Conan 2 recipe for `result`, the header-only library.

    conan create .                      package it and build test_package/ against it
    conan install --requires=result/<version>  use it from another project

The version comes from cx.toml, which stays the only place it is written.
"""

import os
import re

from conan import ConanFile
from conan.tools.build import check_min_cppstd
from conan.tools.files import copy, load


class ResultConan(ConanFile):
    name = "result"
    description = (
        "Rust's Result<T, E> for C++20: every method of std::result::Result, "
        "plus std::expected interop and a portable ? operator"
    )
    license = "MIT"
    author = "AKJ7"
    url = "https://github.com/AKJ7/result"
    homepage = "https://github.com/AKJ7/result"
    topics = ("result", "error-handling", "expected", "option", "rust", "header-only")
    package_type = "header-library"
    settings = "os", "arch", "compiler", "build_type"
    exports = "cx.toml"
    exports_sources = "include/*", "modules/*", "tools/*", "LICENSE"
    no_copy_source = True

    def set_version(self):
        manifest = load(self, os.path.join(self.recipe_folder, "cx.toml"))
        match = re.search(r'^version = "([^"]+)"', manifest, re.MULTILINE)
        if not match:
            raise ValueError("no version in cx.toml")
        self.version = match.group(1)

    def layout(self):
        self.folders.source = "."

    def package_id(self):
        self.info.clear()

    def validate(self):
        check_min_cppstd(self, 20)

    def package(self):
        copy(self, "*.hpp", os.path.join(self.source_folder, "include"),
             os.path.join(self.package_folder, "include"))
        copy(self, "result.cppm", os.path.join(self.source_folder, "modules"),
             os.path.join(self.package_folder, "share", "result", "modules"))
        for tool in ("gdb", "lldb", "natvis"):
            copy(self, "*", os.path.join(self.source_folder, "tools", tool),
                 os.path.join(self.package_folder, "share", "result", tool))
        copy(self, "LICENSE", self.source_folder, os.path.join(self.package_folder, "licenses"))

    def package_info(self):
        self.cpp_info.bindirs = []
        self.cpp_info.libdirs = []
        self.cpp_info.set_property("cmake_file_name", "result")
        self.cpp_info.set_property("cmake_target_name", "result::result")
        self.cpp_info.set_property("pkg_config_name", "result")
