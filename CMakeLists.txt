# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.16)

project(QtIndustrialWidgets
    VERSION 2.8.1
    DESCRIPTION "A C++17 Qt Widgets library of industrial instrumentation widgets for test benches, SCADA and telemetry applications"
    HOMEPAGE_URL "https://github.com/paolosereno/QtIndustrialWidgets"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Central binary and library output directories (ensures DLL discovery on Windows)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# Enable compiler warnings for highest code quality
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
elseif(MSVC)
    add_compile_options(/W4 /permissive-)
endif()

# Qt Setup: Qt 6.2 or newer (6.2.4 is the oldest version built in CI, #79). Qt 5 is not supported (see #53).
find_package(Qt6 6.2 REQUIRED COMPONENTS Core Gui Widgets)

message(STATUS "QtIndustrialWidgets: Using Qt ${Qt6_VERSION}")

# Options (#248). Prefixed, so that a project that adds this one with add_subdirectory() or FetchContent keeps its own
# BUILD_TESTS & co. The tests, the examples, the docs and the Designer plugin are on by default only when this is the
# top-level project (PROJECT_IS_TOP_LEVEL needs CMake 3.21). The old unprefixed names are still read, with a
# deprecation message, until 3.0: a QTINDUSTRIALWIDGETS_BUILD_* that is set wins over its old name.
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(QTINDUSTRIALWIDGETS_TOP_LEVEL ON)
else()
    set(QTINDUSTRIALWIDGETS_TOP_LEVEL OFF)
endif()
foreach(qiw_option DESIGNER_PLUGIN EXAMPLES TESTS DOCS BENCHMARKS)
    if(NOT DEFINED QTINDUSTRIALWIDGETS_BUILD_${qiw_option} AND DEFINED BUILD_${qiw_option})
        message(DEPRECATION "QtIndustrialWidgets: BUILD_${qiw_option} is deprecated and will be ignored from 3.0: "
                            "use QTINDUSTRIALWIDGETS_BUILD_${qiw_option}")
        # A normal variable: option() below then leaves it as it is (CMP0077)
        set(QTINDUSTRIALWIDGETS_BUILD_${qiw_option} "${BUILD_${qiw_option}}")
    endif()
endforeach()
option(QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN "Build the Qt Designer plugin" ${QTINDUSTRIALWIDGETS_TOP_LEVEL})
option(QTINDUSTRIALWIDGETS_BUILD_EXAMPLES
       "Build the example applications (gallery, CSV chart viewer, waveform generator)" ${QTINDUSTRIALWIDGETS_TOP_LEVEL})
option(QTINDUSTRIALWIDGETS_BUILD_TESTS "Build the unit test suite" ${QTINDUSTRIALWIDGETS_TOP_LEVEL})
option(QTINDUSTRIALWIDGETS_BUILD_DOCS "Build API documentation using Doxygen" ${QTINDUSTRIALWIDGETS_TOP_LEVEL})
option(QTINDUSTRIALWIDGETS_BUILD_BENCHMARKS "Build benchmark targets" OFF)

# Check for Qt Designer module if plugin requested
if(QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN)
    find_package(Qt6Designer QUIET)
    if(NOT Qt6Designer_FOUND)
        # Try alternate component name
        find_package(Qt6 OPTIONAL_COMPONENTS Designer)
    endif()

    if(TARGET Qt6::Designer)
        message(STATUS "QtIndustrialWidgets: Qt Designer found, building designer plugin")
    else()
        message(STATUS "QtIndustrialWidgets: Qt Designer NOT found, disabling designer plugin")
        set(QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN OFF)
    endif()
endif()

# Include directories helper for CMake packages
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Main library target (Separated from Designer)
add_subdirectory(src)

# Qt Designer plugin target
if(QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN)
    add_subdirectory(plugin)
endif()

# Example applications: the showcase gallery, the CSV chart viewer and the waveform generator
if(QTINDUSTRIALWIDGETS_BUILD_EXAMPLES)
    add_subdirectory(examples/gallery)
    add_subdirectory(examples/CsvChartViewer)
    add_subdirectory(examples/WaveformGenerator)
endif()

# Unit tests suite
if(QTINDUSTRIALWIDGETS_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_subdirectory(tests)
endif()

# Benchmarks suite (independent of ctest)
if(QTINDUSTRIALWIDGETS_BUILD_BENCHMARKS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(benchmarks)
endif()

# Doxygen documentation target
if(QTINDUSTRIALWIDGETS_BUILD_DOCS)
    find_package(Doxygen OPTIONAL_COMPONENTS dot)
    if(DOXYGEN_FOUND)
        message(STATUS "QtIndustrialWidgets: Doxygen found, enabling 'qiw_docs' target")
        add_subdirectory(docs)
    else()
        message(STATUS "QtIndustrialWidgets: Doxygen not found, 'qiw_docs' target disabled (install doxygen and graphviz to build docs)")
    endif()
endif()

# CMake package configuration for consumers (find_package(QtIndustrialWidgets))
set(CONFIG_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/QtIndustrialWidgets")

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QtIndustrialWidgetsConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QtIndustrialWidgetsConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QtIndustrialWidgetsConfig.cmake"
    INSTALL_DESTINATION "${CONFIG_INSTALL_DIR}"
)

install(EXPORT QtIndustrialWidgetsTargets
    FILE QtIndustrialWidgetsTargets.cmake
    NAMESPACE QtIndustrialWidgets::
    DESTINATION "${CONFIG_INSTALL_DIR}"
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QtIndustrialWidgetsConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QtIndustrialWidgetsConfigVersion.cmake"
    DESTINATION "${CONFIG_INSTALL_DIR}"
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/MIT.txt"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/QtIndustrialWidgets"
    RENAME "LICENSE"
)

# ========================================================================
# CPack Packaging Configuration
# ========================================================================
set(CPACK_PACKAGE_NAME "QtIndustrialWidgets")
set(CPACK_PACKAGE_VENDOR "Paolo Sereno")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A C++17 Qt Widgets library of industrial instrumentation widgets for test benches, SCADA and telemetry applications")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/paolosereno/QtIndustrialWidgets")
set(CPACK_PACKAGE_CONTACT "Paolo Sereno <pablitos1024@gmail.com>")
set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH})
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/MIT.txt")

# Package file naming: e.g. QtIndustrialWidgets-1.0.0-Linux-x86_64
set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

# Debian (.deb) specific generator settings
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Paolo Sereno <pablitos1024@gmail.com>")
set(CPACK_DEBIAN_PACKAGE_SECTION "libs")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/paolosereno/QtIndustrialWidgets")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

# RPM specific generator settings
set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_GROUP "Development/Libraries")
set(CPACK_RPM_PACKAGE_URL "https://github.com/paolosereno/QtIndustrialWidgets")
set(CPACK_RPM_PACKAGE_AUTOREQPROV ON)

# Default binary generators per platform
if(WIN32)
    set(CPACK_GENERATOR "ZIP;NSIS")
elseif(APPLE)
    set(CPACK_GENERATOR "TGZ;DragNDrop")
else()
    set(CPACK_GENERATOR "TGZ;DEB")
endif()

include(CPack)

