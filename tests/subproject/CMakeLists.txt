# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

# A project that adds QtIndustrialWidgets with add_subdirectory() and builds a widget with it (#248), configured by
# tests/SubprojectTest.cmake in a scratch directory. It writes what the library left in it to qiw_report.txt.
cmake_minimum_required(VERSION 3.16)
project(QiwSubprojectParent LANGUAGES CXX)

if(NOT DEFINED QIW_SOURCE_DIR)
    message(FATAL_ERROR "QIW_SOURCE_DIR is required")
endif()

# A target with a common name, as many projects have: the library must not create a target of the same name
add_custom_target(docs COMMAND ${CMAKE_COMMAND} -E echo "docs of the parent project")

add_subdirectory("${QIW_SOURCE_DIR}" qiw)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE QtIndustrialWidgets::QtIndustrialWidgets Qt6::Widgets)

# The options as the library sees them (a normal variable set in its directory included), its OBJECT libraries with
# their POSITION_INDEPENDENT_CODE, whether it found Doxygen, and which of the targets of the tests, the examples and the docs exist
set(report "")
foreach(option DESIGNER_PLUGIN EXAMPLES TESTS DOCS BENCHMARKS)
    get_directory_property(value DIRECTORY "${QIW_SOURCE_DIR}" DEFINITION QTINDUSTRIALWIDGETS_BUILD_${option})
    string(APPEND report "option QTINDUSTRIALWIDGETS_BUILD_${option}=${value}\n")
endforeach()
get_directory_property(library_targets DIRECTORY "${QIW_SOURCE_DIR}/src" BUILDSYSTEM_TARGETS)
foreach(target IN LISTS library_targets)
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "OBJECT_LIBRARY")
        get_target_property(pic ${target} POSITION_INDEPENDENT_CODE)
        string(APPEND report "object ${target} PIC=${pic}\n")
    endif()
endforeach()
get_directory_property(doxygen DIRECTORY "${QIW_SOURCE_DIR}" DEFINITION DOXYGEN_FOUND)
if(doxygen)
    string(APPEND report "doxygen found\n")
endif()
foreach(target QtIndustrialWidgets::QtIndustrialWidgets QtIndustrialWidgetsGallery tst_StripChart qiw_docs)
    if(TARGET ${target})
        string(APPEND report "target ${target}\n")
    endif()
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/qiw_report.txt" "${report}")
