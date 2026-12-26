-- xmake build of `result`: the header-only library as the target `result`, its installation, and
-- the tests, examples and benchmarks.
--
--   xmake f --tests=y && xmake && xmake test
--   xmake f --examples=y --benchmarks=y && xmake
--   xmake install -o <dir>
--
-- The version comes from cx.toml, which stays the only place it is written.

set_project("result")
set_xmakever("2.8.5")
set_languages("c++20")
add_rules("mode.debug", "mode.release")

option("tests", {default = false, description = "Build the tests"})
option("examples", {default = false, description = "Build the examples"})
option("benchmarks", {default = false, description = "Build the benchmarks"})
option("werror", {default = false, description = "Treat warnings as errors in the tests, examples and benchmarks"})

if has_config("tests") then
    add_requires("gtest", {configs = {main = true, gmock = true}})
end
if has_config("benchmarks") then
    add_requires("benchmark")
end

target("result")
    set_kind("headeronly")
    add_includedirs("include", {public = true})
    add_headerfiles("include/(result/**.hpp)")
    add_installfiles("modules/result.cppm", {prefixdir = "share/result/modules"})
    add_installfiles("tools/(gdb/*)", "tools/(lldb/*)", "tools/(natvis/*)", {prefixdir = "share/result"})
    add_installfiles("LICENSE", {prefixdir = "share/doc/result"})
    on_load(function (target)
        local manifest = io.readfile(path.join(os.projectdir(), "cx.toml"))
        target:set("version", assert(manifest:match('\nversion = "([%d%.]+)"'), "no version in cx.toml"))
    end)
target_end()

-- A test, example or benchmark program, with the warnings of cx's `strict` lint level.
local function program(name, source)
    target(name)
        set_kind("binary")
        set_default(false)
        add_files(source)
        add_deps("result")
        set_policy("build.warning", true)
        if has_config("werror") then
            set_warnings("allextra", "pedantic", "error")
        else
            set_warnings("allextra", "pedantic")
        end
        add_cxxflags("-Wconversion", "-Wimplicit-fallthrough", "-Wnon-virtual-dtor", "-Woverloaded-virtual",
                     "-Wshadow", "-Wsign-conversion", {tools = {"gcc", "clang"}})
        add_cxxflags("/permissive-", "/utf-8", {tools = "cl"})
end

-- Every file is its own test program, as with cx: some define RESULT_NO_EXCEPTIONS or
-- RESULT_NO_FORMAT, which every translation unit of a program must agree on.
if has_config("tests") then
    for _, source in ipairs(os.files(path.join(os.scriptdir(), "tests", "*.cpp"))) do
        program("test_" .. path.basename(source), source)
            set_default(true)
            add_includedirs("tests")
            add_packages("gtest")
            add_tests("default")
        target_end()
    end
end

if has_config("examples") then
    for _, source in ipairs(os.files(path.join(os.scriptdir(), "examples", "*.cpp"))) do
        -- The `testing` example is a test suite: it needs the GoogleTest package of the tests.
        local testing = path.basename(source) == "testing"
        if not testing or has_config("tests") then
            program("example_" .. path.basename(source), source)
                set_default(true)
                if testing then
                    add_packages("gtest")
                end
            target_end()
        end
    end
end

if has_config("benchmarks") then
    for _, source in ipairs(os.files(path.join(os.scriptdir(), "benches", "*.cpp"))) do
        program("bench_" .. path.basename(source), source)
            set_default(true)
            add_packages("benchmark")
        target_end()
    end
end
