// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include "MainWindow.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>

using namespace QtIndustrialWidgets;

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
constexpr int kTickIntervalMs = 20;
constexpr int kSamplesPerTick = 10; // 500 Hz sample rate
constexpr std::chrono::nanoseconds kSampleDt{2'000'000}; // 2 ms
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("WaveformGenerator — QtIndustrialWidgets"));
    resize(1240, 760);
    applyDarkTheme();
    setupUi();

    m_timer.setInterval(kTickIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &MainWindow::onSampleTick);
}

void MainWindow::applyDarkTheme()
{
    setStyleSheet(QStringLiteral(
        "QMainWindow, QWidget { background-color: #0f172a; color: #e2e8f0; font-family: 'Segoe UI'; }"
        "QFrame#panel { background-color: #1e293b; border: 1px solid #334155; border-radius: 12px; }"
        "QLabel#sectionTitle { color: #94a3b8; font-size: 12px; font-weight: 700; letter-spacing: 1px; }"
        "QPushButton#genBtn { background-color: #334155; color: #f8fafc; border: 1px solid #475569; "
        "  border-radius: 8px; padding: 12px 18px; font-size: 14px; font-weight: 700; }"
        "QPushButton#genBtn:hover { background-color: #475569; }"
        "QPushButton#genBtn:checked { background-color: #059669; border-color: #34d399; color: #ffffff; }"
    ));
}

void MainWindow::setupUi()
{
    auto *central = new QWidget(this);
    auto *root = new QHBoxLayout(central);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(16);

    // Left control panel
    auto *controlPanel = new QFrame(central);
    controlPanel->setObjectName(QStringLiteral("panel"));
    controlPanel->setFixedWidth(320);
    auto *ctrlLayout = new QVBoxLayout(controlPanel);
    ctrlLayout->setContentsMargins(18, 18, 18, 18);
    ctrlLayout->setSpacing(14);

    auto *waveTitle = new QLabel(QStringLiteral("WAVEFORM TYPE"), controlPanel);
    waveTitle->setObjectName(QStringLiteral("sectionTitle"));
    ctrlLayout->addWidget(waveTitle);

    m_waveSwitch = new IndustrialSwitch(controlPanel);
    m_waveSwitch->setPositionCount(3);
    m_waveSwitch->setSwitchType(IndustrialSwitch::SwitchType::ToggleLever);
    m_waveSwitch->setOrientation(Qt::Horizontal);
    m_waveSwitch->setLabel(QStringLiteral("MODE"));
    m_waveSwitch->setLabelOff(QStringLiteral("SINE"));
    m_waveSwitch->setLabelCenter(QStringLiteral("TRI"));
    m_waveSwitch->setLabelOn(QStringLiteral("SQR"));
    m_waveSwitch->setPlateColor(QColor(0x1e, 0x29, 0x3b));
    m_waveSwitch->setLeverColor(QColor(0xcb, 0xd5, 0xe1));
    m_waveSwitch->setTextColor(QColor(0xe2, 0xe8, 0xf0));
    m_waveSwitch->setFixedHeight(105);
    ctrlLayout->addWidget(m_waveSwitch);

    auto *freqTitle = new QLabel(QStringLiteral("FREQUENCY (HZ)"), controlPanel);
    freqTitle->setObjectName(QStringLiteral("sectionTitle"));
    ctrlLayout->addWidget(freqTitle);

    m_freqKnob = new IndustrialKnob(controlPanel);
    m_freqKnob->setRange(0.5, 10.0);
    m_freqKnob->setStep(0.5);
    m_freqKnob->setPrecision(1);
    m_freqKnob->setUnit(QStringLiteral("Hz"));
    m_freqKnob->setValue(m_frequencyHz);
    m_freqKnob->setWheelEnabled(true);
    m_freqKnob->setAccessibleName(QStringLiteral("Frequency"));
    m_freqKnob->setFixedHeight(165);
    ctrlLayout->addWidget(m_freqKnob);

    m_freqDisplay = new SevenSegmentDisplay(controlPanel);
    m_freqDisplay->setDigitCount(4);
    m_freqDisplay->setDecimalPlaces(1);
    m_freqDisplay->setActiveSegmentColor(QColor(0x38, 0xbd, 0xf8));
    m_freqDisplay->setInactiveSegmentColor(QColor(0x1e, 0x29, 0x3b));
    m_freqDisplay->setBackgroundColor(QColor(0x0b, 0x11, 0x20));
    m_freqDisplay->setBezelColor(QColor(0x33, 0x41, 0x55));
    m_freqDisplay->setValue(m_frequencyHz);
    m_freqDisplay->setFixedHeight(58);
    ctrlLayout->addWidget(m_freqDisplay);

    auto *ampTitle = new QLabel(QStringLiteral("INSTANTANEOUS AMPLITUDE"), controlPanel);
    ampTitle->setObjectName(QStringLiteral("sectionTitle"));
    ctrlLayout->addWidget(ampTitle);

    m_ampDisplay = new SevenSegmentDisplay(controlPanel);
    m_ampDisplay->setDigitCount(5);
    m_ampDisplay->setDecimalPlaces(2);
    m_ampDisplay->setActiveSegmentColor(QColor(0x4a, 0xde, 0x80));
    m_ampDisplay->setInactiveSegmentColor(QColor(0x1e, 0x29, 0x3b));
    m_ampDisplay->setBackgroundColor(QColor(0x0b, 0x11, 0x20));
    m_ampDisplay->setBezelColor(QColor(0x33, 0x41, 0x55));
    m_ampDisplay->setValue(0.0);
    m_ampDisplay->setFixedHeight(58);
    ctrlLayout->addWidget(m_ampDisplay);

    ctrlLayout->addStretch();

    auto *statusRow = new QHBoxLayout();
    m_statusLed = new LedIndicator(QColor(0x4a, 0xde, 0x80), controlPanel);
    m_statusLed->setLabelText(QStringLiteral("OUTPUT OFF"));
    m_statusLed->setTextColor(QColor(0xe2, 0xe8, 0xf0));
    m_statusLed->setOffColor(QColor(0x33, 0x41, 0x55));
    m_statusLed->setBezelColor(QColor(0x47, 0x55, 0x69));
    m_statusLed->setGlowEffect(true);
    m_statusLed->setFixedHeight(40);
    m_statusLed->setOn(false);
    statusRow->addWidget(m_statusLed);
    ctrlLayout->addLayout(statusRow);

    m_toggleButton = new QPushButton(QStringLiteral("ACTIVATE GENERATOR"), controlPanel);
    m_toggleButton->setObjectName(QStringLiteral("genBtn"));
    m_toggleButton->setCheckable(true);
    ctrlLayout->addWidget(m_toggleButton);

    root->addWidget(controlPanel);

    // Right chart panel
    auto *chartPanel = new QFrame(central);
    chartPanel->setObjectName(QStringLiteral("panel"));
    auto *chartLayout = new QVBoxLayout(chartPanel);
    chartLayout->setContentsMargins(14, 14, 14, 14);

    m_chart = new StripChart(chartPanel);
    m_chart->setCapacity(4000);
    m_chart->setXAxisMode(StripChart::XAxisMode::Time);
    m_chart->setTimeSpanSeconds(4.0);
    m_chart->setAutoScaleY(false);
    m_chart->setYRange(-1.15, 1.15);
    m_chart->setGridVisible(true);
    m_chart->setLegendVisible(true);
    m_chart->setBackgroundColor(QColor(0x0b, 0x11, 0x20));
    m_chart->setGridColor(QColor(0x1e, 0x29, 0x3b));
    m_chart->setBezelColor(QColor(0x33, 0x41, 0x55));

    m_channelId = m_chart->addChannel(QStringLiteral("Waveform (-1..+1)"), QColor(0x38, 0xbd, 0xf8), 2.2);
    chartLayout->addWidget(m_chart);

    root->addWidget(chartPanel, 1);
    setCentralWidget(central);

    connect(m_waveSwitch, &IndustrialSwitch::positionChanged, this, &MainWindow::onWaveformSwitchChanged);
    connect(m_freqKnob, &IndustrialKnob::valueChanged, this, &MainWindow::onFrequencyChanged);
    connect(m_toggleButton, &QPushButton::toggled, this, &MainWindow::onGenerationToggled);
}

void MainWindow::setWaveformType(WaveformType type)
{
    m_waveSwitch->setPosition(static_cast<int>(type));
}

void MainWindow::setFrequencyHz(double hz)
{
    m_freqKnob->setValue(hz);
}

void MainWindow::setGenerationActive(bool active)
{
    m_toggleButton->setChecked(active);
}

void MainWindow::onWaveformSwitchChanged(int position)
{
    m_waveform = static_cast<WaveformType>(qBound(0, position, 2));
    m_chart->clear();
    m_phaseRad = 0.0;
    m_simTime = std::chrono::nanoseconds(0);
    m_ampDisplay->setValue(0.0);
}

void MainWindow::onFrequencyChanged(double hz)
{
    m_frequencyHz = hz;
    m_freqDisplay->setValue(hz);
}

void MainWindow::onGenerationToggled(bool active)
{
    m_active = active;
    m_statusLed->setOn(active);
    m_statusLed->setLabelText(active ? QStringLiteral("OUTPUT ACTIVE") : QStringLiteral("OUTPUT OFF"));
    m_toggleButton->setText(active ? QStringLiteral("STOP GENERATOR") : QStringLiteral("ACTIVATE GENERATOR"));

    if (active) {
        m_timer.start();
    } else {
        m_timer.stop();
    }
}

double MainWindow::computeSample(double phaseRad) const
{
    switch (m_waveform) {
    case WaveformType::Sine:
        return std::sin(phaseRad);
    case WaveformType::Triangle:
        return (2.0 / 3.14159265358979323846) * std::asin(std::sin(phaseRad));
    case WaveformType::Square:
        return std::sin(phaseRad) >= 0.0 ? 1.0 : -1.0;
    }
    return 0.0;
}

void MainWindow::onSampleTick()
{
    if (!m_active) {
        return;
    }

    const double dtSec = static_cast<double>(kSampleDt.count()) / 1e9;
    const double dPhase = kTwoPi * m_frequencyHz * dtSec;
    double lastVal = 0.0;

    for (int i = 0; i < kSamplesPerTick; ++i) {
        m_simTime += kSampleDt;
        m_phaseRad += dPhase;
        if (m_phaseRad >= kTwoPi) {
            m_phaseRad -= kTwoPi;
        }
        lastVal = computeSample(m_phaseRad);
        m_chart->addSample(m_channelId, m_simTime, lastVal);
    }
    m_ampDisplay->setValue(lastVal);
}

void MainWindow::generateBurst(int ticks)
{
    const bool wasActive = m_active;
    m_active = true;
    for (int i = 0; i < ticks; ++i) {
        onSampleTick();
    }
    m_active = wasActive;
}
