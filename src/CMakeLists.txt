# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

# The internal OBJECT libraries carry the qiw_ prefix, so that their names do not clash with the targets of a project
# that adds this one with add_subdirectory() or FetchContent (#248). Their objects go into the shared library, so they
# are position independent explicitly: LinearGaugeScale and RadialGaugeLayout link no Qt, which would give -fPIC.

add_library(qiw_NumberFormat OBJECT
    internal/NumberFormat.cpp
    internal/NumberFormat.h
)

target_include_directories(qiw_NumberFormat
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_NumberFormat
    PUBLIC
        Qt6::Core
)

set_target_properties(qiw_NumberFormat PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_M4Decimator OBJECT
    internal/M4Decimator.cpp
    internal/M4Decimator.h
    internal/StripChartGeometry.cpp
    internal/StripChartGeometry.h
)

target_include_directories(qiw_M4Decimator
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(qiw_M4Decimator
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_M4Decimator PROPERTIES
    AUTOMOC ON
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_ValueClassification OBJECT
    internal/ValueClassification.cpp
    internal/ValueClassification.h
)

target_include_directories(qiw_ValueClassification
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(qiw_ValueClassification
    PUBLIC
        Qt6::Core
)

set_target_properties(qiw_ValueClassification PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_ValueStateDrawing OBJECT
    internal/ValueStateDrawing.cpp
    internal/ValueStateDrawing.h
)

target_include_directories(qiw_ValueStateDrawing
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(qiw_ValueStateDrawing
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_ValueStateDrawing PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_CircularBargraphSegments OBJECT
    internal/CircularBargraphSegments.cpp
    internal/CircularBargraphSegments.h
)

target_include_directories(qiw_CircularBargraphSegments
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(qiw_CircularBargraphSegments
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_CircularBargraphSegments PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_LinearGaugeScale OBJECT
    internal/LinearGaugeScale.cpp
    internal/LinearGaugeScale.h
)

target_include_directories(qiw_LinearGaugeScale
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

set_target_properties(qiw_LinearGaugeScale PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_IndustrialSwitchLayout OBJECT
    internal/IndustrialSwitchLayout.cpp
    internal/IndustrialSwitchLayout.h
)

target_include_directories(qiw_IndustrialSwitchLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_IndustrialSwitchLayout
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_IndustrialSwitchLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_RadialGaugeLayout OBJECT
    internal/RadialGaugeLayout.cpp
    internal/RadialGaugeLayout.h
)

target_include_directories(qiw_RadialGaugeLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

set_target_properties(qiw_RadialGaugeLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_FontScale OBJECT
    internal/FontScale.cpp
    internal/FontScale.h
)

target_include_directories(qiw_FontScale
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_FontScale
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_FontScale PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_TextMetricsTable OBJECT
    internal/TextMetricsTable.cpp
    internal/TextMetricsTable.h
)

target_include_directories(qiw_TextMetricsTable
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_TextMetricsTable
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_TextMetricsTable PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_LevelMeterLayout OBJECT
    internal/LevelMeterLayout.cpp
    internal/LevelMeterLayout.h
)

target_include_directories(qiw_LevelMeterLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_LevelMeterLayout
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_LevelMeterLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_TankDisplayLayout OBJECT
    internal/TankDisplayLayout.cpp
    internal/TankDisplayLayout.h
)

target_include_directories(qiw_TankDisplayLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_TankDisplayLayout
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_TankDisplayLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_IndustrialSliderLayout OBJECT
    internal/IndustrialSliderLayout.cpp
    internal/IndustrialSliderLayout.h
)

target_include_directories(qiw_IndustrialSliderLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_IndustrialSliderLayout
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_IndustrialSliderLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_ThumbwheelSwitchLayout OBJECT
    internal/ThumbwheelSwitchLayout.cpp
    internal/ThumbwheelSwitchLayout.h
)

target_include_directories(qiw_ThumbwheelSwitchLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_ThumbwheelSwitchLayout
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_ThumbwheelSwitchLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_ValveIndicatorLayout OBJECT
    internal/ValveIndicatorLayout.cpp
    internal/ValveIndicatorLayout.h
)

target_include_directories(qiw_ValveIndicatorLayout
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(qiw_ValveIndicatorLayout
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_ValveIndicatorLayout PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_library(qiw_AnalysisChartView OBJECT
    internal/AnalysisChartView.cpp
    internal/AnalysisChartView.h
    internal/AnalysisPyramid.cpp
    internal/AnalysisPyramid.h
)

target_include_directories(qiw_AnalysisChartView
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/internal
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(qiw_AnalysisChartView
    PUBLIC
        Qt6::Core
        Qt6::Gui
)

set_target_properties(qiw_AnalysisChartView PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

# Shared or static as BUILD_SHARED_LIBS says, shared when it is not set (#107). Decided here rather than with a global
# option(), which would also make shared the untyped libraries of a project that adds this one with FetchContent.
if(NOT DEFINED BUILD_SHARED_LIBS OR BUILD_SHARED_LIBS)
    set(QTINDUSTRIALWIDGETS_LIBRARY_TYPE SHARED)
else()
    set(QTINDUSTRIALWIDGETS_LIBRARY_TYPE STATIC)
endif()
add_library(QtIndustrialWidgets ${QTINDUSTRIALWIDGETS_LIBRARY_TYPE}
    RadialGauge.cpp
    LinearGauge.cpp
    SevenSegmentDisplay.cpp
    LedIndicator.cpp
    IndustrialKnob.cpp
    internal/IndustrialKnobAccessible.cpp
    internal/IndustrialKnobAccessible.h
    internal/IndustrialSliderAccessible.cpp
    internal/IndustrialSliderAccessible.h
    internal/ThumbwheelSwitchAccessible.cpp
    internal/ThumbwheelSwitchAccessible.h
    StripChart.cpp
    AnalysisChart.cpp
    IndustrialSwitch.cpp
    internal/IndustrialSwitchAccessible.cpp
    internal/IndustrialSwitchAccessible.h
    LevelMeter.cpp
    AnnunciatorPanel.cpp
    Compass.cpp
    CircularBargraph.cpp
    TankDisplay.cpp
    ValveIndicator.cpp
    IndustrialSlider.cpp
    ThumbwheelSwitch.cpp
    $<TARGET_OBJECTS:qiw_NumberFormat>
    $<TARGET_OBJECTS:qiw_ValueClassification>
    $<TARGET_OBJECTS:qiw_ValueStateDrawing>
    $<TARGET_OBJECTS:qiw_M4Decimator>
    $<TARGET_OBJECTS:qiw_CircularBargraphSegments>
    $<TARGET_OBJECTS:qiw_LinearGaugeScale>
    $<TARGET_OBJECTS:qiw_RadialGaugeLayout>
    $<TARGET_OBJECTS:qiw_IndustrialSwitchLayout>
    $<TARGET_OBJECTS:qiw_LevelMeterLayout>
    $<TARGET_OBJECTS:qiw_TankDisplayLayout>
    $<TARGET_OBJECTS:qiw_ValveIndicatorLayout>
    $<TARGET_OBJECTS:qiw_IndustrialSliderLayout>
    $<TARGET_OBJECTS:qiw_ThumbwheelSwitchLayout>
    $<TARGET_OBJECTS:qiw_FontScale>
    $<TARGET_OBJECTS:qiw_TextMetricsTable>
    $<TARGET_OBJECTS:qiw_AnalysisChartView>
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/qtindustrialwidgets_global.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/ValueState.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/RadialGauge.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/LinearGauge.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/SevenSegmentDisplay.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/LedIndicator.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/IndustrialKnob.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/StripChart.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/AnalysisChart.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/IndustrialSwitch.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/LevelMeter.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/AnnunciatorPanel.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/Compass.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/CircularBargraph.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/TankDisplay.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/ValveIndicator.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/IndustrialSlider.h
    ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets/ThumbwheelSwitch.h
)

add_library(QtIndustrialWidgets::QtIndustrialWidgets ALIAS QtIndustrialWidgets)

# QTINDUSTRIALWIDGETS_EXPORT (qtindustrialwidgets_global.h): exported symbols when building the shared library,
# nothing for a static one; the static definition is public, so the exported target passes it to consumers
if(QTINDUSTRIALWIDGETS_LIBRARY_TYPE STREQUAL "SHARED")
    target_compile_definitions(QtIndustrialWidgets PRIVATE QTINDUSTRIALWIDGETS_LIBRARY)
else()
    target_compile_definitions(QtIndustrialWidgets PUBLIC QTINDUSTRIALWIDGETS_STATIC)
endif()

target_include_directories(QtIndustrialWidgets
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(QtIndustrialWidgets
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
)

set_target_properties(QtIndustrialWidgets PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME QtIndustrialWidgets
    AUTOMOC ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

include(GNUInstallDirs)

install(TARGETS QtIndustrialWidgets
    EXPORT QtIndustrialWidgetsTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/QtIndustrialWidgets
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
