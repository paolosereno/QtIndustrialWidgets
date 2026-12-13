// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIndustrialWidgets/IndustrialKnob.h>
#include <QtIndustrialWidgets/IndustrialSwitch.h>
#include <QtIndustrialWidgets/LedIndicator.h>
#include <QtIndustrialWidgets/SevenSegmentDisplay.h>
#include <QtIndustrialWidgets/StripChart.h>

#include <QMainWindow>
#include <QTimer>

#include <chrono>

class QPushButton;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    enum class WaveformType {
        Sine = 0,
        Triangle = 1,
        Square = 2
    };

    explicit MainWindow(QWidget *parent = nullptr);

    void setWaveformType(WaveformType type);
    void setFrequencyHz(double hz);
    void setGenerationActive(bool active);
    void generateBurst(int ticks);

private Q_SLOTS:
    void onWaveformSwitchChanged(int position);
    void onFrequencyChanged(double hz);
    void onGenerationToggled(bool active);
    void onSampleTick();

private:
    void setupUi();
    void applyDarkTheme();
    [[nodiscard]] double computeSample(double phaseRad) const;

    QtIndustrialWidgets::StripChart *m_chart{nullptr};
    QtIndustrialWidgets::IndustrialSwitch *m_waveSwitch{nullptr};
    QtIndustrialWidgets::IndustrialKnob *m_freqKnob{nullptr};
    QtIndustrialWidgets::SevenSegmentDisplay *m_freqDisplay{nullptr};
    QtIndustrialWidgets::SevenSegmentDisplay *m_ampDisplay{nullptr};
    QtIndustrialWidgets::LedIndicator *m_statusLed{nullptr};
    QPushButton *m_toggleButton{nullptr};

    QTimer m_timer;
    int m_channelId{-1};
    WaveformType m_waveform{WaveformType::Sine};
    double m_frequencyHz{2.0};
    double m_phaseRad{0.0};
    bool m_active{false};
    std::chrono::nanoseconds m_simTime{0};
};
