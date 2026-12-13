# SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
#
# SPDX-License-Identifier: MIT

# Waveform generator: IndustrialSwitch, IndustrialKnob, SevenSegmentDisplay, LedIndicator and a StripChart
add_executable(WaveformGenerator
    main.cpp
    MainWindow.h
    MainWindow.cpp
)

target_link_libraries(WaveformGenerator
    PRIVATE
        QtIndustrialWidgets::QtIndustrialWidgets
        Qt6::Widgets
)

set_target_properties(WaveformGenerator PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME "WaveformGenerator"
)
