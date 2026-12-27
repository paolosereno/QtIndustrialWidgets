# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

# Registers a test executable at the device pixel ratios the library supports. The DPR is set
# with QT_SCALE_FACTOR (also honoured by the offscreen QPA): <name> runs at 1, <name>_dpr125 at
# 1.25, <name>_dpr150 at 1.5 and <name>_hidpi at 2.
#
# QT_FORCE_STDERR_LOGGING=1: on Windows, without a console (as under ctest in CI), QtTest sends its
# log to OutputDebugString instead of stdout, so ctest showed no output at all (#36).
#
# TestApplicationFont.cpp sets the application font of the test to DejaVu Sans 9 pt instead of the family that the
# platform resolves (#274), in every test linked with QtGui (the tests of QtCore alone draw no text).
function(add_dpr_tests test_name)
    get_target_property(test_libraries ${test_name} LINK_LIBRARIES)
    if(test_libraries MATCHES "Qt6::Gui|Qt6::Widgets|QtIndustrialWidgets::QtIndustrialWidgets")
        target_sources(${test_name} PRIVATE ${PROJECT_SOURCE_DIR}/tests/TestApplicationFont.cpp)
        target_link_libraries(${test_name} PRIVATE Qt6::Gui)
    endif()
    set(log_env "QT_FORCE_STDERR_LOGGING=1")
    add_test(NAME ${test_name} COMMAND ${test_name})
    set_tests_properties(${test_name} PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1;${log_env}")
    add_test(NAME ${test_name}_dpr125 COMMAND ${test_name})
    set_tests_properties(${test_name}_dpr125 PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.25;${log_env}")
    add_test(NAME ${test_name}_dpr150 COMMAND ${test_name})
    set_tests_properties(${test_name}_dpr150 PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.5;${log_env}")
    add_test(NAME ${test_name}_hidpi COMMAND ${test_name})
    set_tests_properties(${test_name}_hidpi PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=2;${log_env}")
endfunction()

function(add_industrial_widget_test test_name)
    add_executable(${test_name} ${test_name}.cpp)
    target_link_libraries(${test_name}
        PRIVATE
            QtIndustrialWidgets::QtIndustrialWidgets
            Qt6::Core
            Qt6::Gui
            Qt6::Widgets
            Qt6::Test
    )
    target_include_directories(${test_name}
        PRIVATE
            ${PROJECT_SOURCE_DIR}/include
    )
    set_target_properties(${test_name} PROPERTIES
        AUTOMOC ON
    )
    add_dpr_tests(${test_name})
endfunction()

add_executable(tst_RadialGauge
    tst_RadialGauge.cpp
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_ValueClassification>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_RadialGauge
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_RadialGauge
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
# Test font loaded with QFontDatabase::addApplicationFont() (tests/fonts/README.md)
target_compile_definitions(tst_RadialGauge PRIVATE QIW_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
set_target_properties(tst_RadialGauge PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_RadialGauge)
add_executable(tst_LinearGauge
    tst_LinearGauge.cpp
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_LinearGauge
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_LinearGauge
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
# Test font loaded with QFontDatabase::addApplicationFont() (tests/fonts/README.md)
target_compile_definitions(tst_LinearGauge PRIVATE QIW_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
set_target_properties(tst_LinearGauge PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_LinearGauge)
# #159: readout contrast of the gauges, the compass, the knob and the bargraph
add_executable(tst_ReadoutContrast
    tst_ReadoutContrast.cpp
    ${PROJECT_SOURCE_DIR}/examples/gallery/GalleryTheme.cpp
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_ReadoutContrast
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_ReadoutContrast
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/examples/gallery
)
set_target_properties(tst_ReadoutContrast PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_ReadoutContrast)
add_executable(tst_RadialGaugeLayout
    tst_RadialGaugeLayout.cpp
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_RadialGaugeLayout
    PRIVATE
        Qt6::Core
        Qt6::Test
)
target_include_directories(tst_RadialGaugeLayout
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_RadialGaugeLayout PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_RadialGaugeLayout)
add_industrial_widget_test(tst_SevenSegmentDisplay)
add_industrial_widget_test(tst_LedIndicator)
target_include_directories(tst_LedIndicator PRIVATE ${PROJECT_SOURCE_DIR}/src)
# #246: the limits of IndustrialKnob and IndustrialSlider as properties, through the meta-object
add_industrial_widget_test(tst_ValueLimitProperties)
add_executable(tst_IndustrialKnob
    tst_IndustrialKnob.cpp
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_IndustrialKnob
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_IndustrialKnob
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_IndustrialKnob PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_IndustrialKnob)
add_executable(tst_StripChart
    tst_StripChart.cpp
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_StripChart
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_StripChart
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_StripChart PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_StripChart)
add_executable(tst_AnalysisChartView
    tst_AnalysisChartView.cpp
    $<TARGET_OBJECTS:qiw_AnalysisChartView>
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_AnalysisChartView
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
target_include_directories(tst_AnalysisChartView
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_AnalysisChartView PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_AnalysisChartView)
add_executable(tst_AnalysisChart
    tst_AnalysisChart.cpp
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_AnalysisChart
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_AnalysisChart
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_AnalysisChart PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_AnalysisChart)

add_executable(tst_IndustrialSwitch
    tst_IndustrialSwitch.cpp
    $<TARGET_OBJECTS:qiw_IndustrialSwitchLayout>
)
target_link_libraries(tst_IndustrialSwitch
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_IndustrialSwitch
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_IndustrialSwitch PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_IndustrialSwitch)
add_executable(tst_LevelMeter
    tst_LevelMeter.cpp
    $<TARGET_OBJECTS:qiw_LevelMeterLayout>
    $<TARGET_OBJECTS:qiw_NumberFormat>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_LevelMeter
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_LevelMeter
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_LevelMeter PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_LevelMeter)
add_executable(tst_LevelMeterLayout
    tst_LevelMeterLayout.cpp
    $<TARGET_OBJECTS:qiw_LevelMeterLayout>
    $<TARGET_OBJECTS:qiw_NumberFormat>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_LevelMeterLayout
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
target_include_directories(tst_LevelMeterLayout
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_LevelMeterLayout PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_LevelMeterLayout)
add_industrial_widget_test(tst_AnnunciatorPanel)
add_industrial_widget_test(tst_Compass)
target_include_directories(tst_Compass PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(tst_Compass PRIVATE QIW_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
add_executable(tst_CircularBargraph
    tst_CircularBargraph.cpp
    $<TARGET_OBJECTS:qiw_CircularBargraphSegments>
    $<TARGET_OBJECTS:qiw_ValueClassification>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_CircularBargraph
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_CircularBargraph
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_CircularBargraph PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_CircularBargraph)

add_executable(tst_M4Decimator
    tst_M4Decimator.cpp
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_M4Decimator
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_M4Decimator
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_M4Decimator PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_M4Decimator)

# Fixed-point text without negative zero (#46)
add_executable(tst_NumberFormat
    tst_NumberFormat.cpp
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_NumberFormat
    PRIVATE
        Qt6::Core
        Qt6::Test
)
target_include_directories(tst_NumberFormat
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_NumberFormat PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_NumberFormat)

# No fixed-point formatting outside internal/NumberFormat (#46)
add_executable(tst_FixedFormatUsage tst_FixedFormatUsage.cpp)
target_link_libraries(tst_FixedFormatUsage
    PRIVATE
        Qt6::Core
        Qt6::Test
)
target_compile_definitions(tst_FixedFormatUsage
    PRIVATE
        QIW_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src"
)
set_target_properties(tst_FixedFormatUsage PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_FixedFormatUsage)

# Every public widget has a showcase in the gallery's image export list (#26)
add_executable(tst_GalleryShowcases
    tst_GalleryShowcases.cpp
    ${PROJECT_SOURCE_DIR}/examples/gallery/Showcases.cpp
    ${PROJECT_SOURCE_DIR}/examples/gallery/GalleryTheme.cpp
)
target_link_libraries(tst_GalleryShowcases
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_GalleryShowcases
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/examples/gallery
)
target_compile_definitions(tst_GalleryShowcases
    PRIVATE
        QIW_PUBLIC_HEADER_DIR="${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets"
)
set_target_properties(tst_GalleryShowcases PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_GalleryShowcases)

# #190: the gallery theme colours, set in both themes, so that a theme switch gives the colours of the second theme
add_executable(tst_GalleryTheme
    tst_GalleryTheme.cpp
    ${PROJECT_SOURCE_DIR}/examples/gallery/GalleryTheme.cpp
)
target_link_libraries(tst_GalleryTheme
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_GalleryTheme
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/examples/gallery
)
set_target_properties(tst_GalleryTheme PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_GalleryTheme)

# #8: heap allocations per frame must not grow with the number of visible gaps. Both executables replace the global
# operator new with a counter (tests/AllocationCounter.h); each test first checks that the counter sees an allocation
# it knows of.
# - tst_M4DecimatorAllocations counts the allocations of M4Decimator, compiled into the executable: they are counted
#   on every platform.
# - tst_StripChartAllocations counts the allocations of a StripChart render, made inside the shared library and Qt.
#   A replacement operator new in the executable sees them only on Linux (ELF symbol binding); with a Windows DLL or a
#   macOS two-level-namespace dylib the library's calls do not reach it, so the test would measure nothing there. It is
#   built and run on Linux only.
add_executable(tst_M4DecimatorAllocations
    tst_M4DecimatorAllocations.cpp
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_M4DecimatorAllocations PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
target_include_directories(tst_M4DecimatorAllocations PRIVATE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src)
set_target_properties(tst_M4DecimatorAllocations PROPERTIES AUTOMOC ON)
add_test(NAME tst_M4DecimatorAllocations COMMAND tst_M4DecimatorAllocations)
set_tests_properties(tst_M4DecimatorAllocations PROPERTIES ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")

# #97: AnalysisPyramid (in the AnalysisChartView objects) is compiled into the executable: counted on every platform
add_executable(tst_AnalysisPyramidAllocations
    tst_AnalysisPyramidAllocations.cpp
    $<TARGET_OBJECTS:qiw_AnalysisChartView>
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_NumberFormat>
)
target_link_libraries(tst_AnalysisPyramidAllocations PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
target_include_directories(tst_AnalysisPyramidAllocations PRIVATE ${PROJECT_SOURCE_DIR}/src)
set_target_properties(tst_AnalysisPyramidAllocations PROPERTIES AUTOMOC ON)
add_test(NAME tst_AnalysisPyramidAllocations COMMAND tst_AnalysisPyramidAllocations)
set_tests_properties(tst_AnalysisPyramidAllocations PROPERTIES ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")

if(UNIX AND NOT APPLE)
    add_executable(tst_StripChartAllocations
        tst_StripChartAllocations.cpp
    )
    target_link_libraries(tst_StripChartAllocations
        PRIVATE
            QtIndustrialWidgets::QtIndustrialWidgets
            Qt6::Core
            Qt6::Gui
            Qt6::Widgets
            Qt6::Test
    )
    target_include_directories(tst_StripChartAllocations PRIVATE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src)
    set_target_properties(tst_StripChartAllocations PROPERTIES AUTOMOC ON)
    add_test(NAME tst_StripChartAllocations COMMAND tst_StripChartAllocations)

    # #97: the same for AnalysisChart (allocations inside the shared library: Linux only, see above)
    add_executable(tst_AnalysisChartAllocations
        tst_AnalysisChartAllocations.cpp
    )
    target_link_libraries(tst_AnalysisChartAllocations
        PRIVATE
            QtIndustrialWidgets::QtIndustrialWidgets
            Qt6::Core
            Qt6::Gui
            Qt6::Widgets
            Qt6::Test
    )
    target_include_directories(tst_AnalysisChartAllocations PRIVATE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src)
    set_target_properties(tst_AnalysisChartAllocations PROPERTIES AUTOMOC ON)
    add_test(NAME tst_AnalysisChartAllocations COMMAND tst_AnalysisChartAllocations)
endif()

# The Designer plugin of the build tree: every entry, in the order of the widget box (#154)
if(QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN)
    # #246: a .ui file loaded with QUiLoader (Qt UiTools comes with Qt Designer, in Qt's tools)
    find_package(Qt6 REQUIRED COMPONENTS UiTools)
    add_executable(tst_DesignerPlugin tst_DesignerPlugin.cpp)
    target_link_libraries(tst_DesignerPlugin
        PRIVATE
            QtIndustrialWidgets::QtIndustrialWidgets
            Qt6::Core
            Qt6::Gui
            Qt6::Widgets
            Qt6::Designer
            Qt6::UiTools
            Qt6::Test
    )
    target_compile_definitions(tst_DesignerPlugin PRIVATE QIW_DESIGNER_PLUGIN="$<TARGET_FILE:QtIndustrialWidgetsPlugin>")
    add_dependencies(tst_DesignerPlugin QtIndustrialWidgetsPlugin)
    set_target_properties(tst_DesignerPlugin PROPERTIES AUTOMOC ON)
    add_dpr_tests(tst_DesignerPlugin)
endif()

# CITATION.cff must carry the project() version, so that a release does not leave it behind (#130).
add_test(NAME citation_version
    COMMAND ${CMAKE_COMMAND} -DCITATION_FILE=${PROJECT_SOURCE_DIR}/CITATION.cff
            -DEXPECTED_VERSION=${PROJECT_VERSION}
            -P ${PROJECT_SOURCE_DIR}/cmake/CheckCitationVersion.cmake)

# Where cmake --install puts the Designer plugin (#135): QT_INSTALL_PLUGINS, Qt's plugin directory when the install
# prefix is Qt's prefix, or <libdir>/qt6/plugins/designer. A script test: no Qt install is needed
add_test(NAME designer_plugin_dir
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/designer_plugin_dir
            -P ${CMAKE_CURRENT_SOURCE_DIR}/DesignerPluginDirTest.cmake)

# The library as a subproject (#248): a parent project with its own docs target adds it with add_subdirectory(), gets
# the tests, examples, docs and plugin off, and builds a widget; the old option names still work, with a message.
# The generator, the compiler and Qt of this build are passed on to the configures of the test.
add_test(NAME subproject
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/subproject
            "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DGENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DCXX_COMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DQT6_DIR=${Qt6_DIR}"
            "-DBUILD_TYPE=$<CONFIG>"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/SubprojectTest.cmake)

# The installed Qt Designer plugin must load from any prefix without a library search path (#127).
# Windows has no run path (the DLL must be on PATH or next to designer.exe), and a plugin directory
# outside the prefix (QT_INSTALL_PLUGINS) would be written outside the temporary prefix.
get_property(designer_plugin_install_dir GLOBAL PROPERTY QTINDUSTRIALWIDGETS_DESIGNER_PLUGIN_INSTALL_DIR)
if(QTINDUSTRIALWIDGETS_BUILD_DESIGNER_PLUGIN AND NOT WIN32 AND NOT IS_ABSOLUTE "${designer_plugin_install_dir}")
    add_executable(designer_plugin_loader designer_plugin_loader.cpp)
    target_link_libraries(designer_plugin_loader PRIVATE Qt6::Widgets Qt6::Designer)
    add_test(NAME installed_designer_plugin
        COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${PROJECT_BINARY_DIR}
                -DPREFIX=${CMAKE_CURRENT_BINARY_DIR}/installed_designer_plugin
                -DPLUGIN=${designer_plugin_install_dir}/$<TARGET_FILE_NAME:QtIndustrialWidgetsPlugin>
                -DLOADER=$<TARGET_FILE:designer_plugin_loader>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckInstalledDesignerPlugin.cmake)
    set_tests_properties(installed_designer_plugin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# benchmarks/merge_runs.py merges the runs of one benchmark session; its tests use example runs
# in benchmarks/testdata and only the Python standard library (skipped when Python is not found).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME merge_runs
        COMMAND ${Python3_EXECUTABLE} -m unittest discover
                -s ${PROJECT_SOURCE_DIR}/benchmarks -p test_merge_runs.py -v)
    set_tests_properties(merge_runs PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    # tools/ci_skips.py (#274): the skips of a CI test run against tests/expected_skips.json; standard library only
    add_test(NAME ci_skips
        COMMAND ${Python3_EXECUTABLE} -m unittest discover
                -s ${PROJECT_SOURCE_DIR}/tools -p test_ci_skips.py -v)
    set_tests_properties(ci_skips PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
endif()

# tools/mutation_check.py (#197): its tests build a small CMake project with git, cmake and the C++ compiler, and run it
# in the 8 configurations of tools/run_configs.py, whose configurations without fonts need fontconfig (Linux only).
find_program(QIW_FC_LIST fc-list)
find_package(Git QUIET)
if(Python3_Interpreter_FOUND AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND QIW_FC_LIST AND Git_FOUND)
    add_test(NAME mutation_check
        COMMAND ${Python3_EXECUTABLE} -m unittest discover
                -s ${PROJECT_SOURCE_DIR}/tools -p test_mutation_check.py -v)
    set_tests_properties(mutation_check PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    # The expected skips of tools/run_configs.py (#226): listed skips pass, any other skip fails
    add_test(NAME run_configs_expected_skips
        COMMAND ${Python3_EXECUTABLE} -m unittest discover
                -s ${PROJECT_SOURCE_DIR}/tools -p test_run_configs.py -v)
    set_tests_properties(run_configs_expected_skips PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
endif()
add_executable(tst_TankDisplayLayout
    tst_TankDisplayLayout.cpp
    $<TARGET_OBJECTS:qiw_TankDisplayLayout>
)
target_link_libraries(tst_TankDisplayLayout
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
target_include_directories(tst_TankDisplayLayout
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_TankDisplayLayout PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_TankDisplayLayout)
add_executable(tst_TankDisplay
    tst_TankDisplay.cpp
    $<TARGET_OBJECTS:qiw_TankDisplayLayout>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_TankDisplay
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_TankDisplay
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
# Test font loaded with QFontDatabase::addApplicationFont() (tests/fonts/README.md)
target_compile_definitions(tst_TankDisplay PRIVATE QIW_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
set_target_properties(tst_TankDisplay PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_TankDisplay)
add_executable(tst_IndustrialSliderLayout
    tst_IndustrialSliderLayout.cpp
    $<TARGET_OBJECTS:qiw_IndustrialSliderLayout>
)
target_link_libraries(tst_IndustrialSliderLayout
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
target_include_directories(tst_IndustrialSliderLayout
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_IndustrialSliderLayout PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_IndustrialSliderLayout)
add_executable(tst_IndustrialSlider
    tst_IndustrialSlider.cpp
    $<TARGET_OBJECTS:qiw_IndustrialSliderLayout>
    $<TARGET_OBJECTS:qiw_TankDisplayLayout>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_IndustrialSlider
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_IndustrialSlider
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_IndustrialSlider PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_IndustrialSlider)
add_executable(tst_IndustrialSliderInput
    tst_IndustrialSliderInput.cpp
    $<TARGET_OBJECTS:qiw_IndustrialSliderLayout>
    $<TARGET_OBJECTS:qiw_ValueStateDrawing>
    $<TARGET_OBJECTS:qiw_ValueClassification>
    $<TARGET_OBJECTS:qiw_NumberFormat>
    $<TARGET_OBJECTS:qiw_TankDisplayLayout>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_IndustrialSliderInput
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_IndustrialSliderInput
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_IndustrialSliderInput PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_IndustrialSliderInput)
add_executable(tst_ValveIndicatorLayout
    tst_ValveIndicatorLayout.cpp
    $<TARGET_OBJECTS:qiw_ValveIndicatorLayout>
)
target_link_libraries(tst_ValveIndicatorLayout
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
target_include_directories(tst_ValveIndicatorLayout
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_ValveIndicatorLayout PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_ValveIndicatorLayout)
add_executable(tst_ValveIndicator
    tst_ValveIndicator.cpp
    $<TARGET_OBJECTS:qiw_ValveIndicatorLayout>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
)
target_link_libraries(tst_ValveIndicator
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_ValveIndicator
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
# Test font loaded with QFontDatabase::addApplicationFont() (tests/fonts/README.md)
target_compile_definitions(tst_ValveIndicator PRIVATE QIW_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
set_target_properties(tst_ValveIndicator PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_ValveIndicator)
add_executable(tst_TextMetricsTable
    tst_TextMetricsTable.cpp
    $<TARGET_OBJECTS:qiw_TextMetricsTable>
)
target_link_libraries(tst_TextMetricsTable
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_TextMetricsTable
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_TextMetricsTable PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_TextMetricsTable)
add_executable(tst_ThumbwheelSwitchLayout
    tst_ThumbwheelSwitchLayout.cpp
    $<TARGET_OBJECTS:qiw_ThumbwheelSwitchLayout>
)
target_link_libraries(tst_ThumbwheelSwitchLayout
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
target_include_directories(tst_ThumbwheelSwitchLayout
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_ThumbwheelSwitchLayout PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_ThumbwheelSwitchLayout)
add_executable(tst_ThumbwheelSwitch
    tst_ThumbwheelSwitch.cpp
    $<TARGET_OBJECTS:qiw_ThumbwheelSwitchLayout>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
)
target_link_libraries(tst_ThumbwheelSwitch
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_ThumbwheelSwitch
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_ThumbwheelSwitch PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_ThumbwheelSwitch)

# #154, part 2: ThumbwheelSwitch operator input (mouse, keys, wheel, OnConfirm / Immediate, read-only, focus)
add_executable(tst_ThumbwheelSwitchInput
    tst_ThumbwheelSwitchInput.cpp
    $<TARGET_OBJECTS:qiw_ThumbwheelSwitchLayout>
)
target_link_libraries(tst_ThumbwheelSwitchInput
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Test
)
target_include_directories(tst_ThumbwheelSwitchInput
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/src
)
set_target_properties(tst_ThumbwheelSwitchInput PROPERTIES
    AUTOMOC ON
)
add_dpr_tests(tst_ThumbwheelSwitchInput)
