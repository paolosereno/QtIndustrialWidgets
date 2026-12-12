# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

# CSV telemetry viewer: AnalysisChart with the two measurement cursors
add_executable(CsvChartViewer
    main.cpp
    MainWindow.h
    MainWindow.cpp
    csvchartviewer.qrc
)

target_link_libraries(CsvChartViewer
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Widgets
)

set_target_properties(CsvChartViewer PROPERTIES
    AUTOMOC ON
    AUTORCC ON
    OUTPUT_NAME "CsvChartViewer"
)
