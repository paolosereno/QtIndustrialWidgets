# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

# The library as a subproject (#248). Configures tests/subproject (a parent project with its own `docs` target that
# adds the library with add_subdirectory()) in a scratch directory, and checks that:
# - the configure succeeds (no clash of target names), with the docs of the library on too;
# - the tests, the examples, the docs, the Designer plugin and the benchmarks are off, with no message;
# - the OBJECT libraries of the library carry the qiw_ prefix and POSITION_INDEPENDENT_CODE ON;
# - with GCC and Clang, every source of src/internal is compiled with -fPIC (compile_commands.json, Ninja and
#   Makefiles generators);
# - the parent builds a widget of the library through QtIndustrialWidgets::QtIndustrialWidgets;
# - the old option names (BUILD_EXAMPLES, …) still work, with a deprecation message, and the new names win over them;
# - as the top-level project, the four options are on by default.
#
# Usage: cmake -DSOURCE_DIR=<repository> -DWORK_DIR=<scratch directory> -DGENERATOR=<CMake generator>
#              [-DGENERATOR_PLATFORM=…] [-DGENERATOR_TOOLSET=…] [-DCXX_COMPILER=…] [-DCXX_COMPILER_ID=…]
#              [-DQT6_DIR=<dir of Qt6Config.cmake>] [-DBUILD_TYPE=Release] -P SubprojectTest.cmake

cmake_minimum_required(VERSION 3.16)
foreach(var SOURCE_DIR WORK_DIR GENERATOR)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} is required")
    endif()
endforeach()
if(NOT BUILD_TYPE)
    set(BUILD_TYPE Release)
endif()

set(common_args -G "${GENERATOR}")
if(GENERATOR_PLATFORM)
    list(APPEND common_args -A "${GENERATOR_PLATFORM}")
endif()
if(GENERATOR_TOOLSET)
    list(APPEND common_args -T "${GENERATOR_TOOLSET}")
endif()
if(CXX_COMPILER AND NOT GENERATOR MATCHES "Visual Studio|Xcode")
    list(APPEND common_args "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}")
endif()
if(QT6_DIR)
    list(APPEND common_args "-DQt6_DIR=${QT6_DIR}")
endif()
list(APPEND common_args "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")

set(failures 0)
macro(fail text)
    message(STATUS "FAIL  ${case}: ${text}")
    math(EXPR failures "${failures} + 1")
endmacro()
macro(ok text)
    message(STATUS "ok    ${case}: ${text}")
endmacro()

# configure(<binary dir> <source dir> <arguments>...): sets `result` and `output` (stdout and stderr)
function(configure binary_dir source_dir)
    file(REMOVE_RECURSE "${binary_dir}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${source_dir}" -B "${binary_dir}" ${common_args} ${ARGN}
        RESULT_VARIABLE r OUTPUT_VARIABLE o ERROR_VARIABLE o)
    set(result "${r}" PARENT_SCOPE)
    set(output "${o}" PARENT_SCOPE)
endfunction()

# expect_report(<binary dir> <line>...): each line is in qiw_report.txt of the parent
macro(expect_report binary_dir)
    if(EXISTS "${binary_dir}/qiw_report.txt")
        file(STRINGS "${binary_dir}/qiw_report.txt" report)
    else()
        set(report "")
    endif()
    foreach(line ${ARGN})
        if(line IN_LIST report)
            ok("${line}")
        else()
            fail("'${line}' not reported")
        endif()
    endforeach()
endmacro()

# expect_no_report(<binary dir> <line>...)
macro(expect_no_report binary_dir)
    file(STRINGS "${binary_dir}/qiw_report.txt" report)
    foreach(line ${ARGN})
        if(line IN_LIST report)
            fail("'${line}' reported")
        else()
            ok("no '${line}'")
        endif()
    endforeach()
endmacro()

set(parent "${SOURCE_DIR}/tests/subproject")
set(parent_args "-DQIW_SOURCE_DIR=${SOURCE_DIR}")

# --- 1. Defaults in a subproject, and a widget built through the exported target name ---------------------------------
set(case "subproject defaults")
set(dir "${WORK_DIR}/defaults")
configure("${dir}" "${parent}" ${parent_args} -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)
if(NOT result EQUAL 0)
    fail("configure failed (${result}):\n${output}")
else()
    ok("configure succeeds beside the parent's own 'docs' target")
    if(output MATCHES "[Dd]eprecat")
        fail("deprecation message without any old option name:\n${output}")
    else()
        ok("no deprecation message")
    endif()
    expect_report("${dir}"
        "option QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN=OFF"
        "option QTINDUSTRIALWIDGETS_BUILD_EXAMPLES=OFF"
        "option QTINDUSTRIALWIDGETS_BUILD_TESTS=OFF"
        "option QTINDUSTRIALWIDGETS_BUILD_DOCS=OFF"
        "option QTINDUSTRIALWIDGETS_BUILD_BENCHMARKS=OFF"
        "target QtIndustrialWidgets::QtIndustrialWidgets")
    expect_no_report("${dir}" "target QtIndustrialWidgetsGallery" "target tst_StripChart" "target qiw_docs")
    set(objects 0)
    foreach(line IN LISTS report)
        if(line MATCHES "^object ([^ ]+) PIC=(.*)$")
            math(EXPR objects "${objects} + 1")
            set(object "${CMAKE_MATCH_1}")
            set(pic "${CMAKE_MATCH_2}")
            if(NOT object MATCHES "^qiw_")
                fail("OBJECT library ${object} without the qiw_ prefix")
            endif()
            if(NOT pic)
                fail("OBJECT library ${object}: POSITION_INDEPENDENT_CODE is '${pic}'")
            endif()
        endif()
    endforeach()
    if(objects EQUAL 0)
        fail("no OBJECT library reported")
    else()
        ok("${objects} OBJECT libraries checked for the prefix and POSITION_INDEPENDENT_CODE")
    endif()
    # The compile commands of the library's own sources (Ninja and Makefiles; GCC and Clang): each with -fPIC, which
    # without POSITION_INDEPENDENT_CODE the sources of an OBJECT library that links no Qt do not get (#248)
    if(EXISTS "${dir}/compile_commands.json" AND CXX_COMPILER_ID MATCHES "GNU|Clang"
       AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.19) # string(JSON)
        file(READ "${dir}/compile_commands.json" commands)
        string(JSON count LENGTH "${commands}")
        math(EXPR last "${count} - 1")
        set(checked 0)
        foreach(i RANGE ${last})
            string(JSON file GET "${commands}" ${i} file)
            string(JSON command GET "${commands}" ${i} command)
            file(TO_CMAKE_PATH "${file}" file)
            if(file MATCHES "/src/internal/[^/]+\\.cpp$")
                math(EXPR checked "${checked} + 1")
                if(NOT command MATCHES " -fPIC( |$)")
                    fail("${file} is compiled without -fPIC")
                endif()
            endif()
        endforeach()
        if(checked EQUAL 0)
            fail("no source of src/internal in compile_commands.json")
        else()
            ok("${checked} sources of src/internal compiled with -fPIC")
        endif()
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${dir}" --target consumer --config "${BUILD_TYPE}" --parallel
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        fail("the consumer does not build (${result}):\n${output}")
    else()
        ok("the consumer builds a RadialGauge with QtIndustrialWidgets::QtIndustrialWidgets")
    endif()
endif()

# --- 2. The old option names: still read, with a deprecation message --------------------------------------------------
set(case "old option names")
set(dir "${WORK_DIR}/old-names")
configure("${dir}" "${parent}" ${parent_args} -DBUILD_EXAMPLES=ON -DBUILD_TESTS=OFF)
if(NOT result EQUAL 0)
    fail("configure failed (${result}):\n${output}")
else()
    foreach(option EXAMPLES TESTS)
        if(output MATCHES "BUILD_${option} is deprecated[^\n]*\n?[^\n]*QTINDUSTRIALWIDGETS_BUILD_${option}")
            ok("deprecation message for BUILD_${option}")
        else()
            fail("no deprecation message for BUILD_${option}:\n${output}")
        endif()
    endforeach()
    expect_report("${dir}"
        "option QTINDUSTRIALWIDGETS_BUILD_EXAMPLES=ON"
        "option QTINDUSTRIALWIDGETS_BUILD_TESTS=OFF"
        "target QtIndustrialWidgetsGallery")
endif()

# --- 3. A new name wins over its old name, without the message ---------------------------------------------------------
set(case "new name wins")
set(dir "${WORK_DIR}/new-names")
configure("${dir}" "${parent}" ${parent_args} -DBUILD_EXAMPLES=OFF -DQTINDUSTRIALWIDGETS_BUILD_EXAMPLES=ON)
if(NOT result EQUAL 0)
    fail("configure failed (${result}):\n${output}")
else()
    if(output MATCHES "BUILD_EXAMPLES is deprecated")
        fail("deprecation message for BUILD_EXAMPLES though QTINDUSTRIALWIDGETS_BUILD_EXAMPLES is set:\n${output}")
    else()
        ok("no deprecation message")
    endif()
    expect_report("${dir}" "option QTINDUSTRIALWIDGETS_BUILD_EXAMPLES=ON" "target QtIndustrialWidgetsGallery")
endif()

# --- 4. The docs on in a subproject: the library's docs target beside the parent's -----------------------------------
set(case "docs in a subproject")
set(dir "${WORK_DIR}/docs")
configure("${dir}" "${parent}" ${parent_args} -DQTINDUSTRIALWIDGETS_BUILD_DOCS=ON)
if(NOT result EQUAL 0)
    fail("configure failed (${result}):\n${output}")
else()
    ok("configure succeeds beside the parent's own 'docs' target")
    expect_report("${dir}" "option QTINDUSTRIALWIDGETS_BUILD_DOCS=ON")
    # Without Doxygen the library adds no docs target (CMakeLists.txt), so there is nothing that could clash
    if("doxygen found" IN_LIST report)
        expect_report("${dir}" "target qiw_docs")
    else()
        ok("Doxygen not found: the library adds no docs target")
    endif()
endif()

# --- 5. Top-level project: the four options on by default --------------------------------------------------------------
set(case "top level defaults")
set(dir "${WORK_DIR}/top-level")
configure("${dir}" "${SOURCE_DIR}")
if(NOT result EQUAL 0)
    fail("configure failed (${result}):\n${output}")
else()
    file(STRINGS "${dir}/CMakeCache.txt" cache REGEX "^QTINDUSTRIALWIDGETS_BUILD_")
    foreach(line
            "QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN:BOOL=ON" "QTINDUSTRIALWIDGETS_BUILD_EXAMPLES:BOOL=ON"
            "QTINDUSTRIALWIDGETS_BUILD_TESTS:BOOL=ON" "QTINDUSTRIALWIDGETS_BUILD_DOCS:BOOL=ON"
            "QTINDUSTRIALWIDGETS_BUILD_BENCHMARKS:BOOL=OFF")
        if(line IN_LIST cache)
            ok("${line}")
        else()
            fail("'${line}' not in the cache (${cache})")
        endif()
    endforeach()
endif()

if(failures GREATER 0)
    message(FATAL_ERROR "${failures} check(s) failed (build trees kept in ${WORK_DIR})")
endif()
file(REMOVE_RECURSE "${WORK_DIR}")
message(STATUS "all checks passed")
